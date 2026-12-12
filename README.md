# EchoGrid Web 后端

EchoGrid 校园噪声地图的 Node.js + PostgreSQL 后端。接口字段与主仓库 `README.md` 的「数据格式」一致，前端静态文件统一放在 `public/`（主仓库中为 `web/public`）。前端包含数据看板、蓝牙配网、设备管理和语音合成页面，均由本服务直接托管。

## 目录结构

```
web/
├── src/
│   ├── index.js             # npm 包入口，导出 createApp / config / db
│   ├── server.js            # 命令行启动入口（bin）
│   ├── app.js               # Express 应用、静态托管
│   ├── config.js            # 环境变量
│   ├── db.js                # PostgreSQL 连接池 / 事务
│   ├── routes/              # API 路由（读数、设备、统计、TTS）
│   ├── middleware/          # 鉴权、日志、错误处理
│   └── lib/                 # 校验、时间、CSV、设备、OTA、TTS
├── migrations/              # PostgreSQL 迁移 SQL（001—003）
├── scripts/migrate.js       # 迁移执行器（bin）
├── public/                  # 前端静态文件（数据看板 / 配网 / 设备 / TTS）
│   ├── .gitkeep
│   ├── index.html           # 数据看板
│   ├── provision.html       # 蓝牙配网
│   ├── devices.html         # 设备管理与 OTA
│   └── tts.html             # 语音合成
├── firmware/                # OTA 固件目录 + manifest.json
├── test/                    # node:test 单元测试
├── package.json
└── .env.example
```

## 技术栈

- Node.js 20+，标准 ESM npm 包（`main` / `exports` / `bin`）
- Express 5
- PostgreSQL 14+
- `pg` 连接池，无 ORM，SQL 直接可读
- `node:test` 单元测试

## 快速开始

以下命令在本仓库根目录执行；如果作为主仓库的 `web/` 子树使用，先进入 `web/` 目录。

### 1. 准备外部 PostgreSQL

本项目不自带数据库，也不提供默认连接配置。请准备一个可访问的 PostgreSQL 14+ 服务，并确保连接账号有建表权限。

启动或执行迁移时会自动检查目标数据库：如果连接串中的数据库不存在，会尝试连接 `postgres` / `template1` 自动创建；数据库就绪后会自动创建 `schema_migrations` 和业务表。账号没有 `CREATEDB` 权限时，请先由管理员手动创建数据库。

### 2. 配置环境变量

```bash
cp .env.example .env
```

Windows PowerShell 可用：

```powershell
Copy-Item .env.example .env
```

在 `.env` 中显式填写外部数据库连接，例如：

```text
DATABASE_URL=postgres://<user>:<password>@<host>:5432/<database>
```

也可以改用标准 `PGHOST` / `PGPORT` / `PGDATABASE` / `PGUSER` / `PGPASSWORD`。未配置时服务会拒绝启动。

### 3. 安装依赖并初始化数据库

```bash
npm install
npm run db:migrate   # 可选；npm start / npm run dev 启动时也会自动执行
```

`npm run db:migrate` 和启动流程都会自动建库（如果不存在）并执行未应用的迁移。

### 4. 启动

```bash
npm run dev     # 开发模式，文件变更自动重启
npm start       # 生产模式
```

启动后：

- 服务：http://localhost:3000
- API 说明：http://localhost:3000/api
- 健康检查：http://localhost:3000/api/health

> 访问 `/` 会打开 `public/index.html` 数据看板；蓝牙配网页面为 `/provision.html`，设备管理页面为 `/devices.html`，语音合成页面为 `/tts.html`。API 本身在 `/api` 和 `/v1/audio/speech`。

### 数据库自动创建失败

- `database "xxx" does not exist`：程序会尝试自动创建；若仍失败，通常是账号缺少 `CREATEDB` 权限。用管理员账号执行 `CREATE DATABASE xxx;`，或把 `DATABASE_URL` 指向已有数据库。
- `password authentication failed`：检查用户名、密码和 `DATABASE_URL` 是否正确。
- SSL 相关错误：平台要求 SSL 时设置 `PGSSL=true`；也可以直接在连接串中使用平台提供的 `sslmode` 参数。

## 前端页面

前端为无构建的静态页面，由 Express 直接托管：

