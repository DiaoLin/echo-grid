#include <WiFi.h>
#include <WebServer.h>
#include <HTTPClient.h>
#include <WiFiClientSecure.h>
#include <driver/i2s.h>
#include <ArduinoJson.h>
#include <Preferences.h>
#include <NimBLEDevice.h>
#include <Wire.h>
#include <U8g2lib.h>
#include <Adafruit_AHTX0.h>
#include <math.h>
#include <time.h>
#include <ctype.h>
#include <esp_system.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <freertos/queue.h>
#include <freertos/semphr.h>
// ============================================================================
// SECTION 1 — 配置
// ============================================================================
#define API_BASE        "https://echogrid.cc.cd"
#define INGEST_TOKEN    ""                    // 后端设了则填

#define POINT_ID        "P01"
#define LOCATION        "教学楼A走廊"

#define MIC_I2S_PORT    I2S_NUM_0
#define MIC_SCK_PIN     26
#define MIC_WS_PIN      25
#define MIC_SD_PIN      33                    // 原 22 让给 I2C SCL
#define MIC_SAMPLE_RATE 32000
#define MIC_FRAME       512

#define AMP_I2S_PORT    I2S_NUM_1
#define AMP_BCLK_PIN    27
#define AMP_LRC_PIN     14
#define AMP_DIN_PIN     13
#define AMP_SAMPLE_RATE 16000

#define I2C_SDA_PIN     21
#define I2C_SCL_PIN     22

#define LEQ_DURATION    5.0f
#define CALIB_OFFSET    120.0f
#define ENABLE_A_WEIGHTING 1

#define ALARM_LEQ_DBA     65.0f
#define ALARM_CONFIRM_WIN 3
#define ALARM_COOLDOWN_MS 60000
#define ALARM_RECOVER_WIN 6

#define UPLOAD_INTERVAL   5000
#define MAX_CACHE_NUM     50
#define QUEUE_DEPTH       8
#define UPLOAD_TASK_STACK 16384
#define ENABLE_DEVICE_SEQ 0

#define TZ_OFFSET_SEC  (8 * 3600)
#define TZ_SUFFIX      "+08:00"

// ============================================================================
// SECTION 2 — 证书
// ============================================================================
static const char ROOT_CA_PEM[] = R"(
-----BEGIN CERTIFICATE-----
MIIE2zCCAsOgAwIBAgIRAKICU/FfJpHAXcHOE7m8yk4wDQYJKoZIhvcNAQELBQAw
LjELMAkGA1UEBhMCVVMxDTALBgNVBAoTBElTUkcxEDAOBgNVBAMTB1Jvb3QgWVIw
HhcNMjUwOTAzMDAwMDAwWhcNMjgwOTAyMjM1OTU5WjAzMQswCQYDVQQGEwJVUzEW
MBQGA1UEChMNTGV0J3MgRW5jcnlwdDEMMAoGA1UEAxMDWVIxMIIBIjANBgkqhkiG
9w0BAQEFAAOCAQ8AMIIBCgKCAQEAoVi8X2xCYgMXvJxNPKp/oF13UMgmPABB07VC
LNDtoXmt9luEZNJSBV10VyT1Pz6LD8Zq1d2gc43WNl1AdRrj4sEnazbOiz0nPpmG
Bp2hui49oZtDIY6wdKeZAi5BbNU20CH6RSBBMLSQ9cXrH8dxdv4PAJ45ssGML68U
SE3BsjC2a6cAN9L5CgXVIQi5tfNiTPoFZZ3S0OlXqLmmtdV95udWAb5b6e/F49Di
CsH0Y00Ag72BVIb1hzynmKe+X0mERBTtsb3BwmpV9ipeBjMLoR/D9cHxHQCWoi5l
TmXwY015J5rGelz1nZjJuxc2kioaX29XJBnhMkP531rSdG5uMwIDAQABo4HuMIHr
MA4GA1UdDwEB/wQEAwIBhjATBgNVHSUEDDAKBggrBgEFBQcDATASBgNVHRMBAf8E
CDAGAQH/AgEAMB0GA1UdDgQWBBQfLzW+RhSCzUCxrnksVXj699Ro+zAfBgNVHSME
GDAWgBTe51tg0CJtQCh9Pw0B/qS1UrRRlDAyBggrBgEFBQcBAQQmMCQwIgYIKwYB
BQUHMAKGFmh0dHA6Ly95ci5pLmxlbmNyLm9yZy8wEwYDVR0gBAwwCjAIBgZngQwB
AgEwJwYDVR0fBCAwHjAcoBqgGIYWaHR0cDovL3lyLmMubGVuY3Iub3JnLzANBgkq
hkiG9w0BAQsFAAOCAgEA0+zvMq3kHig1ddTmmm+RibTr9/RpX7k4buanMMRqbV/y
IvP82zAHN3mvaw+cASuVsdpd0ikjhr4hnhJQLQOzOp2ccKrsdGOAgo0vddeISFAq
EWEV4lmUM3vFF796up+bSgmJ1u6RupDCMxDgF8M3eLvGuj6L0lu3zkQ0KuQLnKxL
tB0oQqn1Idg5CuuGpMvQzk29Pa3D/qHurc0EIM9SxukQuJqq63lxsYyRQFU8yMBO
hq1w5LbfaWNRrz1uklOfI/pYkAb2E2MTZrAMQkBIE2S8Jt1F8gRc96o/xOsrgvSk
a84AisX6xq1lz1Z7jGvrnXc4TMcjxZTjiTaihcYI1JIXZiLtEMSCa5l3cu8YWd6z
dLRQlqRdclVjuQfNHawRJ6GWlkK0QJosivTKwdBw3KxEtzGo8yMHERbsy57gP1UX
HOMcmZYQC0gtyR3SxfenIM/MxC3Ia2Ypab/kQ/CTnlIn2KQ5JUC6NYrGCbhFN9bp
5lKJStEwCUnLpntcrXk5XVDCNv/5RyWpRThkGOV7GetKkQ0qAY8hCzWK6oqnAhDZ
cjlYVdWfqOw3DIOX6EDNBgAqHarRVxyF9QZdOaXSyPJ0ueD2BYJEBgaCGQ8rAaU/
Qc123V5LTXDZW4CcsPBDyhy4v+c8hClAyw/IkJlfBqxB9D+/wvIMHgECZ4ptP6o=
-----END CERTIFICATE-----
)";

