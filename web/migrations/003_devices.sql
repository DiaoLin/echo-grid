-- 设备档案、远程配置与设备指令
-- 设备通过 BLE 配网后主动注册；后台可以修改地点、下发 OTA 和语音指令。

create table if not exists devices (
  device_id        text primary key,
  point_id         text not null references points (point_id) on update cascade on delete cascade,
  hostname         text,
  mac              text,
  location         text not null,
  firmware_version text,
  hardware         text not null default 'esp32',
  ip               text,
  rssi             integer,
  ota_channel      text not null default 'stable',
  target_version   text,
  target_url       text,
  target_md5       text,
  target_size      bigint,
  last_seen        timestamptz,
  created_at       timestamptz not null default now(),
  updated_at       timestamptz not null default now(),
  constraint devices_rssi_range check (rssi is null or (rssi >= -127 and rssi <= 20)),
  constraint devices_target_size_nonnegative check (target_size is null or target_size >= 0)
);

-- 一个测点只对应一台当前设备，避免同一点位重复注册。
create unique index if not exists devices_point_id_key on devices (point_id);
create index if not exists devices_last_seen_idx on devices (last_seen desc);

-- 后台下发的设备指令。当前支持远程语音合成（speak），后续可扩展其他类型。
create table if not exists device_commands (
  id           bigserial primary key,
  device_id    text not null references devices (device_id) on update cascade on delete cascade,
  type         text not null check (type in ('speak')),
  payload      jsonb not null default '{}'::jsonb,
  status       text not null default 'pending'
               check (status in ('pending', 'delivered', 'done', 'failed')),
  result       jsonb,
  created_at   timestamptz not null default now(),
  delivered_at timestamptz,
  completed_at timestamptz
);

create index if not exists device_commands_pending_idx
  on device_commands (device_id, status, id);
