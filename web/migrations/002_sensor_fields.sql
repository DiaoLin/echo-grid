-- 可选传感器字段：气压、温度、相对湿度
-- 旧设备可以继续只上报 db，三个字段留空即为 null

alter table readings
  add column if not exists pressure real,
  add column if not exists temperature real,
  add column if not exists humidity real;

alter table readings
  add constraint readings_pressure_hpa_check
    check (pressure is null or (pressure >= 300 and pressure <= 1100)),
  add constraint readings_temperature_c_check
    check (temperature is null or (temperature >= -40 and temperature <= 85)),
  add constraint readings_humidity_pct_check
    check (humidity is null or (humidity >= 0 and humidity <= 100));

comment on column readings.pressure is '气压，单位 hPa';
comment on column readings.temperature is '温度，单位 °C';
comment on column readings.humidity is '相对湿度，单位 %RH';