// ============================================================================
// SECTION 3 — 全局状态
// ============================================================================
struct ReadingItem {
  char     point_id[16];
  char     location[64];
  char     time_iso[40];      // 可为空（离线时），由 backfillTime 补齐
  uint32_t uptime_ms;         // 采集时刻的 millis()，用于离线补时间
  float    db;
  char     period[16];
  uint32_t seq;               // 内部排序
};

// DSP 状态
static float energySum = 0.0f;
static float sumT      = 0.0f;
static volatile float lastLeq  = 0.0f;
static volatile float lastLp   = -120.0f;
static volatile bool  leqValid = false;
static volatile bool  leqDirty = false;

// 温湿度（volatile，需要拷贝到局部再赋值给 ArduinoJson）
static Adafruit_AHTX0  s_aht;
static volatile float  g_tempC = NAN;
static volatile float  g_humRH = NAN;
static volatile bool   g_ahtOk = false;

// 队列 / 缓存
static QueueHandle_t      uploadQueue  = NULL;
static SemaphoreHandle_t  cacheMutex   = NULL;
static SemaphoreHandle_t  g_i2cMutex   = NULL;
static ReadingItem        cacheBuf[MAX_CACHE_NUM];
static int                cacheHead = 0;
static int                cacheCnt  = 0;
static uint32_t           g_maxUploadSeq = 0;
static ReadingItem        uploadBatchBuf[MAX_CACHE_NUM];

// TLS（仅 uploadTask 用）
static WiFiClientSecure g_tlsClient;
static bool             g_tlsCaInjected = false;

// BLE 配网 — 回调只置标志，主循环处理
static NimBLECharacteristic* g_bleTx = nullptr;
static volatile bool g_bleBusy = false;
static volatile bool g_bleDone = false;
static char     g_blePayload[512];
static size_t   g_bleLen = 0;
static volatile bool g_blePending = false;

// TTS 队列
struct TtsJob { char text[128]; };
static QueueHandle_t g_ttsQueue = NULL;

static uint32_t g_seq = 0;
static uint32_t lastUploadTick = 0;
static bool     ntpLogPrinted  = false;

WebServer server(80);

// ============================================================================
// SECTION 4 — 工具
// ============================================================================
static void copyToBuf(char* dst, size_t cap, const String& s)
{
  if (!cap) return;
  size_t n = s.length();
  if (n >= cap) { Serial.printf("[Buf] trunc %u->%u\n", (unsigned)n, (unsigned)(cap-1)); n = cap-1; }
  memcpy(dst, s.c_str(), n); dst[n] = '\0';
}

// RFC 1982 序列号比较（处理 32bit 回绕）
static inline bool seqNewer(uint32_t a, uint32_t b) {
  return (int32_t)(a - b) > 0;
}

static String getISO8601Time()
{
  static time_t lastSec = 0;
  time_t now = time(nullptr);
  if (lastSec && now + 2 < lastSec) {
    Serial.printf("[NTP] back-jump %ld->%ld\n", (long)lastSec, (long)now);
    return "";
  }
  if (now > lastSec) lastSec = now;

  struct tm t;
  localtime_r(&now, &t);
  if (t.tm_year < (2020 - 1900)) {
    if (!ntpLogPrinted) { Serial.println("[NTP] not ready"); ntpLogPrinted = true; }
    return "";
  }
  ntpLogPrinted = false;
  char buf[32];
  strftime(buf, sizeof(buf), "%Y-%m-%dT%H:%M:%S" TZ_SUFFIX, &t);
  return String(buf);
}

// 用 uptime_ms 反推时间戳；NTP 未就绪返回 false
static bool backfillTime(ReadingItem& item)
{
  if (item.time_iso[0] != '\0') return true;

  time_t now = time(nullptr);
  struct tm t;
  localtime_r(&now, &t);
  if (t.tm_year < (2020 - 1900)) return false;

  uint32_t elapsedMs = millis() - item.uptime_ms;   // 无符号减法，回绕安全
  if (elapsedMs > 7UL * 24 * 3600 * 1000) return false;   // >7天视为异常

  time_t est = now - (time_t)(elapsedMs / 1000);
  struct tm et;
  localtime_r(&est, &et);
  strftime(item.time_iso, sizeof(item.time_iso), "%Y-%m-%dT%H:%M:%S" TZ_SUFFIX, &et);
  return true;
}

static void wifiServiceTick()
{
  static uint32_t reconnectTimer = 0;
  wl_status_t st = WiFi.status();
  if (st == WL_CONNECTED) return;
  if (!(st == WL_DISCONNECTED || st == WL_CONNECT_FAILED ||
        st == WL_NO_SSID_AVAIL || st == WL_CONNECTION_LOST)) return;
  if (millis() - reconnectTimer > 5000) {
    reconnectTimer = millis();
    Serial.printf("[WiFi] reconnect st=%d\n", st);
    WiFi.disconnect();
    WiFi.begin();
  }
}

// ============================================================================
// SECTION 5 — A 计权
// ============================================================================
struct Biquad {
  float b0, b1, b2, a1, a2, z1, z2;
  void reset() { z1 = z2 = 0; }
  inline float process(float x) {
    float y = b0*x + z1;
    z1 = b1*x - a1*y + z2;
    z2 = b2*x - a2*y;
    return y;
  }
};

