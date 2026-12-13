# EchoGrid ESP32 固件（ESP-IDF 5.2+）

本目录是 EchoGrid 的 ESP-IDF 工程（C++ 源码，`main/*.cpp`），包含 BLE 配网、四行 OLED、AHT20/BMP280、远程语音、OTA 等功能。

## 1. 功能概览

| 模块 | 文件 | 说明 |
|---|---|---|
| 启动与任务 | `main.cpp` | 初始化、WiFi 连接、UI/音频/传感器/网络任务 |
| 配置存储 | `config_store.cpp` | NVS 保存 SSID、密码、hostname、MAC、point_id、location；支持远程擦除 |
| BLE 配网 | `provision.cpp` | Bluedroid GATT Server、0xFF 广播令牌、二维码 OOB（8 字节）、WiFi 连接 |
| OLED | `display.cpp` + `ui_font.cpp` | SSD1315 128×64，U8g2 14px 中文子集字体，四行主界面 + QR + 状态提示 |
| 音频 | `audio.cpp` + `alert_sound.cpp` | INMP441 32 kHz 输入计算 Leq；MAX98357A 播放 TTS 与内置告警音 |
| 传感器 | `sensors.cpp` | AHT20 + BMP280，共用 I2C 总线 |
| WiFi / 时间 | `wifi.cpp` | STA 连接、重连、自定义 MAC、SNTP + HTTP Date 兜底、DNS 兜底 |
| 后端 | `api.cpp` | 注册、读数上报、心跳、配置同步、语音指令 ACK |
| OTA | `ota.cpp` | `esp_https_ota` 下载并写入 OTA 分区 |

## 2. 环境与依赖

- ESP-IDF **5.2 或更新**（本项目在 6.1 上开发验证；ESP32，4MB Flash）
- 源码为 C++（`main/*.cpp`）
- 组件由 `main/idf_component.yml` 自动下载：
  - `espressif/cjson`（JSON 解析）
  - `nixy4/u8g2`（SSD1306/SSD1315 驱动与字体内核）
  - `lutzbellmann/esp32_aht20_bmp280`（AHT20 + BMP280）
  - `espressif/qrcode`（设备屏幕二维码）

首次构建前：

```bash
cd firmware
idf.py set-target esp32
idf.py build
```

或者使用 VS Code ESP-IDF 插件选择本目录。构建时会自动解析组件依赖并生成 `dependencies.lock`。

## 3. 默认接线

| 功能 | 信号 | GPIO |
|---|---|---|
| INMP441 | SCK | 16 |
| INMP441 | WS | 4 |
| INMP441 | SD | 17 |
| MAX98357A | BCLK | 27 |
| MAX98357A | LRC | 14 |
| MAX98357A | DIN | 13 |
| AHT20 / BMP280 / OLED | SDA | 21 |
| AHT20 / BMP280 / OLED | SCL | 22 |
| OLED SSD1315（NFP1315 屏） | I2C 地址 | `0x3C`（模块标注的 `0x78` 是 8 位地址） |
| AHT20 | I2C 地址 | `0x38` |
| BMP280 | I2C 地址 | `0x77`（SDO 接地为 `0x76`） |

采样率：

- 麦克风：32000 Hz，32-bit slot，单声道。INMP441 的 24 位数据左对齐。
- 功放：16000 Hz，16-bit，单声道 PCM。

## 4. 配置

`idf.py menuconfig` 中的 **EchoGrid** 菜单：

| 配置 | 默认 | 说明 |
|---|---|---|
| `Backend API base URL` | `https://echogrid.cc.cd` | 不要以 `/` 结尾 |
| `Ingest token` | 空 | 与后端 `INGEST_TOKEN` 一致；后端未启用可留空 |
| `dB SPL calibration offset` | `120` | `dB SPL ≈ 20·log10(RMS) + offset`；用声级计对比后修正 |

其他常量在 `main/app_config.h`：告警阈值 `DB_ALERT_THRESHOLD`（默认 80 dB）、告警冷却
`DB_ALERT_COOLDOWN_MS`、上报/心跳周期等。已启用 IPv6（`CONFIG_LWIP_IPV6`）。

传感器引脚和 BMP280 地址在 **AHT20+BMP280 Sensor configuration** 菜单中；本工程 `sdkconfig.defaults` 已设为 SDA=21、SCL=22、地址 `0x77`。

如果 BMP280 模块的 SDO 接地，地址是 `0x76`，需要在 menuconfig 改成 LOW，否则传感器初始化失败（OLED 仍可用）。

## 5. OLED 主界面

字体为文泉驿 14px 中文**子集**（`ui_font.cpp`，约 6.7KB，只含源码里实际用到的字符，
由 `tools/make_font_subset.py` 用 u8g2 官方 `bdfconv` 从 BDF 生成）：中文 14px 宽，英文约 7px 宽。布局为 128×64 四行：

| 行 | 左侧 | 中间 | 右侧 | 行距 |
|---|---|---|---|---|
| 1 | hostname（最长 72px，超出截断为 `..`） | WiFi 图标（距时间 3px） | `HH:MM` | 4px |
| 2 | `温湿度` | — | `25.0C/50%` | 2px |
| 3 | `分贝` | — | `62.3dB` | 2px |
| 4 | `气压` | — | `1013hPa` | 底部 |

