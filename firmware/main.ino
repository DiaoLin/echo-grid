#include <WiFi.h>
#include <WebServer.h>
#include <driver/i2s.h>
#include <math.h>
#include <HTTPClient.h>
#include <ArduinoJson.h>
#include <time.h>
#include <esp_err.h>
#include <esp_system.h>
#include <WiFiClientSecure.h>
#include <Preferences.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <freertos/queue.h>
#include <freertos/semphr.h>
// ===================== 配置区 ===============================
const char* WIFI_SSID     = "你的WiFi名称";
const char* WIFI_PASS     = "你的WiFi密码";
const char* API_BASE      = "https://echogrid.cc.cd";     // P2: const char*
const char* WIFI_HOSTNAME = "echogrid-P01";               // P2: 路由器可识别
const char* POINT_ID = "P01";
const char* LOCATION = "教学楼A走廊";
const int   SAMPLE_RATE   = 32000;
const int   FRAME_SAMPLES = 512;
const float LEQ_DURATION = 5.0f;
// 标定说明（勿随意改）：
//   满幅 (rms=1.0) 对应 CALIB_OFFSET dB SPL（相对 20uPa），
//   且是在 1kHz 处标定。A 计权滤波在 1kHz 归一化为 0dB，
//   因此 1kHz 处 CALIB_OFFSET 仍然有效，其它频率由 A 计权曲线修正。
const float CALIB_OFFSET = 120.0f;
// 麦克风数据对齐：INMP441/ICS-43434 是 24bit 左对齐于 32bit 帧
#define MIC_24BIT_LEFT  1
// 计权开关：1 = A 计权(IEC 61672)，0 = Z 计权(线性)
// 环境噪声合规监测(GB 3096/HJ 640)必须为 1
#define ENABLE_A_WEIGHTING 1
const int SCK_PIN = 26;
const int WS_PIN  = 25;
const int SD_PIN  = 22;
const i2s_port_t I2S_PORT = I2S_NUM_0;
const uint32_t WIFI_CONN_TIMEOUT       = 10000;
const uint32_t WIFI_RECONNECT_INTERVAL = 5000;
const uint32_t UPLOAD_INTERVAL         = 5000;
const int  MAX_CACHE_NUM               = 50;
const int  QUEUE_DEPTH                 = 8;
const int  UPLOAD_TASK_STACK           = 16384;   // TLS + JSON 需要
// 时区双写宏：configTime 与 strftime 必须同步修改
#define TZ_OFFSET_SEC  (8 * 3600)
#define TZ_SUFFIX      "+08:00"
// =============================================================
// ===================== 证书 =====================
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
// =============================================================
// ===================== A 计权（IEC 61672）=====================
struct Biquad {
  float b0, b1, b2, a1, a2;
  float z1, z2;
  void reset() { z1 = z2 = 0.0f; }
  inline float process(float x) {
    float y = b0 * x + z1;
    z1 = b1 * x - a1 * y + z2;
    z2 = b2 * x - a2 * y;
    return y;
  }
};
#if ENABLE_A_WEIGHTING
static Biquad g_aWeight[3];
#endif
// 用双线性变换设计 A 计权，并用 1kHz 归一化到 0dB
static void designAWeighting(float fs)
{
#if ENABLE_A_WEIGHTING
  const float f1 = 20.598997f, f2 = 107.65265f, f3 = 737.86223f, f4 = 12194.217f;
  const float K  = 2.0f * fs;
  const float PI2 = 2.0f * (float)M_PI;
  float w1 = PI2 * f1, w2 = PI2 * f2, w3 = PI2 * f3, w4 = PI2 * f4;
  float zp1 = (K - w1) / (K + w1);
  float zp2 = (K - w2) / (K + w2);
  float zp3 = (K - w3) / (K + w3);
  float zp4 = (K - w4) / (K + w4);
  // Stage 1: 双零点 z=1，双极点 zp4
  g_aWeight[0].b0 = 1.0f; g_aWeight[0].b1 = -2.0f; g_aWeight[0].b2 = 1.0f;
  g_aWeight[0].a1 = -2.0f * zp4;
  g_aWeight[0].a2 = zp4 * zp4;
  // Stage 2: 双极点 zp1
  g_aWeight[1].b0 = 1.0f; g_aWeight[1].b1 = 0.0f; g_aWeight[1].b2 = 0.0f;
  g_aWeight[1].a1 = -2.0f * zp1;
  g_aWeight[1].a2 = zp1 * zp1;
  // Stage 3: 单极点 zp2, zp3
  g_aWeight[2].b0 = 1.0f; g_aWeight[2].b1 = 0.0f; g_aWeight[2].b2 = 0.0f;
  g_aWeight[2].a1 = -(zp2 + zp3);
  g_aWeight[2].a2 =  zp2 * zp3;
  // 1kHz 处响应归一化到 1.0
  float w  = PI2 * 1000.0f / fs;
  float cw = cosf(w), sw = sinf(w), c2 = cosf(2*w), s2 = sinf(2*w);
  float gain = 1.0f;
  for (int s = 0; s < 3; s++) {
    float nr = g_aWeight[s].b0 + g_aWeight[s].b1*cw + g_aWeight[s].b2*c2;
    float ni = -(g_aWeight[s].b1*sw + g_aWeight[s].b2*s2);
    float dr = 1.0f + g_aWeight[s].a1*cw + g_aWeight[s].a2*c2;
    float di = -(g_aWeight[s].a1*sw + g_aWeight[s].a2*s2);
    float nm = sqrtf(nr*nr + ni*ni);
    float dm = sqrtf(dr*dr + di*di);
    if (dm > 1e-12f) gain *= nm / dm;
  }
  if (gain < 1e-12f) gain = 1e-12f;
  float norm = 1.0f / gain;
  g_aWeight[0].b0 *= norm; g_aWeight[0].b1 *= norm; g_aWeight[0].b2 *= norm;
  for (int s = 0; s < 3; s++) g_aWeight[s].reset();
  Serial.printf("[A-weight] designed for fs=%d, norm=%.4f\n", (int)fs, norm);
#endif
}
// ===================== 全局状态 =============================
WebServer server(80);
float energySum = 0.0f;
float sumT      = 0.0f;
float lastLeq   = 0.0f;
float lastLp    = -120.0f;    // P2: 无效值语义，前端可据此判断
bool  leqValid  = false;
bool  leqDirty  = false;
struct ReadingItem {
  char     point_id[16];
  char     location[64];
  char     time_iso[40];
  float    db;
  char     period[16];
  uint32_t seq;
};
QueueHandle_t     uploadQueue = NULL;
SemaphoreHandle_t cacheMutex  = NULL;
ReadingItem cacheBuf[MAX_CACHE_NUM];
int  cacheHead = 0;
int  cacheCnt  = 0;
uint32_t g_maxUploadSeq = 0;     // 已成功批量上传的最大 seq
ReadingItem uploadBatchBuf[MAX_CACHE_NUM];
uint32_t lastUploadTick = 0;
static bool ntpLogPrinted = false;
// TLS client：仅 uploadTask 使用，setReuse(false) 保证每次重建连接
static WiFiClientSecure g_tlsClient;
static bool g_tlsCaInjected = false;
// NVS / 设备标识
Preferences g_prefs;
static uint32_t g_seq = 0;
static char g_deviceId[24] = {0};
// ===================== 工具 =================================
static void copyToBuf(char* dst, size_t dstSize, const String& s)
{
  if (dstSize == 0) return;
  size_t n = s.length();
  if (n >= dstSize) {
    Serial.printf("[Buf] truncate %u -> %u\n", (unsigned)n, (unsigned)(dstSize - 1));
    n = dstSize - 1;
  }
  memcpy(dst, s.c_str(), n);
  dst[n] = '\0';
}
static String getISO8601Time()
{
  static time_t lastSec = 0;
  time_t now = time(nullptr);

  // NTP 回跳保护：容忍 2s，超过则视为跳变丢弃本帧
  if (lastSec != 0 && now + 2 < lastSec) {
    Serial.printf("[NTP] back-jump %ld -> %ld, drop\n", (long)lastSec, (long)now);
    return "";
  }
  if (now > lastSec) lastSec = now;

  struct tm timeinfo;
  localtime_r(&now, &timeinfo);
  if (timeinfo.tm_year < (2020 - 1900)) {
    if (!ntpLogPrinted) { Serial.println("[NTP] not ready"); ntpLogPrinted = true; }
    return "";
  }
  ntpLogPrinted = false;

  char buf[32];
  strftime(buf, sizeof(buf), "%Y-%m-%dT%H:%M:%S" TZ_SUFFIX, &timeinfo);
  return String(buf);
}
// seq 推进（每 32 次落盘一次 NVS，减少 flash 磨损）
static uint32_t nextSeq()
{
  g_seq++;
  if ((g_seq & 0x1F) == 0) g_prefs.putUInt("seq", g_seq);
  return g_seq;
}
static void wifiServiceTick()
{
  static uint32_t reconnectTimer = 0;
  wl_status_t st = WiFi.status();
  if (st == WL_CONNECTED) return;
  // 只对终态触发重连；中间态(WL_IDLE/WL_SCAN_COMPLETED/WL_CONNECTING)跳过
  if (!(st == WL_DISCONNECTED || st == WL_CONNECT_FAILED ||
        st == WL_NO_SSID_AVAIL || st == WL_CONNECTION_LOST)) return;
  if (millis() - reconnectTimer > WIFI_RECONNECT_INTERVAL) {
    reconnectTimer = millis();
    Serial.printf("[WiFi] reconnect (st=%d)\n", st);
    WiFi.disconnect();
    WiFi.begin(WIFI_SSID, WIFI_PASS);
  }
}
// ===================== HTTP =================================
enum UploadStatus { UPLOAD_OK, UPLOAD_RETRY, UPLOAD_DROP };
static UploadStatus checkHttpStatus(int code, const char* tag)
{
  if (code >= 200 && code < 300) return UPLOAD_OK;
  if (code >= 400 && code < 500 && code != 408 && code != 429) {
    Serial.printf("[HTTP] %s DROP, code=%d\n", tag, code);
    return UPLOAD_DROP;
  }
  Serial.printf("[HTTP] %s RETRY, code=%d\n", tag, code);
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
  o["device_id"] = g_deviceId;
  o["point_id"]  = it.point_id;
  o["location"]  = it.location;
  o["time"]      = it.time_iso;
  o["db"]        = it.db;
  o["seq"]       = it.seq;
  if (it.period[0] != '\0') o["period"] = it.period;
}
static UploadStatus uploadSingleReading(const ReadingItem& item)
{
  if (WiFi.status() != WL_CONNECTED) return UPLOAD_RETRY;
  if (item.time_iso[0] == '\0') return UPLOAD_DROP;
  tlsEnsureCa();
  HTTPClient http;
  http.setTimeout(10000);                    // P1: TLS 握手留足时间
  http.setReuse(false);                      // 每次新建连接，避免坏 socket 残留
  String url = String(API_BASE) + "/api/readings";
  if (!http.begin(g_tlsClient, url)) {
    Serial.println("[HTTP] single begin fail");
    return UPLOAD_RETRY;
  }
  http.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);
  http.addHeader("Content-Type", "application/json");
  StaticJsonDocument<640> doc;               // P1: 留余量
  fillReadingJson(doc.as<JsonObject>(), item);
  if (doc.overflowed()) {
    Serial.printf("[JSON] single overflow usage=%u\n", (unsigned)doc.memoryUsage());
    http.end();
    return UPLOAD_DROP;
  }
  String payload;
  payload.reserve(320);                      // P2
  serializeJson(doc, payload);
  int code = http.POST(payload);
  http.end();
  return checkHttpStatus(code, "single");
}