#if ENABLE_A_WEIGHTING
static Biquad g_aW[3];
static void designAWeighting(float fs)
{
  const float f1=20.598997f, f2=107.65265f, f3=737.86223f, f4=12194.217f;
  const float K = 2.0f*fs, P = 2.0f*(float)M_PI;
  float zp1=(K-P*f1)/(K+P*f1), zp2=(K-P*f2)/(K+P*f2);
  float zp3=(K-P*f3)/(K+P*f3), zp4=(K-P*f4)/(K+P*f4);

  g_aW[0].b0=1; g_aW[0].b1=-2; g_aW[0].b2=1;
  g_aW[0].a1=-2*zp4; g_aW[0].a2=zp4*zp4;
  g_aW[1].b0=1; g_aW[1].b1=0; g_aW[1].b2=0;
  g_aW[1].a1=-2*zp1; g_aW[1].a2=zp1*zp1;
  g_aW[2].b0=1; g_aW[2].b1=0; g_aW[2].b2=0;
  g_aW[2].a1=-(zp2+zp3); g_aW[2].a2=zp2*zp3;

  float w = P*1000.0f/fs, cw=cosf(w), sw=sinf(w), c2=cosf(2*w), s2=sinf(2*w);
  float gain = 1.0f;
  for (int s = 0; s < 3; s++) {
    float nr = g_aW[s].b0 + g_aW[s].b1*cw + g_aW[s].b2*c2;
    float ni = -(g_aW[s].b1*sw + g_aW[s].b2*s2);
    float dr = 1.0f + g_aW[s].a1*cw + g_aW[s].a2*c2;
    float di = -(g_aW[s].a1*sw + g_aW[s].a2*s2);
    gain *= sqrtf(nr*nr+ni*ni) / sqrtf(dr*dr+di*di);
  }
  float n = 1.0f / gain;
  g_aW[0].b0 *= n; g_aW[0].b1 *= n; g_aW[0].b2 *= n;
  for (auto& b : g_aW) b.reset();
  Serial.printf("[A-weight] fs=%d norm=%.4f\n", (int)fs, n);
}
#endif

// ============================================================================
// SECTION 6 — I2S 麦克风 + Leq + 报警
// ============================================================================
static const i2s_config_t MIC_CFG = {
  .mode = (i2s_mode_t)(I2S_MODE_MASTER | I2S_MODE_RX),
  .sample_rate = MIC_SAMPLE_RATE,
  .bits_per_sample = I2S_BITS_PER_SAMPLE_32BIT,
  .channel_format = I2S_CHANNEL_FMT_ONLY_LEFT,
  .communication_format = I2S_COMM_FORMAT_STAND_I2S,
  .intr_alloc_flags = ESP_INTR_FLAG_LEVEL1,
  .dma_buf_count = 8, .dma_buf_len = 1024,
  .use_apll = false, .tx_desc_auto_clear = false, .fixed_mclk = 0
};

static const i2s_pin_config_t MIC_PIN = {
  .mck_io_num = I2S_PIN_NO_CHANGE,
  .bck_io_num = MIC_SCK_PIN,
  .ws_io_num  = MIC_WS_PIN,
  .data_out_num = I2S_PIN_NO_CHANGE,
  .data_in_num  = MIC_SD_PIN
};

static void playTts(const char* text);   // forward

static bool readInstantLp(float& outLp, uint32_t& outN)
{
  static int32_t sample[MIC_FRAME];
  uint32_t br = 0;
  esp_err_t r = i2s_read(MIC_I2S_PORT, sample, sizeof(sample), &br, pdMS_TO_TICKS(100));
  if (r != ESP_OK || br == 0 || (br & 3)) return false;

  uint32_t n = br >> 2;
  outN = n;
  float sumSq = 0.0f;
  for (uint32_t i = 0; i < n; i++) {
    float s = (float)(sample[i] >> 8) * (1.0f / 8388608.0f);
#if ENABLE_A_WEIGHTING
    s = g_aW[0].process(s);
    s = g_aW[1].process(s);
    s = g_aW[2].process(s);
#endif
    sumSq += s * s;
  }
  float rms = sqrtf(sumSq / (float)n);
  if (rms < 1e-6f) rms = 1e-6f;
  float lp = 20.0f * log10f(rms) + CALIB_OFFSET;
  if (!isfinite(lp)) { Serial.println("[DSP] non-finite Lp"); return false; }
  outLp = lp;
  lastLp = lp;
  return true;
}

static void updateLeq()
{
  static int  overCnt = 0, underCnt = 0;
  static bool alarmActive = false;
  static uint32_t lastAlarmMs = 0;

  float lp; uint32_t n;
  if (!readInstantLp(lp, n)) return;

  float dT = (float)n / MIC_SAMPLE_RATE;
  float E  = powf(10.0f, lp / 10.0f);
  if (!isfinite(dT) || dT <= 0 || !isfinite(E)) return;

  energySum += E * dT;
  sumT      += dT;

  bool   gotWindow = false;
  float  winLeq    = 0.0f;

  while (sumT >= LEQ_DURATION) {
    const float winT = LEQ_DURATION;
    const float winE = energySum * (winT / sumT);
    if (winE > 0 && isfinite(winE)) {
      float leq = 10.0f * log10f(winE / winT);
      if (isfinite(leq)) {
        lastLeq  = leq;
        leqValid = true;
        leqDirty = true;
        gotWindow = true;
        winLeq   = leq;
      }
    }
    energySum -= winE;
    sumT      -= winT;
    if (sumT < 1e-6f) { sumT = 0; energySum = 0; break; }
  }

  // 报警判定：每帧只判一次（不放在 while 里避免多计）
  if (gotWindow) {
    if (winLeq > ALARM_LEQ_DBA) {
      overCnt++; underCnt = 0;
      if (!alarmActive && overCnt >= ALARM_CONFIRM_WIN &&
          millis() - lastAlarmMs > ALARM_COOLDOWN_MS) {
        alarmActive = true;
        lastAlarmMs = millis();
        playTts("当前噪声超标，请降低音量");
      }
    } else {
      underCnt++; overCnt = 0;
      if (alarmActive && underCnt >= ALARM_RECOVER_WIN) alarmActive = false;
    }
  }
}

// ============================================================================
// SECTION 7 — NVS 网络配置（仅 4 字段）
// ============================================================================
struct NetworkConfig {
  char ssid[33];
  char pass[65];
  char hostname[32];
  char mac[18];
};