| 路径 | 页面 | 说明 |
|---|---|---|
| `/` | 数据看板 | 测点状态、最新读数、噪声趋势、分时段对比和 CSV 导出 |
| `/provision.html` | 蓝牙配网 | 通过 Web Bluetooth 为 ESP32 写入 WiFi、主机名和 MAC；支持二维码令牌与 OOB 校验 |
| `/p?t=…&o=…` | 配网短链接 | 设备屏幕二维码使用，302 跳转到 `/provision.html` 并保留参数 |
| `/devices.html` | 设备管理 | 查看在线设备、修改地点/主机名、下发 OTA、远程播放语音 |
| `/tts.html` | 语音合成 | 在浏览器内调用 TTS 接口并播放或下载音频 |

数据看板使用 `GET /api/health`、`GET /api/points`、`GET /api/stats`、`GET /api/readings` 和 `GET /api/export.csv`，筛选条件会同步到请求参数；默认每 30 秒自动刷新，可手动暂停。

设备管理页面使用 `GET /api/devices`、`PATCH /api/devices/:device_id`、`POST /api/devices/:device_id/ota` 和 `POST /api/devices/:device_id/commands`。如果后端配置了 `INGEST_TOKEN`，页面顶部的“采集令牌”需要填写同一个值，写入类请求会通过 `X-API-Key` 发送。

蓝牙配网依赖浏览器的 Web Bluetooth，需要注意：

- 支持桌面版 Chrome / Edge 和 Android Chrome；iOS Safari、Firefox 默认不支持
- 页面必须通过 HTTPS 或 `localhost` 打开（用 `http://<局域网IP>:3000` 访问时浏览器不会启用 Web Bluetooth）
- 设备选择必须由用户点击按钮触发，浏览器不会自动扫描

## 作为 npm 包使用

`package.json` 已按标准 Node 包组织：

- `main` / `exports`：入口为 `src/index.js`，可导入 `createApp`、`config`、`pool` 等
- `bin`：提供 `echo-grid-server` 和 `echo-grid-migrate` 两个命令
- `files`：发布时包含 `src`、`migrations`、`scripts`、`public`、`firmware`、`.env.example`、`README.md`

在本机全局安装：

```bash
npm install -g .
echo-grid-migrate
echo-grid-server
```

全局运行时可把 `.env` 放在当前工作目录，或直接设置 `DATABASE_URL` 环境变量。

作为依赖嵌入其他 Node 项目：

```js
import { createApp } from 'echo-grid-web';

const app = createApp();
app.listen(3000);
```

检查发布内容：

```bash
npm pack --dry-run
```

当前 `private: true`，只用于本地或私有安装；如需发布到 npm，将其改为 `false` 并补充合适的 `license`。

## 环境变量

| 变量 | 默认值 | 说明 |
|---|---|---|
| `PORT` | `3000` | 服务监听端口，直接读取 `process.env.PORT` |
| `DATABASE_URL` | 无（必须配置） | 外部 PostgreSQL 连接串；目标库不存在时启动会自动创建；也可使用标准 `PGHOST` / `PGPORT` / `PGDATABASE` / `PGUSER` / `PGPASSWORD` |
| `PGSSL` | `false` | 是否启用数据库 SSL |
| `INGEST_TOKEN` | 空 | 设置后，写接口需要 `Authorization: Bearer <token>` 或 `X-API-Key: <token>` |
| `CORS_ORIGIN` | `*` | 允许跨域的来源，多个用逗号分隔 |
| `APP_TZ_OFFSET` | `+08:00` | 上报时间未带时区时按此偏移解释 |
| `ONLINE_WINDOW_MINUTES` | `5` | 超过多少分钟无新数据视为离线 |
| `DEFAULT_LIMIT` | `200` | 历史查询默认条数 |
| `MAX_LIMIT` | `5000` | 历史查询最大条数 |
| `MAX_EXPORT_ROWS` | `100000` | CSV 单次最大导出行数 |

## API

所有响应均为 JSON（CSV 导出和 TTS 音频除外）。时间统一返回带时区的 ISO 8601 字符串，例如 `2026-12-05T10:30:00+08:00`。

### API 索引

```http
GET /api
```

返回接口清单、支持的时段和当前时区偏移，可用于快速检查部署是否正常。

### 上报单条读数

```http
POST /api/readings
Content-Type: application/json
```