// 架构约束：
//   本函数依赖 /api/readings/batch 接口保证 ATOMIC 提交：
//   要么全部条目落库成功，要么全部失败。
//   若后端改为"部分成功"语义，flushCache 基于 seq 的弹出逻辑会丢数据。
//   修改后端接口行为前，必须同步修改 flushCache 逻辑。
static UploadStatus batchUploadReadings(ReadingItem arr[], int num)
{
  if (WiFi.status() != WL_CONNECTED || num <= 0) return UPLOAD_RETRY;

  tlsEnsureCa();
  HTTPClient http;
  http.setTimeout(15000);
  http.setReuse(false);
  String url = String(API_BASE) + "/api/readings/batch";

  if (!http.begin(g_tlsClient, url)) {
    Serial.println("[HTTP] batch begin fail");
    return UPLOAD_RETRY;
  }
  http.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);
  http.addHeader("Content-Type", "application/json");

  static DynamicJsonDocument doc(24576);
  doc.clear();
  JsonArray arrJson = doc["readings"].to<JsonArray>();

  for (int i = 0; i < num; i++) {
    if (arr[i].time_iso[0] == '\0') continue;
    fillReadingJson(arrJson.add<JsonObject>(), arr[i]);
  }

  if (arrJson.size() == 0) {
    // 防御性：pushCache 已拦截空时间，走到这里说明上游有 bug
    Serial.println("[Batch] WARN: all entries invalid — investigate upstream");
    http.end();
    return UPLOAD_DROP;
  }
  if (doc.overflowed()) {
    Serial.printf("[JSON] batch overflow usage=%u — abort to avoid truncation\n",
                  (unsigned)doc.memoryUsage());
    http.end();
    return UPLOAD_RETRY;  // 不丢数据，下次重试
  }

  String payload;
  payload.reserve(8192);                     // P2
  serializeJson(doc, payload);
  int code = http.POST(payload);
  http.end();

  return checkHttpStatus(code, "batch");
}

