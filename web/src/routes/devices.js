import { Router } from 'express';
import { config } from '../config.js';
import { query, withTransaction } from '../db.js';
import { HttpError, ValidationError } from '../lib/errors.js';
import {
  serializeDevice,
  serializeDeviceConfig,
  validateCommandAck,
  validateDeviceCommand,
  validateDeviceRegistration,
  validateDeviceUpdate,
  validateHeartbeat,
} from '../lib/devices.js';
import { getOtaEntry, resolveOtaForDevice } from '../lib/ota.js';
import { requireIngestToken } from '../middleware/auth.js';

const router = Router();

const DEVICE_COLUMNS = `
  d.device_id, d.point_id, d.hostname, d.mac, d.location,
  d.firmware_version, d.hardware, d.ip, d.rssi, d.ota_channel,
  d.target_version, d.target_url, d.target_md5, d.target_size,
  d.last_seen, d.created_at, d.updated_at
`;

const DEVICE_RETURNING = `
  device_id, point_id, hostname, mac, location,
  firmware_version, hardware, ip, rssi, ota_channel,
  target_version, target_url, target_md5, target_size,
  last_seen, created_at, updated_at
`;

function deviceQuery(where = '') {
  return `
    select ${DEVICE_COLUMNS},
           (d.last_seen is not null
             and d.last_seen >= now() - make_interval(mins => $1)) as online,
           l.measured_at as last_time,
           l.db as last_db,
           l.period as last_period,
           l.pressure as last_pressure,
           l.temperature as last_temperature,
           l.humidity as last_humidity
    from devices d
    left join lateral (
      select r.measured_at, r.db, r.period,
             r.pressure, r.temperature, r.humidity
      from readings r
      where r.point_id = d.point_id
      order by r.measured_at desc, r.id desc
      limit 1
    ) l on true
    ${where}
  `;
}

function onlineFromRow(row) {
  if (!row?.last_seen) return false;
  return Date.now() - new Date(row.last_seen).getTime()
    <= config.onlineWindowMinutes * 60_000;
}

async function findDevice(deviceId) {
  const { rows } = await query(
    deviceQuery('where d.device_id = $2'),
    [config.onlineWindowMinutes, deviceId],
  );
  return rows[0] || null;
}

// 设备首次联网后主动注册；同一 device_id 重复注册会更新心跳与配置。
router.post('/register', requireIngestToken, async (req, res, next) => {
  try {
    const data = validateDeviceRegistration(req.body);
    const row = await withTransaction(async (client) => {
      // 首次注册采用设备上报的测点/主机名/地点；之后后台管理页是权威来源，
      // 设备重启或重新联网时不能把管理员改过的配置覆盖回旧值。
      const existingResult = await client.query(
        'select point_id, hostname, location from devices where device_id = $1',
        [data.device_id],
      );
      const existing = existingResult.rows[0] || null;
      const pointId = existing?.point_id ?? data.point_id;
      const hostname = existing?.hostname ?? data.hostname;
      const location = existing?.location ?? data.location;

      await client.query(
        `insert into points (point_id, location)
         values ($1, $2)
         on conflict (point_id) do update
           set location = excluded.location, updated_at = now()`,
        [pointId, location],
      );

      const result = await client.query(
        `insert into devices
           (device_id, point_id, hostname, mac, location, firmware_version,
            hardware, ip, rssi, last_seen)
         values ($1, $2, $3, $4, $5, $6, $7, $8, $9, now())
         on conflict (device_id) do update set
           hostname = coalesce(devices.hostname, excluded.hostname),
           mac = coalesce(excluded.mac, devices.mac),
           firmware_version = coalesce(excluded.firmware_version, devices.firmware_version),
           hardware = excluded.hardware,
           ip = coalesce(excluded.ip, devices.ip),
           rssi = coalesce(excluded.rssi, devices.rssi),
           last_seen = now(),
           updated_at = now()
         returning ${DEVICE_RETURNING}`,
        [
          data.device_id,
          pointId,
          hostname,
          data.mac,
          location,
          data.firmware_version,
          data.hardware,
          data.ip,
          data.rssi,
        ],
      );
      return result.rows[0];
    });

    row.online = true;
    res.status(201).json({ data: serializeDevice(row) });
  } catch (err) {
    next(err);
  }
});

router.get('/', async (req, res, next) => {
  try {
    const { rows } = await query(
      deviceQuery('order by d.device_id'),
      [config.onlineWindowMinutes],
    );
    res.json({
      data: rows.map(serializeDevice),
      meta: { online_window_minutes: config.onlineWindowMinutes },
    });
  } catch (err) {
    next(err);
  }
});