```json
{
  "point_id": "P01",
  "location": "教学楼A走廊",
  "time": "2026-12-05 10:30:00",
  "db": 62.3,
  "period": "课间",
  "pressure": 1013.2,
  "temperature": 25.6,
  "humidity": 60.2
}
```

- `point_id`：必填，1—32 位字母、数字、下划线或短横线
- `location`：必填，最长 128 字符
- `time`：可选，默认当前时间；支持 `YYYY-MM-DD HH:mm:ss`、ISO 8601、`YYYY-MM-DD`
- `db`：必填，0—200，保留 1 位小数
- `period`：可选，只能是 `课间` / `午休` / `放学`；省略时按时间推断
- `pressure`：可选，气压，单位 hPa，300—1100，保留 1 位小数
- `temperature`：可选，温度，单位 °C，-40—85，保留 1 位小数
- `humidity`：可选，相对湿度，单位 %RH，0—100，保留 1 位小数

三个传感器字段都是可选的；没有对应传感器的设备可以继续只上报 `db`，缺省值为 `null`。

成功返回 `201`：

```json
{
  "data": {
    "id": 1,
    "point_id": "P01",
    "location": "教学楼A走廊",
    "time": "2026-12-05T10:30:00+08:00",
    "db": 62.3,
    "period": "课间",
    "pressure": 1013.2,
    "temperature": 25.6,
    "humidity": 60.2,
    "created_at": "2026-12-05T10:30:02+08:00"
  }
}
```

### 批量上报

```http
POST /api/readings/batch
```

请求体为数组，或 `{ "readings": [ ... ] }`，单次最多 1000 条。用于 ESP32 断网恢复后补传。

### 查询历史读数

```http
GET /api/readings?point_id=P01&period=课间&from=2026-12-05%2008:00:00&to=2026-12-05%2012:00:00&limit=200&offset=0
```

| 参数 | 说明 |
|---|---|
| `point_id` | 可选，测点编号 |
| `period` | 可选，`课间` / `午休` / `放学` |
| `from` / `to` | 可选，时间范围（含端点） |
| `limit` | 可选，默认 200，最大 5000 |
| `offset` | 可选，默认 0 |

返回按时间升序排列，适合直接喂给 Chart.js。

### 每个测点的最新读数

```http
GET /api/readings/latest
```

返回 `{ "data": [ ... ] }`，按 `point_id` 排序，每个测点一条最新记录；字段与单条上报返回的 `data` 相同，没有数据的测点不会出现。

### 测点列表与在线状态

```http
GET /api/points
```

返回每个测点的最近位置、最新读数，以及是否在 `ONLINE_WINDOW_MINUTES` 内上报过：

```json
{
  "data": [
    {
      "point_id": "P01",
      "location": "教学楼A走廊",
      "created_at": "2026-12-05T08:00:00+08:00",
      "updated_at": "2026-12-05T10:30:02+08:00",
      "online": true,
      "last_reading": {
        "time": "2026-12-05T10:30:00+08:00",
        "db": 62.3,
        "period": "课间",
        "pressure": 1013.2,
        "temperature": 25.6,
        "humidity": 60.2
      }
    }
  ],
  "meta": { "online_window_minutes": 5 }
}
```

测点尚无任何读数时，`last_reading` 为 `null`。

### 汇总统计

```http
GET /api/stats?from=2026-12-05%2008:00:00&to=2026-12-05%2018:00:00
```

支持与历史查询相同的 `point_id` / `period` / `from` / `to` 过滤，返回：

- `overall`：总体平均值、最小值、最大值、条数
- `points`：按测点汇总，并附 `by_period` 分时段数据
- `periods`：按课间 / 午休 / 放学汇总，便于做分时段对比

### 导出 CSV

```http
GET /api/export.csv?point_id=P01&from=2026-12-05%2008:00:00
```

表头与 README 一致：

```csv
point_id,location,time,db,period,pressure,temperature,humidity
```

文件带 UTF-8 BOM，Excel 打开中文不乱码。

### 设备注册与管理

设备完成 BLE 配网、连上 WiFi 后，应调用 `POST /api/devices/register` 注册。注册会同时创建/更新对应的 `points` 记录，因此设备管理页和数据看板会立即出现该测点。

首次注册采用设备上报的 `point_id` / hostname / location。同一 `device_id` 重复注册时，后台已保存的这三个字段不会被设备旧值覆盖；之后以设备管理页的 `PATCH` 为权威来源，并通过心跳同步回设备。这样管理员修改地点后，设备重启不会把地点改回“未设置”。