// ===================== 环形缓存 =============================
static void pushCache(const ReadingItem& item)
{
  if (item.time_iso[0] == '\0') { Serial.println("[Cache] skip empty time"); return; }
  if (xSemaphoreTake(cacheMutex, pdMS_TO_TICKS(100)) != pdTRUE) return;

  int idx = (cacheHead + cacheCnt) % MAX_CACHE_NUM;
  if (cacheCnt >= MAX_CACHE_NUM) {
    cacheHead = (cacheHead + 1) % MAX_CACHE_NUM;
    Serial.println("[Cache] full, overwrite oldest");
  } else {
    cacheCnt++;
  }
  cacheBuf[idx] = item;
  xSemaphoreGive(cacheMutex);
}

static bool flushCache()
{
  int n = 0, headSnapshot = 0;
  if (xSemaphoreTake(cacheMutex, pdMS_TO_TICKS(100)) != pdTRUE) return false;
  n = cacheCnt;
  headSnapshot = cacheHead;
  for (int i = 0; i < n; i++)
    uploadBatchBuf[i] = cacheBuf[(headSnapshot + i) % MAX_CACHE_NUM];
  xSemaphoreGive(cacheMutex);

  if (n <= 0) return true;

  UploadStatus st = batchUploadReadings(uploadBatchBuf, n);

  if (st == UPLOAD_OK || st == UPLOAD_DROP) {
    // 推进 maxSeq 到本批最大值
    uint32_t maxSeq = g_maxUploadSeq;
    for (int i = 0; i < n; i++)
      if (uploadBatchBuf[i].seq > maxSeq) maxSeq = uploadBatchBuf[i].seq;
    if (maxSeq > g_maxUploadSeq) g_maxUploadSeq = maxSeq;

    if (xSemaphoreTake(cacheMutex, pdMS_TO_TICKS(100)) == pdTRUE) {
      int popped = 0;
      while (cacheCnt > 0 && cacheBuf[cacheHead].seq <= g_maxUploadSeq) {
        cacheHead = (cacheHead + 1) % MAX_CACHE_NUM;
        cacheCnt--;
        popped++;
      }
      xSemaphoreGive(cacheMutex);
      if (st == UPLOAD_DROP)
        Serial.printf("[Cache] dropped %d toxic entries\n", popped);
      else
        Serial.printf("[Cache] flush ok, popped %d, remain %d\n", popped, cacheCnt);
    }
    return true;
  }
  Serial.println("[Cache] flush fail, keep for retry");
  return false;
}