static bool nvsLoadNet(NetworkConfig& c)
{
  Preferences p;
  if (!p.begin("netcfg", true)) return false;
  bool ok = p.isKey("ssid");
  if (ok) {
    memset(&c, 0, sizeof(c));
    p.getString("ssid", c.ssid, sizeof(c.ssid));
    p.getString("pass", c.pass, sizeof(c.pass));
    p.getString("hostname", c.hostname, sizeof(c.hostname));
    p.getString("mac", c.mac, sizeof(c.mac));
  }
  p.end();
  return ok && c.ssid[0];
}

static bool nvsSaveNet(const NetworkConfig& c)
{
  Preferences p;
  if (!p.begin("netcfg", false)) return false;
  bool ok = true;
  ok &= p.putString("ssid", c.ssid) > 0;
  ok &= p.putString("pass", c.pass) > 0;
  ok &= p.putString("hostname", c.hostname) > 0;
  ok &= p.putString("mac", c.mac) > 0;
  p.end();
  return ok;
}

// ============================================================================
// SECTION 8 — BLE 配网（回调不阻塞，主循环处理）
// ============================================================================
enum ProvisionCode : uint8_t {
  PROV_OK = 0x00, PROV_ACCEPTED = 0x01,
  PROV_ERR_INVALID_JSON = 0x10, PROV_ERR_MISSING_SSID = 0x11,
  PROV_ERR_SSID_LEN = 0x12, PROV_ERR_PASS_LEN = 0x13,
  PROV_ERR_HOST_LEN = 0x14, PROV_ERR_MAC_FORMAT = 0x15,
  PROV_ERR_NVS_WRITE = 0x18,
  PROV_ERR_WIFI_TIMEOUT = 0x20, PROV_ERR_WIFI_AUTH = 0x21,
  PROV_ERR_WIFI_NO_AP = 0x22,
  PROV_ERR_BUSY = 0x30,
};

static void bleSend(ProvisionCode c, const char* msg = "")
{
  if (!g_bleTx) return;
  uint8_t b[128]; b[0] = (uint8_t)c;
  size_t n = strlen(msg); if (n > 127) n = 127;
  memcpy(b + 1, msg, n);
  g_bleTx->setValue(b, 1 + n);
  g_bleTx->notify();
}

static bool validMac(const char* s)
{
  if (strlen(s) != 17) return false;
  for (int i = 0; i < 17; i++) {
    if (i % 3 == 2) { if (s[i] != ':') return false; }
    else if (!isxdigit((unsigned char)s[i])) return false;
  }
  return true;
}

// 只在 loopTask 栈上执行（provisioningRun 轮询时调用）
static void handleBlePayload(const uint8_t* d, size_t n)
{
  if (g_bleBusy) { bleSend(PROV_ERR_BUSY); return; }
  g_bleBusy = true;

  StaticJsonDocument<512> doc;
  if (deserializeJson(doc, d, n)) { bleSend(PROV_ERR_INVALID_JSON); goto done; }
  if (!doc.containsKey("ssid"))    { bleSend(PROV_ERR_MISSING_SSID); goto done; }
  {
    const char* ssid = doc["ssid"] | "";
    const char* pass = doc["pass"] | "";
    const char* host = doc["hostname"] | "";
    const char* mac  = doc["mac"] | "";
    size_t sl = strlen(ssid), pl = strlen(pass), hl = strlen(host);
    if (sl == 0 || sl > 32)       { bleSend(PROV_ERR_SSID_LEN); goto done; }
    if (pl > 64)                  { bleSend(PROV_ERR_PASS_LEN); goto done; }
    if (hl > 31)                  { bleSend(PROV_ERR_HOST_LEN); goto done; }
    if (mac[0] && !validMac(mac)) { bleSend(PROV_ERR_MAC_FORMAT); goto done; }

    NetworkConfig c = {};
    strncpy(c.ssid, ssid, 32); strncpy(c.pass, pass, 64);
    strncpy(c.hostname, host, 31); strncpy(c.mac, mac, 17);
    if (!nvsSaveNet(c)) { bleSend(PROV_ERR_NVS_WRITE); goto done; }

    bleSend(PROV_ACCEPTED, "connecting...");
    WiFi.begin(c.ssid, c.pass);
    uint32_t t0 = millis();
    wl_status_t last = WL_IDLE_STATUS;
    while (millis() - t0 < 15000) {
      wl_status_t st = WiFi.status();
      if (st == WL_CONNECTED) {
        bleSend(PROV_OK, WiFi.localIP().toString().c_str());
        g_bleDone = true; break;
      }
      last = st; delay(200);
    }
    if (!g_bleDone) {
      if (last == WL_NO_SSID_AVAIL)       bleSend(PROV_ERR_WIFI_NO_AP);
      else if (last == WL_CONNECT_FAILED) bleSend(PROV_ERR_WIFI_AUTH);
      else                                bleSend(PROV_ERR_WIFI_TIMEOUT);
    }
  }
done:
  g_bleBusy = false;
}

class BleRxCb : public NimBLECharacteristicCallbacks {
  void onWrite(NimBLECharacteristic* c) override {
    if (g_blePending) return;
    std::string v = c->getValue();
    if (v.size() > sizeof(g_blePayload)) return;
    memcpy(g_blePayload, v.data(), v.size());
    g_bleLen = v.size();
    g_blePending = true;
  }
};