```http
POST /api/devices/register
Content-Type: application/json
X-API-Key: <INGEST_TOKEN>
```

```json
{
  "device_id": "AA:BB:CC:DD:EE:FF",
  "point_id": "P01",
  "hostname": "echogrid-P01",
  "mac": "AA:BB:CC:DD:EE:FF",
  "location": "教学楼A走廊",
  "firmware_version": "0.1.0",
  "hardware": "esp32",
  "ip": "192.168.1.20",
  "rssi": -55
}
```

| 字段 | 必填 | 约束 |
|---|---|---|
| `device_id` | 是 | 1—64 位字母、数字、`:`、`_`、`-`；建议直接用 MAC |
| `point_id` | 是 | 1—32 位字母、数字、`_`、`-` |
| `hostname` | 否 | 最长 64 字符 |
| `mac` | 否 | `AA:BB:CC:DD:EE:FF` |
| `location` | 是 | 最长 128 字符 |
| `firmware_version` / `hardware` | 否 | 最长 32 字符 |
| `ip` | 否 | 合法 IPv4 / IPv6 |
| `rssi` | 否 | -127—20 |

设备列表与详情：

```http
GET /api/devices
GET /api/devices/:device_id
```

返回设备档案、在线状态（按 `ONLINE_WINDOW_MINUTES` 判断）、最新读数、当前 OTA 目标和 `target`。后台修改地点/主机名：

```http
PATCH /api/devices/:device_id
Content-Type: application/json
X-API-Key: <INGEST_TOKEN>

{ "location": "图书馆二楼", "hostname": "echogrid-L02" }
```

设备每 60 秒调用心跳接口，同时拉取后台配置、OTA 和待执行指令：

```http
POST /api/devices/:device_id/heartbeat
Content-Type: application/json
X-API-Key: <INGEST_TOKEN>

{ "firmware_version": "0.1.0", "ip": "192.168.1.20", "rssi": -55 }
```

响应中的 `data.config` 包含 `point_id` / `location` / `hostname` / `heartbeat_seconds` / `reading_seconds`；`data.ota` 是需要执行的固件；`data.command` 是一条已标记为 `delivered` 的待执行指令。设备执行完语音指令后调用：

```http
POST /api/devices/:device_id/commands/:command_id/ack
Content-Type: application/json
X-API-Key: <INGEST_TOKEN>

{ "status": "done", "result": { "message": "played" } }
```

远程语音指令：

```http
POST /api/devices/:device_id/commands
Content-Type: application/json
X-API-Key: <INGEST_TOKEN>

{ "type": "speak", "text": "上课铃即将响起" }
```

设备配置读取：

```http
GET /api/devices/:device_id/config
X-API-Key: <INGEST_TOKEN>
```

返回 `config`、`heartbeat_seconds`、`reading_seconds` 和 `ota`，可用于调试设备为什么没有拿到新配置。

### OTA 固件与下发

OTA 文件放在 `web/firmware/`，通过 `/firmware/*` 静态路径提供；供应商信息登记在 `web/firmware/manifest.json`：

```json
{
  "stable": {
    "version": "0.1.0",
    "url": "/firmware/echogrid-0.1.0.bin",
    "md5": "…",
    "size": 1234567,
    "notes": "首个 ESP-IDF 固件"
  },
  "beta": null
}
```

相关接口：

| 方法 | 路径 | 说明 |
|---|---|---|
| `GET` | `/api/devices/:device_id/ota` | 查看设备当前应执行的 OTA |
| `POST` | `/api/devices/:device_id/ota` | 后台按通道下发，body 可带 `{ "channel": "stable" }` |
| `DELETE` | `/api/devices/:device_id/ota` | 清除已下发的目标版本 |

`manifest.json` 中的 `url` 可以是 `/firmware/...` 相对路径，也可以是完整 `https://` 地址。相对路径对应的文件必须真实存在，否则接口返回 `OTA_NOT_AVAILABLE`。设备通过心跳拿到 `data.ota.url` 后使用 `esp_https_ota` 下载并写入 OTA 分区，完成后重启。设备重启上报的新 `firmware_version` 与 `target_version` 相同时，后台不再重复下发，固件也会跳过同版本 OTA，避免升级循环。