基线分别为 12 / 30 / 46 / 62，对应 14px 字高和 4/2/2px 行距。传感器未就绪时右侧显示 `--C/--%`、`----hPa`。

WiFi 图标随信号强度变化（`RSSI ≥ -60` 两层弧、`≥ -80` 一层弧、更弱只剩圆点，未连接显示斜杠），
时间未同步时显示 `--:--`。

启动阶段会有状态覆盖层：`WiFi 连接中`、`同步时间中`、`注册设备中`；后台删除设备后显示
`设备已删除 / 重启进入配网`。

配网界面：

- 未连接：左侧显示“扫码配网 / Chrome / /Edge / 浏览器”，右侧 64×64 二维码。
- BLE 已连接：全屏显示“请在手机 / 上继续完成 / 配置”。

二维码内容是短链接：

```text
https://echogrid.cc.cd/p?t=<base64url token>&o=<base64url oob>
```

`/p` 由后端 302 到 `/provision.html` 并保留参数，减少二维码密度。

二维码按纠错等级 LOW、无额外白边绘制，尽量增大模块尺寸（64×64 区域）方便手机识别。

## 6. BLE 配网与 OOB

### 广播

- 名称：`EchoGrid-XXXX`（XXXX 为 STA MAC 后两字节）
- 制造商自定义数据：AD type `0xFF`，company ID `0xFFFF`，后跟 8 字节随机 token
- 网页通过 Web Bluetooth 的 `manufacturerData` 过滤：

```js
filters: [{
  manufacturerData: [{
    companyIdentifier: 0xFFFF,
    dataPrefix: tokenBytes
  }]
}]
```

### GATT

| 用途 | UUID | 属性 |
|---|---|---|
| Service | `6E400001-B5A3-F393-E0A9-E50E24DCCA9E` | Primary |
| RX | `6E400002-B5A3-F393-E0A9-E50E24DCCA9E` | Write / WriteWithoutResponse |
| TX | `6E400003-B5A3-F393-E0A9-E50E24DCCA9E` | Notify |

设备希望 MTU 185；RX 特征最长 512 字节，支持 Bluedroid prepare write / execute write 长写重组。

### 两步配网

1. 网页连接后先订阅 TX 通知。
2. 发送 OOB 校验包：

   ```json
   { "oob": "<二维码 o 参数>" }
   ```

3. 设备校验成功返回 `0x02 PROV_OOB_OK`；失败 `0x16`；未认证直接写 WiFi 返回 `0x17`。
4. 再发送：

   ```json
   {
     "ssid": "Campus-WiFi",
     "pass": "password",
     "hostname": "echogrid-P01",
     "mac": "AA:BB:CC:DD:EE:FF"
   }
   ```

5. 设备返回 `0x01`，开始连接 WiFi（最长 15 秒）。
6. WiFi 成功后保存 NVS，并立即调用 `POST /api/devices/register`；注册失败会返回 `0x19`，但设备仍会继续启动并在后台重试。
7. 成功返回 `0x00`（消息为 IP），3 秒后重启；WiFi 失败返回 `0x20/0x21/0x22`。
8. 配网模式空闲 5 分钟自动重启。

完整返回码见 `web/README.md`。

### 关于原生 LE Secure Connections OOB

代码使用**应用层 OOB**，不是把 OOB 数据注入操作系统原生配对栈。原因：

- Web Bluetooth 没有 API 把本地 OOB 数据交给浏览器/系统的 BLE 配对流程；
- 原生 LE SC OOB 需要双方交换 OOB 数据，而设备二维码只能携带设备自己的数据；
- 因此本工程用二维码作为带外通道，先校验 8 字节 OOB 密钥，再接受 WiFi 参数。

这能防止未扫码的人随意配网，但安全边界仍取决于二维码是否被拍照/泄露；设备重启后会重新生成 token 和 OOB。

## 7. 注册、心跳与上报

设备启动后：

1. 从 NVS 读取 WiFi；没有配置则进入 BLE 配网。
2. 连接 WiFi，启动 SNTP（`pool.ntp.org`、`ntp.aliyun.com`，时区 `CST-8`）；
   若 NTP 被防火墙拦截，则用后端 HTTP 响应的 `Date` 头兜底同步时间。
3. 调用 `POST /api/devices/register`：

   ```json
   {
     "device_id": "AA:BB:CC:DD:EE:FF",
     "point_id": "echogrid-P01",
     "hostname": "echogrid-P01",
     "mac": "AA:BB:CC:DD:EE:FF",
     "location": "未设置",
     "firmware_version": "0.1.0",
     "hardware": "esp32",
     "ip": "192.168.1.20",
     "rssi": -55
   }
   ```

