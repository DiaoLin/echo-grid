import test from 'node:test';
import assert from 'node:assert/strict';

import {
  serializeDevice,
  validateDeviceCommand,
  validateDeviceRegistration,
  validateDeviceUpdate,
  validateHeartbeat,
} from '../src/lib/devices.js';
import { ValidationError } from '../src/lib/errors.js';
import { getOtaEntry, resolveOtaForDevice } from '../src/lib/ota.js';

test('validateDeviceRegistration 标准化设备注册字段', () => {
  const data = validateDeviceRegistration({
    device_id: 'AA:BB:CC:DD:EE:FF',
    point_id: 'P01',
    hostname: ' echogrid-P01 ',
    mac: 'aa:bb:cc:dd:ee:ff',
    location: ' 教学楼A走廊 ',
    firmware_version: '0.1.0',
    ip: '192.168.1.20',
    rssi: '-55',
  });

  assert.equal(data.device_id, 'AA:BB:CC:DD:EE:FF');
  assert.equal(data.hostname, 'echogrid-P01');
  assert.equal(data.mac, 'AA:BB:CC:DD:EE:FF');
  assert.equal(data.location, '教学楼A走廊');
  assert.equal(data.hardware, 'esp32');
  assert.equal(data.rssi, -55);
});

test('validateDeviceRegistration 拒绝非法 MAC、IP 和 RSSI', () => {
  const base = {
    device_id: 'dev-1',
    point_id: 'P01',
    location: '走廊',
  };
  assert.throws(
    () => validateDeviceRegistration({ ...base, mac: 'AA:BB:CC' }),
    ValidationError,
  );
  assert.throws(
    () => validateDeviceRegistration({ ...base, ip: '999.1.1.1' }),
    ValidationError,
  );
  assert.throws(
    () => validateDeviceRegistration({ ...base, rssi: 30 }),
    ValidationError,
  );
});

test('validateDeviceUpdate 只接受允许的字段并可清空 OTA', () => {
  const data = validateDeviceUpdate({
    location: '图书馆二楼',
    hostname: '',
    target_version: null,
    target_url: null,
  });

  assert.equal(data.location, '图书馆二楼');
  assert.equal(data.hostname, null);
  assert.equal(data.target_version, null);
  assert.equal(data.target_url, null);
  assert.throws(() => validateDeviceUpdate({}), ValidationError);
});

test('validateHeartbeat 允许空对象', () => {
  const data = validateHeartbeat(undefined);
  assert.equal(data.ip, null);
  assert.equal(data.rssi, null);
  assert.equal(data.firmware_version, null);
});

test('validateDeviceCommand 生成语音指令', () => {
  const command = validateDeviceCommand({
    type: 'speak',
    text: '上课铃即将响起',
    voice: 'zh-CN-XiaoxiaoNeural',
  });
  assert.equal(command.type, 'speak');
  assert.equal(command.payload.text, '上课铃即将响起');
  assert.equal(command.payload.voice, 'zh-CN-XiaoxiaoNeural');
  assert.throws(() => validateDeviceCommand({ type: 'reboot' }), ValidationError);
});

test('serializeDevice 输出 OTA 和最新读数', () => {
  const device = serializeDevice({
    device_id: 'dev-1',
    point_id: 'P01',
    hostname: 'echogrid-P01',
    mac: null,
    location: '走廊',
    firmware_version: '0.1.0',
    hardware: 'esp32',
    ip: '192.168.1.20',
    rssi: -55,
    ota_channel: 'stable',
    target_version: '0.2.0',
    target_url: '/firmware/echogrid-0.2.0.bin',
    target_md5: 'abc',
    target_size: 100,
    online: true,
    last_seen: new Date('2026-12-12T02:00:00Z'),
    created_at: new Date('2026-12-01T02:00:00Z'),
    updated_at: new Date('2026-12-12T02:00:00Z'),
    last_time: new Date('2026-12-12T01:59:00Z'),
    last_db: 55.5,
    last_period: '课间',
    last_pressure: 1012.3,
    last_temperature: 25.1,
    last_humidity: 50.2,
  });

  assert.equal(device.online, true);
  assert.equal(device.target.version, '0.2.0');
  assert.equal(device.last_reading.db, 55.5);
  assert.match(device.last_seen, /\+08:00$/);
});

test('getOtaEntry 在 manifest 没有登记时返回 null', () => {
  const req = { protocol: 'https', get: () => 'echogrid.cc.cd' };
  assert.equal(getOtaEntry('stable', req), null);
});

test('resolveOtaForDevice 在设备已是目标版本时停止重复下发', () => {
  const req = { protocol: 'https', get: () => 'echogrid.cc.cd' };
  const base = {
    ota_channel: 'stable',
    target_version: '0.2.0',
    target_url: '/firmware/echogrid-0.2.0.bin',
    target_md5: 'abc',
    target_size: 100,
  };

  assert.equal(resolveOtaForDevice({ ...base, firmware_version: '0.2.0' }, req), null);

  const pending = resolveOtaForDevice({ ...base, firmware_version: '0.1.0' }, req);
  assert.equal(pending.version, '0.2.0');
  assert.equal(pending.url, 'https://echogrid.cc.cd/firmware/echogrid-0.2.0.bin');
});