router.get('/:deviceId/config', requireIngestToken, async (req, res, next) => {
  try {
    const device = await findDevice(req.params.deviceId);
    if (!device) {
      throw new HttpError(404, 'DEVICE_NOT_FOUND', '设备不存在');
    }
    res.json({
      data: {
        device_id: device.device_id,
        ...serializeDeviceConfig(device, resolveOtaForDevice(device, req)),
      },
    });
  } catch (err) {
    next(err);
  }
});

router.get('/:deviceId/ota', async (req, res, next) => {
  try {
    const device = await findDevice(req.params.deviceId);
    if (!device) {
      throw new HttpError(404, 'DEVICE_NOT_FOUND', '设备不存在');
    }
    res.json({ data: resolveOtaForDevice(device, req) });
  } catch (err) {
    next(err);
  }
});

// 后台手动把 manifest 中某个通道的版本下发给设备。
router.post('/:deviceId/ota', requireIngestToken, async (req, res, next) => {
  try {
    const device = await findDevice(req.params.deviceId);
    if (!device) {
      throw new HttpError(404, 'DEVICE_NOT_FOUND', '设备不存在');
    }

    let channel = device.ota_channel;
    if (req.body?.channel !== undefined) {
      if (typeof req.body.channel !== 'string'
          || !/^[A-Za-z0-9_-]{1,32}$/.test(req.body.channel.trim())) {
        throw new ValidationError('channel 格式不正确');
      }
      channel = req.body.channel.trim();
    }

    const entry = getOtaEntry(channel, req);
    if (!entry) {
      throw new HttpError(
        404,
        'OTA_NOT_AVAILABLE',
        `通道 ${channel} 没有可用的固件，请检查 web/firmware/manifest.json 和固件文件`,
      );
    }

    const { rows } = await query(
      `update devices
       set ota_channel = $2,
           target_version = $3,
           target_url = $4,
           target_md5 = $5,
           target_size = $6,
           updated_at = now()
       where device_id = $1
       returning ${DEVICE_RETURNING}`,
      [
        device.device_id,
        channel,
        entry.version,
        entry.url,
        entry.md5,
        entry.size,
      ],
    );

    rows[0].online = device.online;
    res.json({ data: serializeDevice(rows[0]) });
  } catch (err) {
    next(err);
  }
});

router.delete('/:deviceId/ota', requireIngestToken, async (req, res, next) => {
  try {
    const { rows } = await query(
      `update devices
       set target_version = null, target_url = null, target_md5 = null,
           target_size = null, updated_at = now()
       where device_id = $1
       returning ${DEVICE_RETURNING}`,
      [req.params.deviceId],
    );
    if (!rows[0]) {
      throw new HttpError(404, 'DEVICE_NOT_FOUND', '设备不存在');
    }
    rows[0].online = onlineFromRow(rows[0]);
    res.json({ data: serializeDevice(rows[0]) });
  } catch (err) {
    next(err);
  }
});

router.post('/:deviceId/heartbeat', requireIngestToken, async (req, res, next) => {
  try {
    const heartbeat = validateHeartbeat(req.body);
    const { rows } = await query(
      `update devices
       set last_seen = now(),
           ip = coalesce($2, ip),
           rssi = coalesce($3, rssi),
           firmware_version = coalesce($4, firmware_version),
           hardware = coalesce($5, hardware),
           updated_at = now()
       where device_id = $1
       returning ${DEVICE_RETURNING}`,
      [
        req.params.deviceId,
        heartbeat.ip,
        heartbeat.rssi,
        heartbeat.firmware_version,
        heartbeat.hardware,
      ],
    );

    const device = rows[0];
    if (!device) {
      throw new HttpError(404, 'DEVICE_NOT_FOUND', '设备不存在，请先调用注册接口');
    }
    device.online = true;

    const pending = await query(
      `select id, type, payload, created_at
       from device_commands
       where device_id = $1 and status = 'pending'
       order by id
       limit 1`,
      [device.device_id],
    );

    let command = null;
    if (pending.rows[0]) {
      const claimed = await query(
        `update device_commands
         set status = 'delivered', delivered_at = now()
         where id = $1 and status = 'pending'
         returning id, type, payload, created_at`,
        [pending.rows[0].id],
      );
      if (claimed.rows[0]) {
        command = {
          id: Number(claimed.rows[0].id),
          type: claimed.rows[0].type,
          payload: claimed.rows[0].payload,
          created_at: claimed.rows[0].created_at,
        };
      }
    }

    res.json({
      data: {
        device: serializeDevice(device),
        config: serializeDeviceConfig(device, resolveOtaForDevice(device, req)),
        ota: resolveOtaForDevice(device, req),
        command,
      },
    });
  } catch (err) {
    next(err);
  }
});