// ===================== 上报任务 =============================
static void uploadTask(void *pvParam)
{
  ReadingItem item;
  uint32_t failStreak  = 0;
  uint32_t backoffMs   = 0;
  uint32_t lastFlushMs = 0;
  const uint32_t MIN_BACKOFF = 1500;

  for (;;) {
    // 接收带超时，确保空队列也会周期性尝试 flush
    BaseType_t got = xQueueReceive(uploadQueue, &item, pdMS_TO_TICKS(500));
    bool cycleAttempted = false;
    bool cycleSuccess   = false;

    if (got == pdTRUE) {
      cycleAttempted = true;
      UploadStatus ss = uploadSingleReading(item);
      if (ss == UPLOAD_OK)        cycleSuccess = true;
      else if (ss == UPLOAD_RETRY) pushCache(item);
      else                        Serial.println("[Queue] drop toxic single");
    }

    uint32_t now = millis();
    if (now - lastFlushMs >= backoffMs) {
      lastFlushMs = now;
      cycleAttempted = true;
      if (flushCache()) cycleSuccess = true;
    }

    // 退避策略：只看"本轮尝试过网络且失败"
    if (cycleSuccess) {
      failStreak = 0;
      backoffMs  = 0;
    } else if (cycleAttempted) {
      failStreak++;
      uint32_t shift = (failStreak > 4) ? 4 : failStreak;
      backoffMs = 5000u * (1u << (shift - 1));
      if (backoffMs < MIN_BACKOFF) backoffMs = MIN_BACKOFF;
      if (backoffMs > 60000u)      backoffMs = 60000u;
      Serial.printf("[Backoff] fail=%lu next=%lums\n",
                    (unsigned long)failStreak, (unsigned long)backoffMs);
    }
    taskYIELD();
  }
}