4. 每 30 秒 `POST /api/readings`，字段为 `point_id`、`location`、`time`（UTC ISO 8601）、`db`，以及可选的 `temperature` / `humidity` / `pressure`。
5. 每 60 秒 `POST /api/devices/:device_id/heartbeat`，拉取：
   - `data.config`：后台修改后的 `point_id` / `location` / `hostname`，写入 NVS；
   - `data.ota`：需要执行的 OTA；
   - `data.command`：待执行的 `speak` 指令。

   心跳返回 **404**（设备已在后台删除）时：设备擦除整个 NVS 并重启，自动进入配网模式。

配网时填写的 `mac` 既作为 `device_id` 上报，也会在重启后真正应用到 STA 网卡
（`esp_wifi_set_mac`），路由器后台能看到该 MAC。

`point_id` 由 hostname 清洗得到（只保留字母、数字、`_`、`-`），默认 location 为“未设置”。首次注册采用设备上报的 `point_id` / hostname / location；之后后台设备管理页是权威来源，设备重启或重复注册不会覆盖管理员修改。后台修改后，下一次心跳会同步回设备 NVS。

## 8. 远程语音

后台：

```http
POST /api/devices/:device_id/commands
{ "type": "speak", "text": "上课铃即将响起" }
```

设备心跳拿到指令后调用 `POST /api/tts`，请求 `format=pcm`、`sample_rate=16000`。PCM 通过流缓冲播放：HTTP 接收与 I2S 播放由独立任务解耦，网络短暂停顿会补静音而不是复读最后一段。播放完成/失败后调用 ACK 接口。TTS 文本最长 1000 字。

本地自动告警（分贝超过 `DB_ALERT_THRESHOLD`）不联网：提示音已作为常量数组编入 flash（`alert_sound.cpp`，由 `firmware/tools/embed_alert.py` 从 TTS 生成的 PCM 转换而来），直接由 I2S 播放。

## 9. OTA

1. `idf.py build` 生成 `build/echogrid.bin`。
2. 复制到 `web/firmware/`，例如 `echogrid-0.1.0.bin`。
3. 编辑 `web/firmware/manifest.json`：

   ```json
   {
     "stable": {
       "version": "0.1.0",
       "url": "/firmware/echogrid-0.1.0.bin",
       "md5": "…",
       "size": 1234567
     },
     "beta": null
   }
   ```

4. 后台设备管理页选择通道并点“下发 OTA”，或调用：

   ```http
   POST /api/devices/:device_id/ota
   { "channel": "stable" }
   ```

5. 设备心跳拿到 `data.ota.url` 后使用 `esp_https_ota` 下载，完成校验后重启到新分区。
6. 设备重启后会以新的 `firmware_version` 心跳；后台发现它已等于目标版本后不再重复下发。固件本身也会跳过与当前 `ECHOGRID_FW_VERSION` 相同的 OTA，避免升级循环。

分区表：

| 名称 | 类型 | 偏移 | 大小 |
|---|---|---|---|
| nvs | data/nvs | `0x9000` | 24KB |
| otadata | data/ota | `0xf000` | 8KB |
| app0 | app/ota_0 | `0x20000` | 1.75MB |
| app1 | app/ota_1 | `0x1E0000` | 1.75MB |
| spiffs | data/spiffs | `0x3A0000` | 384KB |

首次烧录后，后续 OTA 会写另一个 app 分区。保留至少一个可启动的旧版本，确认新固件正常后再覆盖。

## 10. 常见问题

| 现象 | 检查 |
|---|---|
| OLED 不亮 | I2C 是否 21/22、地址是否 `0x3C`、`i2c_master_bus_add_device` 是否成功 |
| 温湿度/气压为 `--` | AHT20 地址 `0x38`；BMP280 地址 `0x77/0x76` 与 menuconfig 一致 |
| 配网页扫不到设备 | 必须 HTTPS 或 `localhost`；Chrome/Edge；二维码 token 是否被相机识别完整 |
| 连接后提示 OOB 校验失败 | 二维码是否过期/被其他页面覆盖；重新扫描设备当前屏幕 |
| 注册 401 | 固件 `Ingest token` 与后端 `INGEST_TOKEN` 不一致 |
| 注册 404/网络错误 | `Backend API base URL` 是否正确、设备能否访问 HTTPS、证书时间是否有效 |
| OTA 404 | `manifest.json` 的 `url` 文件是否真实存在于 `web/firmware/` |
| 分贝偏高/偏低 | 调整 `CONFIG_ECHOGRID_DB_OFFSET`，并用声级计校准 |
| 远程语音没声音 | MAX98357A 接线、SD 模式、喇叭；TTS 接口是否返回 200 |
| 时间显示 `--:--` | SNTP 未同步；固件会用 HTTP Date 兜底，串口查看 `HTTP 时间同步请求失败` 等日志 |
| 域名解析失败（`getaddrinfo() returns 202`） | DHCP 未下发 DNS；固件会自动补 `223.5.5.5` / `119.29.29.29`，串口会打印当前 DNS |
| 后台删除设备后设备仍在运行 | 最长 60 秒后（下一次心跳收到 404）会自动清空 NVS 并重启进入配网 |
| 自定义 MAC 不生效 | 需重新配网保存后重启；MAC 必须是单播地址（首字节最低位为 0） |