router.post('/:deviceId/commands', requireIngestToken, async (req, res, next) => {
  try {
    const device = await findDevice(req.params.deviceId);
    if (!device) {
      throw new HttpError(404, 'DEVICE_NOT_FOUND', '设备不存在');
    }

    const command = validateDeviceCommand(req.body);
    const { rows } = await query(
      `insert into device_commands (device_id, type, payload)
       values ($1, $2, $3::jsonb)
       returning id, type, payload, status, created_at`,
      [device.device_id, command.type, JSON.stringify(command.payload)],
    );

    res.status(201).json({
      data: {
        id: Number(rows[0].id),
        device_id: device.device_id,
        type: rows[0].type,
        payload: rows[0].payload,
        status: rows[0].status,
        created_at: rows[0].created_at,
      },
    });
  } catch (err) {
    next(err);
  }
});

router.post('/:deviceId/commands/:commandId/ack', requireIngestToken, async (req, res, next) => {
  try {
    const commandId = Number.parseInt(req.params.commandId, 10);
    if (!Number.isInteger(commandId) || commandId <= 0) {
      throw new ValidationError('commandId 必须是正整数');
    }

    const ack = validateCommandAck(req.body);
    const { rows } = await query(
      `update device_commands
       set status = $3, result = $4::jsonb, completed_at = now()
       where id = $1 and device_id = $2
         and status in ('pending', 'delivered')
       returning id, type, status, result, completed_at`,
      [commandId, req.params.deviceId, ack.status, JSON.stringify(ack.result)],
    );

    if (!rows[0]) {
      throw new HttpError(404, 'COMMAND_NOT_FOUND', '指令不存在或已完成');
    }

    res.json({
      data: {
        id: Number(rows[0].id),
        type: rows[0].type,
        status: rows[0].status,
        result: rows[0].result,
        completed_at: rows[0].completed_at,
      },
    });
  } catch (err) {
    next(err);
  }
});

router.patch('/:deviceId', requireIngestToken, async (req, res, next) => {
  try {
    const update = validateDeviceUpdate(req.body);
    const row = await withTransaction(async (client) => {
      const currentResult = await client.query(
        'select * from devices where device_id = $1 for update',
        [req.params.deviceId],
      );
      const current = currentResult.rows[0];
      if (!current) {
        throw new HttpError(404, 'DEVICE_NOT_FOUND', '设备不存在');
      }

      const next = {
        point_id: update.point_id ?? current.point_id,
        hostname: update.hostname === undefined ? current.hostname : update.hostname,
        location: update.location ?? current.location,
        ota_channel: update.ota_channel ?? current.ota_channel,
        target_version: update.target_version === undefined
          ? current.target_version
          : update.target_version,
        target_url: update.target_url === undefined ? current.target_url : update.target_url,
        target_md5: update.target_md5 === undefined ? current.target_md5 : update.target_md5,
        target_size: update.target_size === undefined ? current.target_size : update.target_size,
      };

      if (next.point_id !== current.point_id || next.location !== current.location) {
        await client.query(
          `insert into points (point_id, location)
           values ($1, $2)
           on conflict (point_id) do update
             set location = excluded.location, updated_at = now()`,
          [next.point_id, next.location],
        );
      }

      const result = await client.query(
        `update devices
         set point_id = $2, hostname = $3, location = $4, ota_channel = $5,
             target_version = $6, target_url = $7, target_md5 = $8,
             target_size = $9, updated_at = now()
         where device_id = $1
         returning ${DEVICE_RETURNING}`,
        [
          req.params.deviceId,
          next.point_id,
          next.hostname,
          next.location,
          next.ota_channel,
          next.target_version,
          next.target_url,
          next.target_md5,
          next.target_size,
        ],
      );
      return result.rows[0];
    });

    row.online = onlineFromRow(row);
    res.json({ data: serializeDevice(row) });
  } catch (err) {
    next(err);
  }
});

router.get('/:deviceId', async (req, res, next) => {
  try {
    const device = await findDevice(req.params.deviceId);
    if (!device) {
      throw new HttpError(404, 'DEVICE_NOT_FOUND', '设备不存在');
    }
    res.json({ data: serializeDevice(device) });
  } catch (err) {
    next(err);
  }
});

router.delete('/:deviceId', requireIngestToken, async (req, res, next) => {
  try {
    const { rowCount } = await query(
      'delete from devices where device_id = $1',
      [req.params.deviceId],
    );
    if (!rowCount) {
      throw new HttpError(404, 'DEVICE_NOT_FOUND', '设备不存在');
    }
    res.status(204).end();
  } catch (err) {
    next(err);
  }
});

export default router;