// ===================== I2S / Leq ============================
static const i2s_config_t i2s_config = {
    .mode = (i2s_mode_t)(I2S_MODE_MASTER | I2S_MODE_RX),
    .sample_rate = SAMPLE_RATE,
    .bits_per_sample = I2S_BITS_PER_SAMPLE_32BIT,   // P0: 24bit 麦克风
    .channel_format = I2S_CHANNEL_FMT_ONLY_LEFT,
    .communication_format = I2S_COMM_FORMAT_STAND_I2S,
    .intr_alloc_flags = ESP_INTR_FLAG_LEVEL1,
    .dma_buf_count = 8,
    .dma_buf_len = 1024,
    .use_apll = false,
    .tx_desc_auto_clear = false,
    .fixed_mclk = 0
};

static const i2s_pin_config_t pin_config = {
    .mck_io_num   = I2S_PIN_NO_CHANGE,
    .bck_io_num   = SCK_PIN,
    .ws_io_num    = WS_PIN,
    .data_out_num = I2S_PIN_NO_CHANGE,
    .data_in_num  = SD_PIN
};

static inline float micNormalize(int32_t raw)
{
#if MIC_24BIT_LEFT
  return (float)(raw >> 8) * (1.0f / 8388608.0f);   // 24bit / 2^23
#else
  return (float)raw * (1.0f / 2147483648.0f);
#endif
}

static bool readInstantLp(float& outLp, uint32_t& outSamples)
{
  static int32_t sample[FRAME_SAMPLES];   // 2048B 落 BSS，不占 loopTask 栈
  uint32_t bytesToRead = FRAME_SAMPLES * sizeof(int32_t);
  uint32_t bytesRead   = 0;

  esp_err_t ret = i2s_read(I2S_PORT, sample, bytesToRead, &bytesRead, pdMS_TO_TICKS(100));
  if (ret != ESP_OK || bytesRead == 0) return false;
  if (bytesRead % sizeof(int32_t) != 0) return false;

  uint32_t n = bytesRead / sizeof(int32_t);
  outSamples = n;
  if (n == 0) return false;

  float sumSq = 0.0f;
  for (uint32_t i = 0; i < n; i++) {
    float s = micNormalize(sample[i]);
#if ENABLE_A_WEIGHTING
    s = g_aWeight[0].process(s);
    s = g_aWeight[1].process(s);
    s = g_aWeight[2].process(s);
#endif
    sumSq += s * s;
  }
  float rms = sqrtf(sumSq / (float)n);
  if (rms < 1e-6f) rms = 1e-6f;

  float lp = 20.0f * log10f(rms) + CALIB_OFFSET;
  if (!isfinite(lp)) {
    Serial.println("[DSP] non-finite Lp, skip");
    return false;
  }
  outLp  = lp;
  lastLp = lp;
  return true;
}

