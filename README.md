# EchoGrid（校园噪声地图）

基于 ESP32 与网页可视化的校园噪声采集、展示与热力图研究设计。

> 华南师大附中第一届科技创新研究设计大赛 · 信息技术与工程方向  
> 队伍：高一（10）班 陈瀚
> 状态：研究设计阶段（2026.11—2026.12）

---

## 1. 项目简介

EchoGrid 用 ESP32 + 数字麦克风在校园不同测点采集噪声分贝，通过本地 Web 接口或 WiFi 上传，在网页上实时显示分贝值、历史曲线和校园平面图噪声热力图，并支持按课间 / 午休 / 放学分时段对比，为校园噪声治理提供低成本、可视化的数据支持。

**当前阶段目标：** 完成《研究设计》，并跑通“ESP32 采集 → 网页显示”的最小链路。  
**后续阶段目标：** 科技节前完善多测点采集、校园热力图和分时段对比。

---

## 2. 系统架构

```
INMP441 麦克风
      │ I2S
      ▼
   ESP32
   ├─ 计算Leq
   ├─ 本地 Web 返回 JSON（Level 1）
   └─ WiFi 上传到云端（Level 2）
      │
      ▼
   网页看板
   ├─ 实时分贝数值
   ├─ 历史曲线（Chart.js）
   ├─ 测点列表与状态
   ├─ 校园平面图噪声热力图
   └─ 分时段切换 / CSV 导出
```

**两级实现：**
- **Level 1（12月前验证）**：ESP32 开热点或连校园 WiFi，作为简易 Web 服务器返回 JSON；手机/电脑浏览器打开网页，显示当前分贝和最近数据。
- **Level 2（科技节完善）**：多测点数据上传到 Node.js 后端（PostgreSQL），网页用 Chart.js 画曲线，用校园底图 + 彩色圆点/色阶做热力图，支持分时段切换。

---

## 3. 硬件清单

| 组件 | 数量 | 用途 | 备注 |
|---|---|---|---|
| ESP32 开发板 | 1—2 | 主控、WiFi、Web 服务 | 已有 |
| INMP441 I2S 麦克风 | 1—2 | 采集声音 | 核心传感器 |
| OLED 显示屏（可选） | 1 | 现场显示分贝 | 便于调试 |
| 面包板 + 杜邦线 | 若干 | 连接 | — |
| 移动电源 | 1 | 移动采集供电 | — |

> 安全说明：本项目只使用低压直流电，不接触 220V 市电。

---

## 4. 软件技术栈

- **固件**：Arduino C++
- **传感器驱动**：I2S 麦克风库
- **通信**：ESP32 本地 HTTP 服务 / WiFi POST
- **后端**：Node.js + Express（`web/`，标准 npm 包，作为独立子树维护）
- **数据库**：PostgreSQL（测点、分贝读数、时段）
- **前端**：HTML + CSS + JavaScript
- **语音合成**：Edge TTS 代理，支持 MP3 / PCM / WAV（ESP32）
- **图表**：Chart.js
- **热力图**：校园平面图底图 + SVG/Canvas 彩色圆点，按距离加权简易插值
- **数据格式**：JSON，可导出 CSV

---

## 5. 目录结构（建议）

```
echo-grid/
├── README.md
├── firmware/                 # ESP32 采集程序
│   ├── main.ino              
│   └── echo.cpp     
├── web/                      # 网页看板 + Node.js 后端（独立子树）
│   ├── src/                  # 后端 API（Express + PostgreSQL）
│   ├── migrations/           # 数据库表结构
│   ├── public/               # 前端静态文件（数据看板 / 蓝牙配网 / TTS）
│   │   ├── index.html        # 数据看板
│   │   ├── provision.html    # 蓝牙配网
│   │   └── tts.html          # 语音合成
│   │   ├── css/
│   │   ├── js/
│   │   │   ├── chart.js
│   │   │   └── heatmap.js
│   │   └── assets/
│   │       └── campus-map.png # 校园平面图底图
│   ├── package.json          # 标准 npm 包配置
│   └── README.md             # 后端启动与接口文档
├── data/
│   ├── raw/                  # 原始采集数据
│   └── processed/            # 整理后的数据、CSV
├── docs/
│   ├── 研究设计.docx          
│   ├── 测点布局图.png
│   └── 校准记录.md
└── .gitignore
```