### 文字转语音（TTS）

TTS 接口同时挂载在两个路径，参数和返回完全一致：

```http
POST /api/tts
POST /v1/audio/speech
```

`/v1/audio/speech` 兼容常见 OpenAI TTS 客户端；`/api/tts` 是项目内别名。TTS 不写入数据库。

#### JSON 请求

```http
POST /api/tts
Content-Type: application/json
```

```json
{
  "input": "欢迎使用 EchoGrid 语音合成。",
  "voice": "zh-CN-XiaoxiaoNeural",
  "speed": 1.0,
  "pitch": 0,
  "volume": 0,
  "style": "general",
  "format": "pcm",
  "sample_rate": 16000
}
```

| 字段 | 默认值 | 说明 |
|---|---|---|
| `input` | 必填 | 要合成的文本，最长 10000 字符 |
| `voice` | `zh-CN-XiaoxiaoNeural` | Edge TTS 音色，如 `zh-CN-YunxiNeural` |
| `speed` | `1.0` | 语速，0.5—2.0 |
| `pitch` | `0` | 音调，-100—100 Hz |
| `volume` | `0` | 音量比例，-1—1 |
| `style` | `general` | `general` / `assistant` / `chat` / `customerservice` / `newscast` / `affectionate` / `calm` / `cheerful` / `gentle` / `lyrical` / `serious` |
| `format` | `mp3` | `mp3`、`pcm` 或 `wav`；也可用 `response_format` |
| `sample_rate` | MP3 为 24000，PCM/WAV 为 16000 | MP3 支持 16000 / 24000 / 48000；PCM/WAV 支持 8000 / 16000 / 24000 / 48000 |

行尾写 `[500]` 可以插入 500 ms 停顿，例如 `第一段[500]`。

#### 文件上传

也可以上传 UTF-8 编码的 `.txt` 文件，最大 500KB：

```http
POST /api/tts
Content-Type: multipart/form-data
```

表单字段：`file`（txt 文件），其余字段与 JSON 请求相同。

#### 返回格式

| `format` | Content-Type | 说明 |
|---|---|---|
| `mp3` | `audio/mpeg` | 24kHz 单声道 MP3，适合网页 `<audio>` 播放 |
| `pcm` | `audio/L16; rate=<采样率>; channels=1` | 16-bit 小端、单声道、无文件头，适合 ESP32 I2S 直接播放 |
| `wav` | `audio/wav` | 16-bit 单声道 WAV，带标准 RIFF 头 |

响应还会带上这些头，方便 ESP32 判断音频参数：

```text
X-Audio-Format: pcm
X-Audio-Sample-Rate: 16000
X-Audio-Channels: 1
X-Audio-Encoding: pcm_s16le
X-Audio-Bits-Per-Sample: 16
```

#### ESP32 示例

```cpp
HTTPClient http;
http.begin("http://<服务器IP>:3000/v1/audio/speech");
http.addHeader("Content-Type", "application/json");

String body = R"({
  "input": "你好，欢迎来到 EchoGrid。",
  "voice": "zh-CN-XiaoxiaoNeural",
  "format": "pcm",
  "sample_rate": 16000
})";

int status = http.POST(body);
// 读取 http.getStream()，按 16-bit 小端单声道 PCM 写入 I2S
```

`format=pcm` 返回的是裸 PCM，没有 WAV 头。ESP32 端只需要按 `sample_rate` 初始化 I2S，然后连续读取字节流即可。

### 健康检查

```http
GET /api/health
```

数据库可用时返回 `200`：

```json
{
  "status": "ok",
  "database": "ok",
  "time": "2026-12-05T10:30:00+08:00",
  "uptime_seconds": 3600
}
```

数据库不可用时返回 `503`，`status` 为 `error`、`database` 为 `unavailable`，并附带 `message`。

### 错误格式

```json
{
  "error": {
    "code": "VALIDATION_ERROR",
    "message": "db 必须在 0—200 之间"
  }
}
```

## 蓝牙配网（BLE Provisioning）

设备进入配网模式后广播名称 `EchoGrid-XXXX`，并在制造商自定义数据（AD type `0xFF`，company ID `0xFFFF`）中携带 8 字节随机令牌。设备屏幕同时显示二维码：

```text
https://echogrid.cc.cd/p?t=<base64url token>&o=<base64url oob>
```