static void provisioningRun()
{
  uint64_t m = ESP.getEfuseMac();
  char adv[24]; snprintf(adv, sizeof(adv), "EchoGrid-%04X", (uint16_t)(m & 0xFFFF));

  NimBLEDevice::init(adv);
  NimBLEDevice::setMTU(185);
  NimBLEServer* srv = NimBLEDevice::createServer();
  NimBLEService* svc = srv->createService("6E400001-B5A3-F393-E0A9-E50E24DCCA9E");
  auto* rx = svc->createCharacteristic("6E400002-B5A3-F393-E0A9-E50E24DCCA9E",
                                       NIMBLE_PROPERTY::WRITE | NIMBLE_PROPERTY::WRITE_NR);
  rx->setCallbacks(new BleRxCb());
  g_bleTx = svc->createCharacteristic("6E400003-B5A3-F393-E0A9-E50E24DCCA9E",
                                       NIMBLE_PROPERTY::NOTIFY);
  svc->start();

  auto* a = NimBLEDevice::getAdvertising();
  a->addServiceUUID("6E400001-B5A3-F393-E0A9-E50E24DCCA9E");
  a->setName(adv);
  a->start();
  Serial.printf("[Prov] adv as %s\n", adv);

  uint32_t t0 = millis();
  while (!g_bleDone && millis() - t0 < 300000) {
    if (g_blePending) {
      g_blePending = false;
      handleBlePayload((const uint8_t*)g_blePayload, g_bleLen);
    }
    delay(50);
  }

  a->stop();
  NimBLEDevice::deinit(true);
  if (g_bleDone) { delay(3000); ESP.restart(); }
}

// ============================================================================
// SECTION 9 — OLED
// ============================================================================
static U8G2_SSD1306_128X64_NONAME_F_HW_I2C g_oled(
  U8G2_R0, U8X8_PIN_NONE, I2C_SCL_PIN, I2C_SDA_PIN);

static void oledStatus(const char* l1, const char* l2)
{
  g_oled.clearBuffer();
  g_oled.setFont(u8g2_font_6x10_tf);
  g_oled.drawStr(0, 20, l1);
  g_oled.drawStr(0, 40, l2);
  g_oled.sendBuffer();
}

static void oledTask(void*)
{
  char b[24];
  for (;;) {
    bool online = (WiFi.status() == WL_CONNECTED);
    bool lv     = leqValid;
    float ll    = lastLeq;
    float lp    = lastLp;
    int   cc    = 0;
    if (xSemaphoreTake(cacheMutex, pdMS_TO_TICKS(10)) == pdTRUE) {
      cc = cacheCnt;
      xSemaphoreGive(cacheMutex);
    }

    if (xSemaphoreTake(g_i2cMutex, pdMS_TO_TICKS(100)) == pdTRUE) {
      g_oled.clearBuffer();
      g_oled.setFont(u8g2_font_6x10_tf);
      g_oled.drawStr(0, 10, online ? "WiFi: OK" : "WiFi: OFF");

      if (lv) { snprintf(b, sizeof(b), "Leq: %.1f dBA", ll); g_oled.drawStr(0, 26, b); }
      else    g_oled.drawStr(0, 26, "Leq: --");

      snprintf(b, sizeof(b), "Lp:  %.1f dB", lp);
      g_oled.drawStr(0, 42, b);

      snprintf(b, sizeof(b), "Cache: %d", cc);
      g_oled.drawStr(0, 58, b);
      g_oled.sendBuffer();
      xSemaphoreGive(g_i2cMutex);
    }
    vTaskDelay(pdMS_TO_TICKS(2000));
  }
}

// ============================================================================
// SECTION 10 — AHT20
// ============================================================================
static void aht20Task(void*)
{
  bool ok = false;
  if (xSemaphoreTake(g_i2cMutex, portMAX_DELAY) == pdTRUE) {
    ok = s_aht.begin();
    xSemaphoreGive(g_i2cMutex);
  }
  if (!ok) {
    Serial.println("[AHT20] not found");
    g_ahtOk = false;
    vTaskDelete(nullptr); return;
  }
  g_ahtOk = true;

  for (;;) {
    sensors_event_t h, t;
    bool got = false;
    if (xSemaphoreTake(g_i2cMutex, pdMS_TO_TICKS(200)) == pdTRUE) {
      got = s_aht.getEvent(&h, &t);
      xSemaphoreGive(g_i2cMutex);
    }
    if (got && isfinite(t.temperature) && isfinite(h.relative_humidity)) {
      g_tempC = t.temperature;
      g_humRH = h.relative_humidity;
    }
    vTaskDelay(pdMS_TO_TICKS(30000));
  }
}

// ============================================================================
// SECTION 11 — 功放 + TTS
// ============================================================================
static void ampInit()
{
  i2s_config_t cfg = {
    .mode = (i2s_mode_t)(I2S_MODE_MASTER | I2S_MODE_TX),
    .sample_rate = AMP_SAMPLE_RATE,
    .bits_per_sample = I2S_BITS_PER_SAMPLE_16BIT,
    .channel_format = I2S_CHANNEL_FMT_ONLY_LEFT,
    .communication_format = I2S_COMM_FORMAT_STAND_I2S,
    .intr_alloc_flags = ESP_INTR_FLAG_LEVEL1,
    .dma_buf_count = 4, .dma_buf_len = 512,
    .use_apll = false, .tx_desc_auto_clear = true, .fixed_mclk = 0
  };
  esp_err_t r = i2s_driver_install(AMP_I2S_PORT, &cfg, 0, NULL);
  if (r != ESP_OK) {
    Serial.printf("[AMP] install fail: %s\n", esp_err_to_name(r));
    return;
  }
  i2s_pin_config_t p = {
    .mck_io_num = I2S_PIN_NO_CHANGE,
    .bck_io_num = AMP_BCLK_PIN,
    .ws_io_num  = AMP_LRC_PIN,
    .data_out_num = AMP_DIN_PIN,
    .data_in_num  = I2S_PIN_NO_CHANGE
  };
  r = i2s_set_pin(AMP_I2S_PORT, &p);
  if (r != ESP_OK) Serial.printf("[AMP] pin fail: %s\n", esp_err_to_name(r));
}

static void playTts(const char* text)
{
  if (WiFi.status() != WL_CONNECTED) return;   // 断网时不入队，避免恢复后补播旧报警
  if (!g_ttsQueue) return;
  TtsJob j = {};
  strncpy(j.text, text, sizeof(j.text) - 1);
  xQueueSend(g_ttsQueue, &j, 0);
}