---

## 6. 数据格式

ESP32 返回或上传的 JSON 建议统一为：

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

字段说明：

| 字段 | 类型 | 说明 |
|---|---|---|
| point_id | string | 测点编号，如 P01 |
| location | string | 测点位置描述 |
| time | string | 采集时间 |
| db | number | 平均分贝值 |
| period | string | 时段：课间 / 午休 / 放学 |
| pressure | number | 可选，气压，单位 hPa，300—1100 |
| temperature | number | 可选，温度，单位 °C，-40—85 |
| humidity | number | 可选，相对湿度，单位 %RH，0—100 |

`pressure`、`temperature`、`humidity` 都是可选字段，保留 1 位小数；没有对应传感器的旧设备可以继续只上报 `db`。

CSV 表头：`point_id,location,time,db,period,pressure,temperature,humidity`

---

## 7. 快速开始（Level 1）

1. 给 ESP32 编写程序。
2. 按接线图连接 INMP441（I2S：SCK / WS / SD / VCC / GND）。
3. 编译并刷入固件
4. 浏览器访问 ESP32 的 IP 地址，应能看到 JSON 或简易页面。
5. 按 `web/README.md` 启动后端（Node.js + PostgreSQL），浏览器访问 `http://localhost:3000`，确认能读取并显示数据；前端文件放在 `web/public`。首次启动会自动创建数据库和表（数据库账号需有 `CREATEDB` 权限），详见 `web/README.md`。

当前用手机 APP 验证方法，后续 ESP32 自动采集

---

## 8. 校准方法

低成本麦克风不能直接等同于专业声级计。校准步骤：

1. 在同一位置、同一时段，用手机分贝 APP 和 ESP32 同时测量。
2. 记录多组数据，计算 ESP32 读数与参考读数的偏移量或比例关系。
3. 后续数据统一按该关系修正。
4. 校准记录写入 `docs/校准记录.md`。

---

## 9. 分工

| 角色 | 姓名 | 主责 |
|---|---|---|
| 组长 / 统筹与文档、接口、数据库 | 陈瀚 | 进度、研究设计撰写、网页需求、统稿提交 |
| 硬件 | XXX | ESP32 + INMP441、校准、JSON 接口 |
| 网页 | XXX | 数据整理、Chart.js 曲线、校园热力图、分时段对比 |

**协作规则：**
- 数据、截图、草图放共享文件夹，命名：`日期_测点编号_时段`。
- 比赛禁止 AI 代写代做，AI 仅用于查资料、理思路，正文自己写。

---

## 10. 时间线

| 时间 | 任务 |
|---|---|
| 11/27—11/30 | 组队、定题、建仓库、画系统架构草图 |
| 12/1—12/5 | 跑通单点采集；手机 APP 校准；网页 P0（实时值 + 曲线 + 数据表） |
| 12/6—12/9 | 补测 3—5 个点；校园热力图草图；分时段切换 |
| 12/10—12/12 | 统稿研究设计，补齐六项内容 |
| 12/13—12/14 | 转 Word/PDF，按“班级+组长+作品名称”命名 |
| 12/15 前 | 学习委员统一发送至 hfkxjy@126.com |

---

## 11. 风险与预案

| 风险 | 预案 |
|---|---|
| INMP441 未到货 | 先用手机分贝 APP 采真实数据，网页照常搭 |
| WiFi 不稳定 | 保留 SD 卡 / 串口 CSV 离线备份 |
| 网页开发慢 | 先用 Chart.js 模板 + 假数据搭 P0，再替换真实数据 |
| 热力图复杂 | 先用彩色圆点 + 简易插值，不追求专业 GIS |
| 隐私问题 | 只存分贝值、时间和测点编号，不录音 |

---

## 12. 比赛提交提醒

- 作品形式：**研究设计**，不要求完整研究报告。
- 研究设计六项：选题名称、背景与研究问题、目标与预期成果、思路方法与技术路线、可行性分析、创新点与应用价值。

---

## 13. 声明

EchoGrid 为华南师大附中第一届科技创新研究设计大赛参赛作品，由本组独立完成。AI 工具仅用于资料检索和思路整理，不用于代写研究设计或代替本人完成核心工作。

---

## 14. TTS 来源与许可证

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