- `t` 是广播令牌，网页用 `manufacturerData` 过滤，避免用户选错设备。
- `o` 是 16 字节应用层 OOB 密钥，网页连接后先发送它，设备校验通过才接受 WiFi 参数。
- 二维码本身是带外通道；设备屏幕是唯一可信来源。Web Bluetooth 无法把 OOB 数据注入操作系统原生配对栈，因此这里使用“应用层 OOB + 二维码”，而不是 LE Secure Connections 原生 OOB。该限制在 iOS Safari / Firefox 上更明显，配网请使用 Chrome / Edge。

`/provision.html` 通过 Web Bluetooth 连接设备，先开启 TX 通知，再发送 OOB 校验包，最后向 RX 写入 UTF-8 JSON。

### GATT 接口

| 用途 | UUID | 属性 |
|---|---|---|
| Service | `6E400001-B5A3-F393-E0A9-E50E24DCCA9E` | Primary Service |
| RX | `6E400002-B5A3-F393-E0A9-E50E24DCCA9E` | `Write`, `WriteWithoutResponse` |
| TX | `6E400003-B5A3-F393-E0A9-E50E24DCCA9E` | `Notify` |

设备希望协商 MTU 185；JSON 较长时网页优先使用 `writeValueWithResponse`，设备支持 Bluedroid 的 prepare write / execute write 长写重组，单包上限 512 字节。Web Bluetooth 不提供设置 MTU 的 API，页面不会主动修改设备 MTU。

### 请求格式

第一步，发送 OOB 校验包（`o` 参数原样放入）：

```json
{ "oob": "二维码中的 o 参数" }
```

设备校验通过后通知 `0x02`（`PROV_OOB_OK`）；失败返回 `0x16`，未认证直接写 WiFi 参数返回 `0x17`。第二步，向 RX 写入配网 JSON：

```json
{
  "ssid": "Campus-WiFi",
  "pass": "password",
  "hostname": "echogrid-P01",
  "mac": "AA:BB:CC:DD:EE:FF"
}
```

| 字段 | 必填 | 约束 |
|---|---|---|
| `oob` | 是（单独一包或与 `ssid` 同包） | 与二维码 `o` 参数一致的 base64url 字符串 |
| `ssid` | 是 | 1—32 字节 |
| `pass` | 是 | 0—64 字节；开放网络传空字符串 |
| `hostname` | 否 | 0—31 字节；省略时用 `echogrid-XXXX` |
| `mac` | 否 | 17 字节，格式 `XX:XX:XX:XX:XX:XX`；省略时用设备 STA MAC |

长度均按 UTF-8 编码后的字节数计算，不是字符数。设备会用 `hostname` 生成 `point_id`，默认地点为“未设置”，联网注册后可在设备管理页远程修改。

### 通知格式

TX 通知的第一个字节为返回码，其余字节为 UTF-8 消息；成功时为设备拿到的 IP。

| 返回码 | 名称 | 说明 |
|---|---|---|
| `0x00` | `PROV_OK` | 配网成功，消息为 IP，设备已注册，3 秒后重启 |
| `0x01` | `PROV_ACCEPTED` | 配网请求已接收，正在连接 WiFi |
| `0x02` | `PROV_OOB_OK` | OOB 校验通过，可以发送 WiFi 参数 |
| `0x10` | `PROV_ERR_INVALID_JSON` | 不是合法 JSON |
| `0x11` | `PROV_ERR_MISSING_SSID` | 缺少 `ssid` |
| `0x12` | `PROV_ERR_SSID_LEN` | SSID 长度不在 1—32 字节 |
| `0x13` | `PROV_ERR_PASS_LEN` | 密码长度超过 64 字节 |
| `0x14` | `PROV_ERR_HOST_LEN` | 主机名超过 31 字节 |
| `0x15` | `PROV_ERR_MAC_FORMAT` | MAC 格式错误 |
| `0x16` | `PROV_ERR_OOB` | OOB 校验失败，请重新扫描二维码 |
| `0x17` | `PROV_ERR_NOT_AUTH` | 尚未完成 OOB 校验 |
| `0x18` | `PROV_ERR_NVS_WRITE` | NVS 写入失败 |
| `0x19` | `PROV_ERR_REGISTER` | 注册到后台失败（设备仍会重启并重试） |
| `0x20` | `PROV_ERR_WIFI_TIMEOUT` | WiFi 连接超时 |
| `0x21` | `PROV_ERR_WIFI_AUTH` | WiFi 认证失败 |
| `0x22` | `PROV_ERR_WIFI_NO_AP` | 找不到指定热点 |
| `0x30` | `PROV_ERR_BUSY` | 设备忙，上一请求仍在处理 |