static void playTtsBlocking(const char* text)
{
  if (WiFi.status() != WL_CONNECTED) return;

  WiFiClientSecure secure;
  secure.setCACert(ROOT_CA_PEM);

  HTTPClient http;
  http.setTimeout(5000);
  String url = String(API_BASE) + "/api/tts";
  if (!http.begin(secure, url)) { Serial.println("[TTS] begin fail"); return; }
  http.addHeader("Content-Type", "application/json");
  if (strlen(INGEST_TOKEN) > 0)
    http.addHeader("Authorization", String("Bearer ") + INGEST_TOKEN);

  StaticJsonDocument<256> doc;
  doc["input"]      = text;
  doc["codec"]      = "pcm";
  doc["sampleRate"] = AMP_SAMPLE_RATE;
  String body; serializeJson(doc, body);

  int code = http.POST(body);
  if (code != 200) {
    Serial.printf("[TTS] HTTP %d\n", code);
    http.end(); return;
  }

  int sr = http.header("X-Audio-Sample-Rate").toInt();
  if (sr > 0 && sr != AMP_SAMPLE_RATE)
    Serial.printf("[TTS] WARN sr=%d != %d (pitch shifted)\n", sr, AMP_SAMPLE_RATE);

  WiFiClient* s = http.getStreamPtr();
  uint8_t buf[1024]; int len;
  while ((len = s->readBytes(buf, sizeof(buf))) > 0) {
    size_t wr;
    i2s_write(AMP_I2S_PORT, buf, len, &wr, portMAX_DELAY);
  }
  i2s_zero_dma_buffer(AMP_I2S_PORT);
  http.end();
}

static void audioTask(void*)
{
  TtsJob j;
  for (;;) {
    if (xQueueReceive(g_ttsQueue, &j, portMAX_DELAY) == pdTRUE)
      playTtsBlocking(j.text);
  }
}

// ============================================================================
// SECTION 12 — HTTP 上传
// ============================================================================
enum UploadStatus { UPLOAD_OK, UPLOAD_RETRY, UPLOAD_DROP };

static UploadStatus checkHttpStatus(int code, const char* tag)
{
  if (code >= 200 && code < 300) return UPLOAD_OK;
  if (code >= 400 && code < 500 && code != 408 && code != 429) {
    Serial.printf("[HTTP] %s DROP code=%d\n", tag, code);
    return UPLOAD_DROP;
  }
  Serial.printf("[HTTP] %s RETRY code=%d\n", tag, code);
  return UPLOAD_RETRY;
}

static void tlsEnsureCa()
{
  if (g_tlsCaInjected) return;
  g_tlsClient.setCACert(ROOT_CA_PEM);
  g_tlsCaInjected = true;
}

static void fillReadingJson(JsonObject o, const ReadingItem& it)
{
  o["point_id"]    = it.point_id;
  o["location"]    = it.location;
  o["measured_at"] = it.time_iso;
  o["db"]          = it.db;
  o["period"]      = it.period;

  if (g_ahtOk) {
    float tc = g_tempC;
    float rh = g_humRH;
    if (isfinite(tc)) o["temperature"] = tc;
    if (isfinite(rh)) o["humidity"]    = rh;
  }
#if ENABLE_DEVICE_SEQ
  o["seq"] = it.seq;
#endif
}

static void addAuth(HTTPClient& http)
{
  if (strlen(INGEST_TOKEN) > 0)
    http.addHeader("Authorization", String("Bearer ") + INGEST_TOKEN);
}

// 单条上传 — 参数按值传入（需要补齐 time_iso）
static UploadStatus uploadSingleReading(ReadingItem item)
{
  if (WiFi.status() != WL_CONNECTED) return UPLOAD_RETRY;
  if (!backfillTime(item)) return UPLOAD_RETRY;   // NTP 未就绪，进缓存等

  tlsEnsureCa();
  HTTPClient http;
  http.setTimeout(10000);
  http.setReuse(false);
  String url = String(API_BASE) + "/api/readings";
  if (!http.begin(g_tlsClient, url)) { Serial.println("[HTTP] single begin fail"); return UPLOAD_RETRY; }
  http.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);
  http.addHeader("Content-Type", "application/json");
  addAuth(http);

  StaticJsonDocument<640> doc;
  fillReadingJson(doc.to<JsonObject>(), item);
  if (doc.overflowed()) {
    Serial.printf("[JSON] single overflow usage=%u\n", (unsigned)doc.memoryUsage());
    http.end(); return UPLOAD_DROP;
  }
  String payload; payload.reserve(320);
  serializeJson(doc, payload);
  int code = http.POST(payload);
  http.end();
  return checkHttpStatus(code, "single");
}

// ?? 架构约束：批量接口必须 ATOMIC（全成或全败），否则 flushCache 按 seq 弹出会丢数据
static UploadStatus batchUploadReadings(ReadingItem arr[], int num)
{
  if (WiFi.status() != WL_CONNECTED || num <= 0) return UPLOAD_RETRY;

  tlsEnsureCa();
  HTTPClient http;
  http.setTimeout(15000);
  http.setReuse(false);
  String url = String(API_BASE) + "/api/readings/batch";
  if (!http.begin(g_tlsClient, url)) { Serial.println("[HTTP] batch begin fail"); return UPLOAD_RETRY; }
  http.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);
  http.addHeader("Content-Type", "application/json");
  addAuth(http);

  static StaticJsonDocument<16384> doc;   // 落 BSS，不占堆
  doc.clear();
  JsonArray arrJson = doc["readings"].to<JsonArray>();
  for (int i = 0; i < num; i++) {
    if (arr[i].time_iso[0] == '\0') continue;
    fillReadingJson(arrJson.add<JsonObject>(), arr[i]);
  }
  if (arrJson.size() == 0) {
    Serial.println("[Batch] WARN all filtered");
    http.end(); return UPLOAD_DROP;
  }
  if (doc.overflowed()) {
    Serial.printf("[JSON] batch overflow usage=%u\n", (unsigned)doc.memoryUsage());
    http.end(); return UPLOAD_RETRY;
  }
  String payload; payload.reserve(8192);
  serializeJson(doc, payload);
  int code = http.POST(payload);
  http.end();
  return checkHttpStatus(code, "batch");
}

