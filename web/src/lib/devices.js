import { isIP } from 'node:net';
import { config } from '../config.js';
import { ValidationError } from './errors.js';
import { formatInOffset } from './time.js';

const DEVICE_ID_PATTERN = /^[A-Za-z0-9:_-]+$/;
const POINT_ID_PATTERN = /^[A-Za-z0-9_-]+$/;
const MAC_PATTERN = /^([0-9A-Fa-f]{2}:){5}[0-9A-Fa-f]{2}$/;
const CHANNEL_PATTERN = /^[A-Za-z0-9_-]+$/;

function text(value, field, { min = 1, max, optional = false, pattern } = {}) {
  if (value === undefined || value === null) {
    if (optional) return null;
    throw new ValidationError(`${field} 不能为空`);
  }
  if (typeof value !== 'string') {
    throw new ValidationError(`${field} 必须是字符串`);
  }
  const result = value.trim();
  if (!result) {
    if (optional) return null;
    throw new ValidationError(`${field} 不能为空`);
  }
  if (result.length < min) {
    throw new ValidationError(`${field} 至少 ${min} 个字符`);
  }
  if (max && result.length > max) {
    throw new ValidationError(`${field} 最长 ${max} 个字符`);
  }
  if (pattern && !pattern.test(result)) {
    throw new ValidationError(`${field} 格式不正确`);
  }
  return result;
}

function optionalText(value, field, options) {
  return text(value, field, { ...options, optional: true });
}

function integer(value, field, { min, max, optional = false } = {}) {
  if (value === undefined || value === null || value === '') {
    if (optional) return null;
    throw new ValidationError(`${field} 不能为空`);
  }
  const number = typeof value === 'string' ? Number(value) : value;
  if (!Number.isInteger(number) || number < min || number > max) {
    throw new ValidationError(`${field} 必须是 ${min}—${max} 之间的整数`);
  }
  return number;
}

function ipAddress(value, field) {
  if (value === undefined || value === null || value === '') return null;
  if (typeof value !== 'string' || !isIP(value.trim())) {
    throw new ValidationError(`${field} 必须是合法的 IPv4/IPv6 地址`);
  }
  return value.trim();
}

function macAddress(value, field) {
  if (value === undefined || value === null || value === '') return null;
  if (typeof value !== 'string' || !MAC_PATTERN.test(value.trim())) {
    throw new ValidationError(`${field} 格式应为 AA:BB:CC:DD:EE:FF`);
  }
  return value.trim().toUpperCase();
}

function channel(value, field) {
  return text(value, field, { max: 32, pattern: CHANNEL_PATTERN });
}

export function validateDeviceRegistration(input) {
  if (!input || typeof input !== 'object' || Array.isArray(input)) {
    throw new ValidationError('设备注册数据必须是 JSON 对象');
  }

  return {
    device_id: text(input.device_id, 'device_id', {
      max: 64,
      pattern: DEVICE_ID_PATTERN,
    }),
    point_id: text(input.point_id, 'point_id', {
      max: 32,
      pattern: POINT_ID_PATTERN,
    }),
    hostname: optionalText(input.hostname, 'hostname', { max: 64 }),
    mac: macAddress(input.mac, 'mac'),
    location: text(input.location, 'location', { max: 128 }),
    firmware_version: optionalText(input.firmware_version, 'firmware_version', { max: 32 }),
    hardware: optionalText(input.hardware, 'hardware', { max: 32 }) || 'esp32',
    ip: ipAddress(input.ip, 'ip'),
    rssi: integer(input.rssi, 'rssi', { min: -127, max: 20, optional: true }),
  };
}

export function validateDeviceUpdate(input) {
  if (!input || typeof input !== 'object' || Array.isArray(input)) {
    throw new ValidationError('设备更新数据必须是 JSON 对象');
  }

  const update = {};
  let count = 0;

  if (input.point_id !== undefined) {
    update.point_id = text(input.point_id, 'point_id', {
      max: 32,
      pattern: POINT_ID_PATTERN,
    });
    count += 1;
  }
  if (input.hostname !== undefined) {
    update.hostname = optionalText(input.hostname, 'hostname', { max: 64 });
    count += 1;
  }
  if (input.location !== undefined) {
    update.location = text(input.location, 'location', { max: 128 });
    count += 1;
  }
  if (input.ota_channel !== undefined) {
    update.ota_channel = channel(input.ota_channel, 'ota_channel');
    count += 1;
  }
  if (input.target_version !== undefined) {
    update.target_version = optionalText(input.target_version, 'target_version', { max: 32 });
    count += 1;
  }
  if (input.target_url !== undefined) {
    update.target_url = optionalText(input.target_url, 'target_url', { max: 2048 });
    count += 1;
  }
  if (input.target_md5 !== undefined) {
    update.target_md5 = optionalText(input.target_md5, 'target_md5', { max: 64 });
    count += 1;
  }
  if (input.target_size !== undefined) {
    update.target_size = integer(input.target_size, 'target_size', {
      min: 0,
      max: Number.MAX_SAFE_INTEGER,
      optional: true,
    });
    count += 1;
  }

  if (count === 0) {
    throw new ValidationError('没有可更新的字段');
  }
  return update;
}