static void updateLeq()
{
  float lp; uint32_t n;
  if (!readInstantLp(lp, n)) return;

  float dT = (float)n / SAMPLE_RATE;
  float E  = powf(10.0f, lp / 10.0f);
  if (!isfinite(dT) || dT <= 0.0f || !isfinite(E)) return;

  energySum += E * dT;
  sumT      += dT;

  int winCount = 0;
  // 保留窗口尾部残量，按时间比例切分窗口能量
  while (sumT >= LEQ_DURATION) {
    const float winT = LEQ_DURATION;
    const float winE = energySum * (winT / sumT);
    if (winE > 0.0f && isfinite(winE)) {
      float leq = 10.0f * log10f(winE / winT);
      if (isfinite(leq)) {
        lastLeq  = leq;
        leqValid = true;
        leqDirty = true;
        winCount++;
      }
    }
    energySum -= winE;
    sumT      -= winT;
    if (sumT < 1e-6f) { sumT = 0.0f; energySum = 0.0f; break; }
  }
  if (winCount > 1)
    Serial.printf("[Leq] WARN %d windows in one frame — check SAMPLE_RATE\n", winCount);
}

// ===================== Web ==================================
static void handleApiData()
{
  StaticJsonDocument<512> doc;
  doc["point_id"] = POINT_ID;
  doc["location"] = LOCATION;
  String t = getISO8601Time();
  if (t.length() > 0) doc["time"] = t;
  doc["leqValid"] = leqValid;
  if (leqValid) doc["db"] = lastLeq;
  if (lastLp > -119.0f) doc["lp"] = lastLp;   // P2: 未采集不输出

  if (doc.overflowed()) {
    Serial.println("[JSON] /api/data overflow");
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
  doc["uptime_s"]      = millis() / 1000;
  doc["wifi_st"]       = (int)WiFi.status();
  doc["rssi"]          = WiFi.RSSI();
  doc["heap"]          = (uint32_t)ESP.getFreeHeap();
  doc["queue_len"]     = (uint32_t)uxQueueMessagesWaiting(uploadQueue);
  doc["device_id"]     = g_deviceId;
  doc["seq"]           = g_seq;
  doc["max_upload_seq"]= g_maxUploadSeq;
  doc["leq_valid"]     = leqValid;
  doc["last_lp"]       = lastLp;

  if (xSemaphoreTake(cacheMutex, pdMS_TO_TICKS(50)) == pdTRUE) {
    doc["cache_cnt"] = cacheCnt;
    xSemaphoreGive(cacheMutex);
  }
  String payload;
  serializeJson(doc, payload);
  server.send(200, "application/json", payload);
}

static void handleRoot()
{
  server.send(200, "text/plain; charset=utf-8",
      "EchoGrid Node\n"
      "GET /api/data    噪声 JSON\n"
      "GET /api/status  设备状态\n"
      "Leq: 5s A-weighted; Upload: separate RTOS task + TLS rebuild\n");
}

// ===================== setup / loop =========================
void setup()
{
  Serial.begin(115200);
  delay(300);
  Serial.flush();

  // 设备 ID（首次启动写入 NVS）
  g_prefs.begin("echogrid", false);
  g_seq = g_prefs.getUInt("seq", 0);
  String devId = g_prefs.getString("dev_id", "");
  if (devId.length() == 0) {
    uint64_t mac = ESP.getEfuseMac();
    char tmp[24];
    snprintf(tmp, sizeof(tmp), "EG-%04X%08X",
             (uint16_t)(mac >> 32), (uint32_t)mac);
    devId = tmp;
    g_prefs.putString("dev_id", devId);
  }
  copyToBuf(g_deviceId, sizeof(g_deviceId), devId);
  Serial.printf("[NVS] seq=%lu dev=%s\n", (unsigned long)g_seq, g_deviceId);

  designAWeighting((float)SAMPLE_RATE);

  uploadQueue = xQueueCreate(QUEUE_DEPTH, sizeof(ReadingItem));
  cacheMutex  = xSemaphoreCreateMutex();
  if (!uploadQueue || !cacheMutex) {
    Serial.println("[FATAL] queue/mutex failed");
    while (1) { delay(1000); Serial.print("."); }
  }

  // P0: 检查 xTaskCreate 返回值
  if (xTaskCreate(uploadTask, "uploadTask", UPLOAD_TASK_STACK, NULL, 2, NULL) != pdPASS) {
    Serial.println("[FATAL] uploadTask create failed");
    while (1) { delay(1000); Serial.print("."); }
  }

  // I2S 初始化（P0: 失败即停机）
  esp_err_t r = i2s_driver_install(I2S_PORT, &i2s_config, 0, NULL);
  if (r != ESP_OK) {
    Serial.printf("[FATAL] i2s_driver_install: %s\n", esp_err_to_name(r));
    while (1) { delay(1000); Serial.print("."); }
  }
  r = i2s_set_pin(I2S_PORT, &pin_config);
  if (r != ESP_OK) {
    Serial.printf("[FATAL] i2s_set_pin: %s\n", esp_err_to_name(r));
    while (1) { delay(1000); Serial.print("."); }
  }
  i2s_zero_dma_buffer(I2S_PORT);

  // I2S 自检：打印原始样本 min/max，验证麦克风对齐
  {
    delay(200);
    static int32_t probe[256];
    uint32_t br = 0;
    if (i2s_read(I2S_PORT, probe, sizeof(probe), &br, pdMS_TO_TICKS(200)) == ESP_OK && br >= 4) {
      int32_t mn = INT32_MAX, mx = INT32_MIN;
      int cnt = br / 4;
      for (int i = 0; i < cnt; i++) {
        if (probe[i] < mn) mn = probe[i];
        if (probe[i] > mx) mx = probe[i];
      }
      Serial.printf("[I2S] probe min=%ld max=%ld n=%d  (对齐正常: max 应 >1e7 级)\n",
                    (long)mn, (long)mx, cnt);
    } else {
      Serial.println("[I2S] probe failed — check wiring/power");
    }
  }

  WiFi.setHostname(WIFI_HOSTNAME);
  WiFi.setSleep(false);
  WiFi.begin(WIFI_SSID, WIFI_PASS);
  Serial.print("[WiFi] connecting...");
  uint32_t t0 = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - t0 < WIFI_CONN_TIMEOUT) {
    delay(200); Serial.print(".");
  }
  if (WiFi.status() == WL_CONNECTED)
    Serial.printf("\n[WiFi] IP=%s\n", WiFi.localIP().toString().c_str());
  else
    Serial.println("\n[WiFi] timeout, continue offline");

  configTime(TZ_OFFSET_SEC, 0, "ntp.aliyun.com", "ntp1.aliyun.com");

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

  if (leqDirty && (millis() - lastUploadTick > UPLOAD_INTERVAL)) {
    lastUploadTick = millis();
    String t = getISO8601Time();
    if (t.length() > 0) {
      ReadingItem item;
      copyToBuf(item.point_id, sizeof(item.point_id), String(POINT_ID));
      copyToBuf(item.location, sizeof(item.location), String(LOCATION));
      copyToBuf(item.time_iso, sizeof(item.time_iso), t);
      item.period[0] = '\0';                          // P2: 去掉 String("")
      item.db        = lastLeq;
      item.seq       = nextSeq();

      if (xQueueSend(uploadQueue, &item, 0) != pdTRUE) {
        Serial.println("[Queue] full, push cache");
        pushCache(item);
      }
      leqDirty = false;
    } else {
      static uint32_t lastWarn = 0;
      if (millis() - lastWarn > 10000) {
        lastWarn = millis();
        Serial.println("[Upload] skip, NTP not ready");
      }
    }
  }
}