// ============================================================================
// SECTION 13 — 环形缓存
// ============================================================================
static void pushCache(const ReadingItem& item)
{
  // 只有既无 time_iso 又无 uptime_ms 的才拒绝
  if (item.time_iso[0] == '\0' && item.uptime_ms == 0) {
    Serial.println("[Cache] skip empty item"); return;
  }
  if (xSemaphoreTake(cacheMutex, pdMS_TO_TICKS(100)) != pdTRUE) return;
  int idx = (cacheHead + cacheCnt) % MAX_CACHE_NUM;
  if (cacheCnt >= MAX_CACHE_NUM) {
    cacheHead = (cacheHead + 1) % MAX_CACHE_NUM;
    Serial.println("[Cache] full, overwrite oldest");
  } else cacheCnt++;
  cacheBuf[idx] = item;
  xSemaphoreGive(cacheMutex);
}

static bool flushCache()
{
  int n = 0, headSnap = 0;
  if (xSemaphoreTake(cacheMutex, pdMS_TO_TICKS(100)) != pdTRUE) return false;
  n = cacheCnt; headSnap = cacheHead;
  for (int i = 0; i < n; i++)
    uploadBatchBuf[i] = cacheBuf[(headSnap + i) % MAX_CACHE_NUM];
  xSemaphoreGive(cacheMutex);

  if (n <= 0) return true;

  // 补齐离线期间的时间戳；失败则保留缓存等 NTP
  bool allBackfilled = true;
  for (int i = 0; i < n; i++) {
    if (!backfillTime(uploadBatchBuf[i])) { allBackfilled = false; break; }
  }
  if (!allBackfilled) {
    Serial.println("[Cache] hold, NTP not ready for backfill");
    return false;
  }

  UploadStatus st = batchUploadReadings(uploadBatchBuf, n);
  if (st == UPLOAD_OK || st == UPLOAD_DROP) {
    uint32_t mx = g_maxUploadSeq;
    for (int i = 0; i < n; i++) if (seqNewer(uploadBatchBuf[i].seq, mx)) mx = uploadBatchBuf[i].seq;
    if (seqNewer(mx, g_maxUploadSeq)) g_maxUploadSeq = mx;

    if (xSemaphoreTake(cacheMutex, pdMS_TO_TICKS(100)) == pdTRUE) {
      int popped = 0;
      // RFC1982 回绕安全比较
      while (cacheCnt > 0 && !seqNewer(cacheBuf[cacheHead].seq, g_maxUploadSeq)) {
        cacheHead = (cacheHead + 1) % MAX_CACHE_NUM;
        cacheCnt--; popped++;
      }
      xSemaphoreGive(cacheMutex);
      Serial.printf("[Cache] %s popped=%d remain=%d\n",
                    st == UPLOAD_DROP ? "dropped" : "flushed", popped, cacheCnt);
    }
    return true;
  }
  Serial.println("[Cache] flush fail, keep");
  return false;
}

// ============================================================================
// SECTION 14 — 上报任务
// ============================================================================
static void uploadTask(void*)
{
  ReadingItem item;
  uint32_t failStreak = 0, backoffMs = 0, lastFlushMs = 0;
  const uint32_t MIN_BACKOFF = 1500;

  for (;;) {
    BaseType_t got = xQueueReceive(uploadQueue, &item, pdMS_TO_TICKS(500));
    bool attempted = false, success = false;

    if (got == pdTRUE) {
      attempted = true;
      UploadStatus ss = uploadSingleReading(item);   // 传值
      if (ss == UPLOAD_OK)         success = true;
      else if (ss == UPLOAD_RETRY) pushCache(item);  // 注意用原始 item（time_iso 可能仍为空，靠 uptime 补）
      else                         Serial.println("[Queue] drop toxic");
    }

    uint32_t now = millis();
    if (now - lastFlushMs >= backoffMs) {
      lastFlushMs = now; attempted = true;
      if (flushCache()) success = true;
    }

    if (success) { failStreak = 0; backoffMs = 0; }
    else if (attempted) {
      failStreak++;
      uint32_t s = failStreak > 4 ? 4 : failStreak;
      backoffMs = 5000u * (1u << (s - 1));
      if (backoffMs < MIN_BACKOFF) backoffMs = MIN_BACKOFF;
      if (backoffMs > 60000u)      backoffMs = 60000u;
      Serial.printf("[Backoff] fail=%lu next=%lums\n",
                    (unsigned long)failStreak, (unsigned long)backoffMs);
    }
    taskYIELD();
  }
}

// ============================================================================
// SECTION 15 — Web
// ============================================================================
static void handleApiData()
{
  StaticJsonDocument<512> doc;
  doc["point_id"] = POINT_ID;
  doc["location"] = LOCATION;
  String t = getISO8601Time();
  if (t.length()) doc["measured_at"] = t;   // 与上传字段统一
  doc["leqValid"] = leqValid;
  if (leqValid) doc["db"] = lastLeq;
  if (lastLp > -119.0f) doc["lp"] = lastLp;
  if (g_ahtOk) {
    float tc = g_tempC, rh = g_humRH;
    if (isfinite(tc)) doc["temperature"] = tc;
    if (isfinite(rh)) doc["humidity"]    = rh;
  }
  if (doc.overflowed()) {
    server.send(500, "application/json", "{\"err\":\"json_overflow\"}");
    return;
  }
  String payload;
  serializeJson(doc, payload);
  server.send(200, "application/json", payload);
}

static void handleApiStatus()
{
  StaticJsonDocument<512> doc;
  doc["uptime_s"]  = millis() / 1000;
  doc["wifi_st"]   = (int)WiFi.status();
  doc["rssi"]      = WiFi.RSSI();
  doc["heap"]      = (uint32_t)ESP.getFreeHeap();
  doc["queue_len"] = (uint32_t)uxQueueMessagesWaiting(uploadQueue);
  doc["seq"]       = g_seq;
  doc["leq_valid"] = leqValid;
  doc["last_lp"]   = lastLp;
  if (xSemaphoreTake(cacheMutex, pdMS_TO_TICKS(50)) == pdTRUE) {
    doc["cache_cnt"] = cacheCnt;
    xSemaphoreGive(cacheMutex);
  }
  String payload; serializeJson(doc, payload);
  server.send(200, "application/json", payload);
}