export function validateHeartbeat(input) {
  const body = input && typeof input === 'object' && !Array.isArray(input) ? input : {};
  return {
    ip: ipAddress(body.ip, 'ip'),
    rssi: integer(body.rssi, 'rssi', { min: -127, max: 20, optional: true }),
    firmware_version: optionalText(body.firmware_version, 'firmware_version', { max: 32 }),
    hardware: optionalText(body.hardware, 'hardware', { max: 32 }),
    uptime_seconds: integer(body.uptime_seconds, 'uptime_seconds', {
      min: 0,
      max: Number.MAX_SAFE_INTEGER,
      optional: true,
    }),
  };
}

export function validateDeviceCommand(input) {
  if (!input || typeof input !== 'object' || Array.isArray(input)) {
    throw new ValidationError('指令必须是 JSON 对象');
  }

  const type = text(input.type ?? 'speak', 'type', { max: 16, pattern: /^[a-z_]+$/ });
  if (type !== 'speak') {
    throw new ValidationError(`暂不支持指令类型：${type}`);
  }

  const payload = input.payload && typeof input.payload === 'object' ? input.payload : input;
  const speakText = text(payload.text, 'text', { max: 1000 });
  const voice = optionalText(payload.voice, 'voice', { max: 64 });

  return {
    type,
    payload: {
      text: speakText,
      ...(voice ? { voice } : {}),
    },
  };
}

export function validateCommandAck(input) {
  const body = input && typeof input === 'object' && !Array.isArray(input) ? input : {};
  const status = body.status === 'failed' ? 'failed' : 'done';
  return {
    status,
    result: body.result && typeof body.result === 'object' && !Array.isArray(body.result)
      ? body.result
      : {},
  };
}

export function serializeDevice(row) {
  const target = row.target_url || row.target_version || row.target_md5
    ? {
        version: row.target_version ?? null,
        url: row.target_url ?? null,
        md5: row.target_md5 ?? null,
        size: row.target_size === null || row.target_size === undefined
          ? null
          : Number(row.target_size),
      }
    : null;

  return {
    device_id: row.device_id,
    point_id: row.point_id,
    hostname: row.hostname ?? null,
    mac: row.mac ?? null,
    location: row.location,
    firmware_version: row.firmware_version ?? null,
    hardware: row.hardware ?? 'esp32',
    ip: row.ip ?? null,
    rssi: row.rssi === null || row.rssi === undefined ? null : Number(row.rssi),
    ota_channel: row.ota_channel ?? 'stable',
    online: Boolean(row.online),
    last_seen: row.last_seen
      ? formatInOffset(row.last_seen, config.tzOffsetMinutes)
      : null,
    created_at: row.created_at
      ? formatInOffset(row.created_at, config.tzOffsetMinutes)
      : null,
    updated_at: row.updated_at
      ? formatInOffset(row.updated_at, config.tzOffsetMinutes)
      : null,
    target,
    last_reading: row.last_time
      ? {
          time: formatInOffset(row.last_time, config.tzOffsetMinutes),
          db: Number(row.last_db),
          period: row.last_period,
          pressure: row.last_pressure === null || row.last_pressure === undefined
            ? null
            : Number(row.last_pressure),
          temperature: row.last_temperature === null || row.last_temperature === undefined
            ? null
            : Number(row.last_temperature),
          humidity: row.last_humidity === null || row.last_humidity === undefined
            ? null
            : Number(row.last_humidity),
        }
      : null,
  };
}

export function serializeDeviceConfig(device, ota = null) {
  return {
    point_id: device.point_id,
    location: device.location,
    hostname: device.hostname ?? null,
    heartbeat_seconds: 60,
    reading_seconds: 30,
    ota,
  };
}