### 交互时序

1. 扫描设备屏幕二维码，打开 `/p?t=…&o=…`；网页用 `manufacturerData` 的 `companyIdentifier: 0xFFFF` 和 `dataPrefix: token` 过滤设备。
2. 连接后获取 Service，再获取 RX / TX 特征，先订阅 TX 通知（`startNotifications`）。
3. 向 RX 写入 `{ "oob": "…" }`；等待 `0x02`。失败收到 `0x16` / `0x17` 时停止，提示重新扫码。
4. 收到 `0x02` 后再写入 SSID / 密码 / 主机名 / MAC；同一时间只允许一个请求。
5. WiFi 连接最长等待 15 秒，随后设备还可能调用注册接口；最终收到 `0x00`、`0x19` 或 `0x2X`。
6. 收到 `0x00` 后设备 3 秒后重启并断开蓝牙；收到 `0x19` 表示 WiFi 已保存但后台注册失败，设备重启后会继续重试；收到 `0x30` 时等当前请求结束后再重试。
7. 配网模式空闲 5 分钟后自动重启；设备重启后根据 NVS 中的 WiFi 配置联网、注册并开始上报。

## ESP32 上报示例

仓库的 `firmware/` 已提供 ESP-IDF 5.2+ 工程（`main/` 下为 C 模块），包含 I2S 麦克风/功放、AHT20+BMP280、SSD1306 四行界面、二维码 BLE 配网、设备注册、心跳、远程语音和 OTA。下面的 Arduino 片段仅用于说明最小 HTTP 上报格式。

ESP32 只需发送 HTTP POST：

```cpp
HTTPClient http;
http.begin("http://<服务器IP>:3000/api/readings");
http.addHeader("Content-Type", "application/json");
if (INGEST_TOKEN[0]) {
  http.addHeader("X-API-Key", INGEST_TOKEN);
}

String body = String("{\"point_id\":\"P01\",\"location\":\"教学楼A走廊\",\"time\":\"")
  + timeStr + "\",\"db\":" + String(db, 1)
  + ",\"period\":\"" + period + "\"}";

int status = http.POST(body);
```

## 测试

```bash
npm test
```

单元测试覆盖时间解析、时段推断、字段校验、设备注册/更新/指令校验、OTA manifest、查询参数、CSV 输出、TTS 参数和数据库辅助逻辑，运行 `npm test` 不需要预先准备数据库。

## 与前端 / 子树的约定

`web` 按“可独立成仓库、再由主仓库以 git subtree 引入”的方式组织：

- 后端代码、迁移、测试位于本仓库根目录（主仓库中的 `web/`）
- 前端代码全部放入 `public/`（主仓库中的 `web/public`），不修改后端目录
- `public/` 由 Express 直接托管，未知 GET 路径回退到 `public/index.html`，因此前端可以使用 History 路由

配置好独立仓库地址后，在根仓库使用：

```bash
git subtree add   --prefix=web <web-repo-url> main --squash
git subtree pull  --prefix=web <web-repo-url> main --squash
git subtree push  --prefix=web <web-repo-url> main
```

## 数据与隐私

数据库保存测点编号、位置描述、采集时间、分贝值、时段、可选的温度/湿度/气压，以及设备档案（设备 ID、主机名、MAC、固件版本、IP、RSSI、在线时间和 OTA 目标）。设备指令的文本内容会暂存于 `device_commands`，完成后保留状态和结果。后端不保存音频，也不保存蓝牙配网写入的 WiFi 密码；SSID、密码和 OOB 密钥只写入设备 NVS，配网数据不经过后端。二维码中的 OOB 密钥只在本次配网周期内有效，设备重启后会重新生成。

## TTS 来源与许可证

TTS 页面与接口参考并移植自 [ssrsss/ttsapi](https://github.com/ssrsss/ttsapi)（上游原始项目：[wangwangit/tts](https://github.com/wangwangit/tts)）。原项目采用 MIT License，许可证全文如下：

```text
MIT License

Copyright (c) 2025 一只会飞的旺旺

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
```