static void handleRoot()
{
  server.send(200, "text/plain; charset=utf-8",
              "EchoGrid Node\n/api/data  噪声\n/api/status 状态\n");
}

// ============================================================================
// SECTION 16 — setup / loop
// ============================================================================
static bool tryConnectWifi(const NetworkConfig& c, uint32_t timeoutMs)
{
  WiFi.mode(WIFI_STA);
  if (c.hostname[0]) WiFi.setHostname(c.hostname);
  WiFi.setSleep(false);
  WiFi.begin(c.ssid, c.pass);
  uint32_t t0 = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - t0 < timeoutMs) delay(200);
  return WiFi.status() == WL_CONNECTED;
}

void setup()
{
  Serial.begin(115200);
  delay(300);
  Serial.flush();

  // I2C + 互斥量最先（OLED 和 AHT20 都要用）
  Wire.begin(I2C_SDA_PIN, I2C_SCL_PIN);
  g_i2cMutex = xSemaphoreCreateMutex();
  if (!g_i2cMutex) { Serial.println("[FATAL] i2c mutex"); while (1) delay(1000); }

  g_oled.begin();
  g_oled.setFont(u8g2_font_6x10_tf);
  oledStatus("Booting...", "");

  // 网络配置
  NetworkConfig cfg;
  bool ok = nvsLoadNet(cfg) && tryConnectWifi(cfg, 30000);
  if (!ok) {
    oledStatus("Config Mode", "BLE: EchoGrid-*");
    provisioningRun();                    // 成功会 ESP.restart()
    nvsLoadNet(cfg);
  }

  bool online = (WiFi.status() == WL_CONNECTED);
  oledStatus(online ? "WiFi OK" : "OFFLINE",
             online ? WiFi.localIP().toString().c_str() : "No network");
  if (online) configTime(TZ_OFFSET_SEC, 0, "ntp.aliyun.com", "ntp1.aliyun.com");

  designAWeighting((float)MIC_SAMPLE_RATE);

  // 队列 / 互斥量
  uploadQueue  = xQueueCreate(QUEUE_DEPTH, sizeof(ReadingItem));
  cacheMutex   = xSemaphoreCreateMutex();
  g_ttsQueue   = xQueueCreate(4, sizeof(TtsJob));
  if (!uploadQueue || !cacheMutex || !g_ttsQueue) {
    Serial.println("[FATAL] queue/mutex");
    while (1) { delay(1000); Serial.print("."); }
  }

  // I2S 麦克风（失败即停机）
  esp_err_t r = i2s_driver_install(MIC_I2S_PORT, &MIC_CFG, 0, NULL);
  if (r != ESP_OK) { Serial.printf("[FATAL] mic %s\n", esp_err_to_name(r)); while (1) delay(1000); }
  r = i2s_set_pin(MIC_I2S_PORT, &MIC_PIN);
  if (r != ESP_OK) { Serial.printf("[FATAL] mic pin %s\n", esp_err_to_name(r)); while (1) delay(1000); }
  i2s_zero_dma_buffer(MIC_I2S_PORT);

  ampInit();   // 失败可降级，不阻塞主流程

  // 预热：丢前 3 帧，等 INMP441 上电稳定
  {
    static int32_t tmp[256];
    for (int k = 0; k < 3; k++) {
      uint32_t br;
      i2s_read(MIC_I2S_PORT, tmp, sizeof(tmp), &br, pdMS_TO_TICKS(200));
    }
  }
  // probe 验证对齐
  {
    static int32_t probe[256];
    uint32_t br = 0;
    if (i2s_read(MIC_I2S_PORT, probe, sizeof(probe), &br, pdMS_TO_TICKS(200)) == ESP_OK && br >= 4) {
      int32_t mn = INT32_MAX, mx = INT32_MIN;
      int cnt = br / 4;
      for (int i = 0; i < cnt; i++) { if (probe[i] < mn) mn = probe[i]; if (probe[i] > mx) mx = probe[i]; }
      Serial.printf("[I2S] probe min=%ld max=%ld n=%d (对齐正常 max 应 >1e7)\n", (long)mn, (long)mx, cnt);
    } else {
      Serial.println("[I2S] probe failed");
    }
  }

  // 任务（优先级从高到低）
  if (xTaskCreate(uploadTask, "upload", UPLOAD_TASK_STACK, NULL, 2, NULL) != pdPASS) {
    Serial.println("[FATAL] uploadTask"); while (1) delay(1000);
  }
  xTaskCreate(audioTask, "audio", 8192, NULL, 3, NULL);   // TLS，栈 8K，优先级高于 upload
  xTaskCreate(aht20Task, "aht20", 4096, NULL, 0, NULL);
  xTaskCreate(oledTask,  "oled",  4096, NULL, 0, NULL);

  server.on("/api/data",   handleApiData);
  server.on("/api/status", handleApiStatus);
  server.on("/",           handleRoot);
  server.begin();
  Serial.println("[Web] started");
}

void loop()
{
  server.handleClient();
  updateLeq();
  wifiServiceTick();

  if (leqDirty && millis() - lastUploadTick > UPLOAD_INTERVAL) {
    lastUploadTick = millis();
    ReadingItem it;
    copyToBuf(it.point_id, sizeof(it.point_id), String(POINT_ID));
    copyToBuf(it.location, sizeof(it.location), String(LOCATION));
    String t = getISO8601Time();
    if (t.length() > 0) copyToBuf(it.time_iso, sizeof(it.time_iso), t);
    else                it.time_iso[0] = '\0';
    it.uptime_ms = millis();              // 总是记录，供离线补时间
    it.period[0] = '\0';
    it.db        = lastLeq;
    it.seq       = ++g_seq;

    if (xQueueSend(uploadQueue, &it, 0) != pdTRUE) {
      Serial.println("[Queue] full, push cache");
      pushCache(it);
    }
    leqDirty = false;
  }
}
