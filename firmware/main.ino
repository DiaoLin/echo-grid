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
#include <stdio.h>
#include <esp_system.h>
#include <esp_task_wdt.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <freertos/queue.h>
#include <freertos/semphr.h>
#include <atomic>

// ============================================================================
// CONFIG
// ============================================================================
#define API_BASE          "https://echogrid.cc.cd"
#define INGEST_TOKEN      ""

#define POINT_ID          "P01"
#define LOCATION          "教学楼A走廊"

#define MIC_I2S_PORT      I2S_NUM_0
#define MIC_SCK_PIN       26
#define MIC_WS_PIN        25
#define MIC_SD_PIN        33
#define MIC_SAMPLE_RATE   32000
#define MIC_FRAME         512

#define I2C_SDA_PIN       21
#define I2C_SCL_PIN       22

#define LEQ_DURATION      5.0f
#define CALIB_OFFSET      120.0f
#define ENABLE_A_WEIGHTING 1

#define ALARM_LEQ_DBA     65.0f
#define ALARM_CONFIRM_WIN 3
#define ALARM_COOLDOWN_MS 60000
#define ALARM_RECOVER_WIN 6

#define UPLOAD_INTERVAL   5000
#define MAX_CACHE_NUM     50
#define QUEUE_DEPTH       8
#define UPLOAD_TASK_STACK 24576
#define BATCH_SIZE        20

#define TZ_OFFSET_SEC     (8 * 3600)
#define TZ_SUFFIX         "+08:00"

// ============================================================================
// ROOT CA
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
// TYPES
// ============================================================================
struct ReadingItem {
  char point_id[16];
  char location[64];
  char time_iso[40];
  uint32_t uptime_ms;
  float db;
  char period[16];
  uint32_t seq;
};

struct NetworkConfig {
  char ssid[33];
  char pass[65];
  char hostname[32];
  char mac[18];
};

struct Biquad {
  float b0 = 1.0f, b1 = 0.0f, b2 = 0.0f;
  float a1 = 0.0f, a2 = 0.0f, z1 = 0.0f, z2 = 0.0f;
  void reset() { z1 = z2 = 0.0f; }
  inline float process(float x) {
    float y = b0 * x + z1;
    z1 = b1 * x - a1 * y + z2;
    z2 = b2 * x - a2 * y;
    return y;
  }
};

// ============================================================================
// GLOBALS
// ============================================================================
static QueueHandle_t uploadQueue = nullptr;
static SemaphoreHandle_t cacheMutex = nullptr;
static SemaphoreHandle_t i2cMutex = nullptr;

static ReadingItem cacheBuf[MAX_CACHE_NUM];
static ReadingItem uploadBatchBuf[BATCH_SIZE];
static int cacheHead = 0;
static int cacheCnt = 0;

static uint32_t g_seq = 0;
static uint32_t g_maxUploadSeq = 0;
static uint32_t lastUploadTick = 0;

static volatile float lastLeq = 0.0f;
static volatile float lastLp = -120.0f;
static volatile bool leqValid = false;
static volatile bool leqDirty = false;

static Adafruit_AHTX0 s_aht;
static volatile float g_tempC = NAN;
static volatile float g_humRH = NAN;
static std::atomic<bool> g_ahtOk{false};

static WiFiClientSecure g_tlsClient;
static bool g_tlsCaInjected = false;

static NimBLECharacteristic* g_bleTx = nullptr;
static volatile bool g_bleBusy = false;
static volatile bool g_bleDone = false;
static char g_blePayload[512];
static size_t g_bleLen = 0;
static volatile bool g_blePending = false;

static WebServer server(80);

// ============================================================================
// UTILITIES
// ============================================================================
static inline bool seqNewer(uint32_t a, uint32_t b) {
  return (int32_t)(a - b) > 0;
}

static void copyToBuf(char* dst, size_t cap, const String& value) {
  if (!cap) return;
  size_t n = value.length();
  if (n >= cap) n = cap - 1;
  memcpy(dst, value.c_str(), n);
  dst[n] = '\0';
}

static String iso8601Time() {
  time_t now = time(nullptr);
  struct tm local;
  if (!localtime_r(&now, &local) || local.tm_year < (2020 - 1900)) return "";

  char buf[40];
  strftime(buf, sizeof(buf), "%Y-%m-%dT%H:%M:%S" TZ_SUFFIX, &local);
  return String(buf);
}

static bool backfillTime(ReadingItem& item) {
  if (item.time_iso[0] != '\0') return true;

  time_t now = time(nullptr);
  struct tm local;
  if (!localtime_r(&now, &local) || local.tm_year < (2020 - 1900)) return false;

  uint32_t elapsedMs = millis() - item.uptime_ms;
  if (elapsedMs > 7UL * 24 * 3600 * 1000) return false;

  time_t estimated = now - (time_t)(elapsedMs / 1000);
  struct tm measured;
  if (!localtime_r(&estimated, &measured)) return false;

  strftime(item.time_iso, sizeof(item.time_iso),
           "%Y-%m-%dT%H:%M:%S" TZ_SUFFIX, &measured);
  return item.time_iso[0] != '\0';
}

static bool resolvePeriod(const char* timeIso, char* out, size_t outSize) {
  if (!timeIso || !out || !outSize) return false;

  int hour = -1;
  int minute = -1;
  if (sscanf(timeIso, "%*4d-%*2d-%*2dT%d:%d", &hour, &minute) != 2) return false;
  if (hour < 0 || hour > 23 || minute < 0 || minute > 59) return false;

  int minutes = hour * 60 + minute;
  const char* period;
  if (minutes >= 12 * 60 && minutes < 14 * 60) period = "午休";
  else if (minutes >= 17 * 60) period = "放学";
  else period = "课间";

  if (strlen(period) >= outSize) return false;
  strcpy(out, period);
  return true;
}

static bool normalizeReading(ReadingItem& item) {
  if (!isfinite(item.db) || item.db < 0.0f || item.db > 200.0f) return false;
  item.db = roundf(item.db * 10.0f) / 10.0f;
  if (item.period[0] == '\0') {
    resolvePeriod(item.time_iso, item.period, sizeof(item.period));
  }
  return true;
}

static void wifiServiceTick() {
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
// A WEIGHTING
// ============================================================================
#if ENABLE_A_WEIGHTING
static Biquad g_aW[3];
static void designAWeighting(float fs) {
  const float f1 = 20.598997f, f2 = 107.65265f;
  const float f3 = 737.86223f, f4 = 12194.217f;
  const float K = 2.0f * fs;
  const float P = 2.0f * (float)M_PI;

  float zp1 = (K - P * f1) / (K + P * f1);
  float zp2 = (K - P * f2) / (K + P * f2);
  float zp3 = (K - P * f3) / (K + P * f3);
  float zp4 = (K - P * f4) / (K + P * f4);

  g_aW[0].b0 = 1; g_aW[0].b1 = -2; g_aW[0].b2 = 1;
  g_aW[0].a1 = -2 * zp4; g_aW[0].a2 = zp4 * zp4;
  g_aW[1].b0 = 1;
  g_aW[1].a1 = -2 * zp1; g_aW[1].a2 = zp1 * zp1;
  g_aW[2].b0 = 1;
  g_aW[2].a1 = -(zp2 + zp3); g_aW[2].a2 = zp2 * zp3;

  float w = P * 1000.0f / fs;
  float cw = cosf(w), sw = sinf(w);
  float c2 = cosf(2 * w), s2 = sinf(2 * w);
  float gain = 1.0f;

  for (int s = 0; s < 3; s++) {
    float nr = g_aW[s].b0 + g_aW[s].b1 * cw + g_aW[s].b2 * c2;
    float ni = -(g_aW[s].b1 * sw + g_aW[s].b2 * s2);
    float dr = 1.0f + g_aW[s].a1 * cw + g_aW[s].a2 * c2;
    float di = -(g_aW[s].a1 * sw + g_aW[s].a2 * s2);
    gain *= sqrtf(nr * nr + ni * ni) / sqrtf(dr * dr + di * di);
  }

  float norm = 1.0f / gain;
  g_aW[0].b0 *= norm;
  g_aW[0].b1 *= norm;
  g_aW[0].b2 *= norm;
  for (Biquad& stage : g_aW) stage.reset();

  Serial.printf("[A-weight] fs=%d norm=%.4f\n", (int)fs, norm);
}
#endif

// ============================================================================
// MICROPHONE AND DSP
// ============================================================================
static const i2s_config_t MIC_CFG = {
  .mode = (i2s_mode_t)(I2S_MODE_MASTER | I2S_MODE_RX),
  .sample_rate = MIC_SAMPLE_RATE,
  .bits_per_sample = I2S_BITS_PER_SAMPLE_32BIT,
  .channel_format = I2S_CHANNEL_FMT_ONLY_LEFT,
  .communication_format = I2S_COMM_FORMAT_STAND_I2S,
  .intr_alloc_flags = ESP_INTR_FLAG_LEVEL1,
  .dma_buf_count = 8,
  .dma_buf_len = 1024,
  .use_apll = false,
  .tx_desc_auto_clear = false,
  .fixed_mclk = 0
};

static const i2s_pin_config_t MIC_PIN = {
  .mck_io_num = I2S_PIN_NO_CHANGE,
  .bck_io_num = MIC_SCK_PIN,
  .ws_io_num = MIC_WS_PIN,
  .data_out_num = I2S_PIN_NO_CHANGE,
  .data_in_num = MIC_SD_PIN
};

static float energySum = 0.0f;
static float sumT = 0.0f;

static bool readInstantLp(float& outLp, uint32_t& outN) {
  static int32_t samples[MIC_FRAME];
  uint32_t bytesRead = 0;

  esp_err_t result = i2s_read(MIC_I2S_PORT, samples, sizeof(samples),
                              &bytesRead, pdMS_TO_TICKS(100));
  if (result != ESP_OK || bytesRead == 0 || (bytesRead & 3)) return false;

  uint32_t n = bytesRead >> 2;
  outN = n;
  float sumSq = 0.0f;

  for (uint32_t i = 0; i < n; i++) {
    float sample = (float)(samples[i] >> 8) * (1.0f / 8388608.0f);
#if ENABLE_A_WEIGHTING
    sample = g_aW[0].process(sample);
    sample = g_aW[1].process(sample);
    sample = g_aW[2].process(sample);
#endif
    sumSq += sample * sample;
  }

  float rms = sqrtf(sumSq / (float)n);
  if (rms < 1e-6f) rms = 1e-6f;

  float lp = 20.0f * log10f(rms) + CALIB_OFFSET;
  if (!isfinite(lp)) return false;

  outLp = lp;
  lastLp = lp;
  return true;
}

static void updateLeq() {
  static int overCount = 0;
  static int underCount = 0;
  static bool alarmActive = false;
  static uint32_t lastAlarmMs = 0;

  float lp;
  uint32_t n;
  if (!readInstantLp(lp, n)) return;

  float dt = (float)n / MIC_SAMPLE_RATE;
  float energy = powf(10.0f, lp / 10.0f);
  if (!isfinite(dt) || dt <= 0.0f || !isfinite(energy)) return;

  energySum += energy * dt;
  sumT += dt;

  bool gotWindow = false;
  float windowLeq = 0.0f;

  while (sumT >= LEQ_DURATION) {
    float windowE = energySum * (LEQ_DURATION / sumT);
    if (windowE > 0.0f && isfinite(windowE)) {
      float leq = 10.0f * log10f(windowE / LEQ_DURATION);
      if (isfinite(leq)) {
        lastLeq = leq;
        leqValid = true;
        leqDirty = true;
        gotWindow = true;
        windowLeq = leq;
      }
    }

    energySum -= windowE;
    sumT -= LEQ_DURATION;
    if (sumT < 1e-6f) {
      sumT = 0.0f;
      energySum = 0.0f;
      break;
    }
  }

  if (!gotWindow) return;

  if (windowLeq > ALARM_LEQ_DBA) {
    overCount++;
    underCount = 0;

    if (!alarmActive &&
        overCount >= ALARM_CONFIRM_WIN &&
        millis() - lastAlarmMs > ALARM_COOLDOWN_MS) {
      alarmActive = true;
      lastAlarmMs = millis();
      Serial.println("[Alarm] 当前噪声超标，请降低音量");
    }
  } else {
    underCount++;
    overCount = 0;
    if (alarmActive && underCount >= ALARM_RECOVER_WIN) alarmActive = false;
  }
}

// ============================================================================
// NETWORK CONFIG
// ============================================================================
static bool nvsLoadNet(NetworkConfig& config) {
  Preferences preferences;
  if (!preferences.begin("netcfg", true)) return false;

  bool exists = preferences.isKey("ssid");
  if (exists) {
    memset(&config, 0, sizeof(config));
    preferences.getString("ssid", config.ssid, sizeof(config.ssid));
    preferences.getString("pass", config.pass, sizeof(config.pass));
    preferences.getString("hostname", config.hostname, sizeof(config.hostname));
    preferences.getString("mac", config.mac, sizeof(config.mac));
  }

  preferences.end();
  return exists && config.ssid[0] != '\0';
}

static bool nvsSaveNet(const NetworkConfig& config) {
  Preferences preferences;
  if (!preferences.begin("netcfg", false)) return false;

  bool ok = true;
  ok &= preferences.putString("ssid", config.ssid) > 0;
  ok &= preferences.putString("pass", config.pass) > 0;
  ok &= preferences.putString("hostname", config.hostname) > 0;
  ok &= preferences.putString("mac", config.mac) > 0;
  preferences.end();
  return ok;
}

// ============================================================================
// BLE PROVISIONING
// ============================================================================
enum ProvisionCode : uint8_t {
  PROV_OK = 0x00,
  PROV_ACCEPTED = 0x01,
  PROV_INVALID_JSON = 0x10,
  PROV_MISSING_SSID = 0x11,
  PROV_SSID_LEN = 0x12,
  PROV_PASS_LEN = 0x13,
  PROV_HOST_LEN = 0x14,
  PROV_MAC_FORMAT = 0x15,
  PROV_NVS_WRITE = 0x18,
  PROV_WIFI_TIMEOUT = 0x20,
  PROV_WIFI_AUTH = 0x21,
  PROV_WIFI_NO_AP = 0x22,
  PROV_BUSY = 0x30
};

static void bleSend(ProvisionCode code, const char* message = "") {
  if (!g_bleTx) return;

  uint8_t data[128];
  data[0] = (uint8_t)code;
  size_t length = strnlen(message, 127);
  memcpy(data + 1, message, length);
  g_bleTx->setValue(data, 1 + length);
  g_bleTx->notify();
}

static bool validMac(const char* mac) {
  if (strlen(mac) != 17) return false;
  for (int i = 0; i < 17; i++) {
    if (i % 3 == 2) {
      if (mac[i] != ':') return false;
    } else if (!isxdigit((unsigned char)mac[i])) {
      return false;
    }
  }
  return true;
}

static void handleBlePayload(const uint8_t* data, size_t length) {
  if (g_bleBusy) {
    bleSend(PROV_BUSY);
    return;
  }
  g_bleBusy = true;

  StaticJsonDocument<512> document;
  if (deserializeJson(document, data, length)) {
    bleSend(PROV_INVALID_JSON);
    g_bleBusy = false;
    return;
  }

  if (!document.containsKey("ssid")) {
    bleSend(PROV_MISSING_SSID);
    g_bleBusy = false;
    return;
  }

  const char* ssid = document["ssid"] | "";
  const char* pass = document["pass"] | "";
  const char* hostname = document["hostname"] | "";
  const char* mac = document["mac"] | "";

  if (!ssid[0] || strlen(ssid) > 32) {
    bleSend(PROV_SSID_LEN);
    g_bleBusy = false;
    return;
  }
  if (strlen(pass) > 64) {
    bleSend(PROV_PASS_LEN);
    g_bleBusy = false;
    return;
  }
  if (strlen(hostname) > 31) {
    bleSend(PROV_HOST_LEN);
    g_bleBusy = false;
    return;
  }
  if (mac[0] && !validMac(mac)) {
    bleSend(PROV_MAC_FORMAT);
    g_bleBusy = false;
    return;
  }

  NetworkConfig config = {};
  strncpy(config.ssid, ssid, sizeof(config.ssid) - 1);
  strncpy(config.pass, pass, sizeof(config.pass) - 1);
  strncpy(config.hostname, hostname, sizeof(config.hostname) - 1);
  strncpy(config.mac, mac, sizeof(config.mac) - 1);

  if (!nvsSaveNet(config)) {
    bleSend(PROV_NVS_WRITE);
    g_bleBusy = false;
    return;
  }

  bleSend(PROV_ACCEPTED, "connecting...");
  WiFi.begin(config.ssid, config.pass);

  uint32_t start = millis();
  wl_status_t last = WL_IDLE_STATUS;

  while (millis() - start < 15000) {
    last = WiFi.status();
    if (last == WL_CONNECTED) {
      bleSend(PROV_OK, WiFi.localIP().toString().c_str());
      g_bleDone = true;
      g_bleBusy = false;
      return;
    }
    esp_task_wdt_reset();
    delay(200);
  }

  if (last == WL_NO_SSID_AVAIL) bleSend(PROV_WIFI_NO_AP);
  else if (last == WL_CONNECT_FAILED) bleSend(PROV_WIFI_AUTH);
  else bleSend(PROV_WIFI_TIMEOUT);

  g_bleBusy = false;
}

class BleRxCallback : public NimBLECharacteristicCallbacks {
  void onWrite(NimBLECharacteristic* characteristic) override {
    if (g_bleBusy || g_blePending) {
      bleSend(PROV_BUSY);
      return;
    }

    std::string value = characteristic->getValue();
    if (value.size() >= sizeof(g_blePayload)) return;

    memcpy(g_blePayload, value.data(), value.size());
    g_bleLen = value.size();
    g_blePayload[g_bleLen] = '\0';
    g_blePending = true;
  }
};

static void provisioningRun() {
  uint64_t efuse = ESP.getEfuseMac();
  char advertisingName[24];
  snprintf(advertisingName, sizeof(advertisingName),
           "EchoGrid-%04X", (uint16_t)(efuse & 0xffff));

  NimBLEDevice::init(advertisingName);
  NimBLEDevice::setMTU(185);

  NimBLEServer* serverDevice = NimBLEDevice::createServer();
  NimBLEService* service =
    serverDevice->createService("6E400001-B5A3-F393-E0A9-E50E24DCCA9E");

  NimBLECharacteristic* rx = service->createCharacteristic(
    "6E400002-B5A3-F393-E0A9-E50E24DCCA9E",
    NIMBLE_PROPERTY::WRITE | NIMBLE_PROPERTY::WRITE_NR);
  rx->setCallbacks(new BleRxCallback());

  g_bleTx = service->createCharacteristic(
    "6E400003-B5A3-F393-E0A9-E50E24DCCA9E",
    NIMBLE_PROPERTY::NOTIFY);

  service->start();

  NimBLEAdvertising* advertising = NimBLEDevice::getAdvertising();
  advertising->addServiceUUID("6E400001-B5A3-F393-E0A9-E50E24DCCA9E");
  advertising->setName(advertisingName);
  advertising->start();

  Serial.printf("[Prov] advertising %s\n", advertisingName);

  uint32_t start = millis();
  while (!g_bleDone && millis() - start < 300000) {
    if (g_blePending) {
      g_blePending = false;
      handleBlePayload((const uint8_t*)g_blePayload, g_bleLen);
    }
    esp_task_wdt_reset();
    delay(50);
  }

  advertising->stop();
  NimBLEDevice::deinit(true);

  // 成功或超时都重启，避免停留在配网状态。
  if (g_bleDone) delay(3000);
  ESP.restart();
}

// ============================================================================
// OLED
// ============================================================================
static U8G2_SSD1306_128X64_NONAME_F_HW_I2C oled(
  U8G2_R0, U8X8_PIN_NONE, I2C_SCL_PIN, I2C_SDA_PIN);

static void oledStatus(const char* line1, const char* line2) {
  if (i2cMutex && xSemaphoreTake(i2cMutex, pdMS_TO_TICKS(100)) == pdTRUE) {
    oled.clearBuffer();
    oled.setFont(u8g2_font_6x10_tf);
    oled.drawStr(0, 20, line1);
    oled.drawStr(0, 40, line2);
    oled.sendBuffer();
    xSemaphoreGive(i2cMutex);
  }
}

static void oledTask(void*) {
  char buffer[24];
  for (;;) {
    bool connected = WiFi.status() == WL_CONNECTED;
    float leq = lastLeq;
    float lp = lastLp;
    bool valid = leqValid;

    int cached = 0;
    if (cacheMutex && xSemaphoreTake(cacheMutex, pdMS_TO_TICKS(10)) == pdTRUE) {
      cached = cacheCnt;
      xSemaphoreGive(cacheMutex);
    }

    if (i2cMutex && xSemaphoreTake(i2cMutex, pdMS_TO_TICKS(100)) == pdTRUE) {
      oled.clearBuffer();
      oled.setFont(u8g2_font_6x10_tf);
      oled.drawStr(0, 10, connected ? "WiFi: OK" : "WiFi: OFF");

      if (valid) snprintf(buffer, sizeof(buffer), "Leq: %.1f dBA", leq);
      else strcpy(buffer, "Leq: --");
      oled.drawStr(0, 26, buffer);

      snprintf(buffer, sizeof(buffer), "Lp: %.1f dB", lp);
      oled.drawStr(0, 42, buffer);

      snprintf(buffer, sizeof(buffer), "Cache: %d", cached);
      oled.drawStr(0, 58, buffer);

      oled.sendBuffer();
      xSemaphoreGive(i2cMutex);
    }

    esp_task_wdt_reset();
    vTaskDelay(pdMS_TO_TICKS(2000));
  }
}

// ============================================================================
// AHT20
// ============================================================================
static void aht20Task(void*) {
  bool initialized = false;
  if (i2cMutex && xSemaphoreTake(i2cMutex, portMAX_DELAY) == pdTRUE) {
    initialized = s_aht.begin();
    xSemaphoreGive(i2cMutex);
  }

  if (!initialized) {
    Serial.println("[AHT20] not found");
    g_ahtOk.store(false);
    vTaskDelete(nullptr);
    return;
  }

  g_ahtOk.store(true);

  for (;;) {
    sensors_event_t humidity;
    sensors_event_t temperature;
    bool got = false;

    if (i2cMutex && xSemaphoreTake(i2cMutex, pdMS_TO_TICKS(200)) == pdTRUE) {
      got = s_aht.getEvent(&humidity, &temperature);
      xSemaphoreGive(i2cMutex);
    }

    if (got && isfinite(temperature.temperature) &&
        isfinite(humidity.relative_humidity)) {
      g_tempC = temperature.temperature;
      g_humRH = humidity.relative_humidity;
    }

    esp_task_wdt_reset();
    vTaskDelay(pdMS_TO_TICKS(30000));
  }
}

// ============================================================================
// HTTP UPLOAD
// ============================================================================
enum UploadStatus { UPLOAD_OK, UPLOAD_RETRY, UPLOAD_DROP };

static void tlsEnsureCa() {
  if (g_tlsCaInjected) return;
  g_tlsClient.setCACert(ROOT_CA_PEM);
  g_tlsCaInjected = true;
}

static void addAuth(HTTPClient& http) {
  if (strlen(INGEST_TOKEN) > 0) {
    http.addHeader("Authorization", String("Bearer ") + INGEST_TOKEN);
  }
}

static UploadStatus checkHttpStatus(int code, const char* tag) {
  if (code >= 200 && code < 300) return UPLOAD_OK;
  if (code >= 400 && code < 500 && code != 408 && code != 429) {
    Serial.printf("[HTTP] %s DROP code=%d\n", tag, code);
    return UPLOAD_DROP;
  }
  Serial.printf("[HTTP] %s RETRY code=%d\n", tag, code);
  return UPLOAD_RETRY;
}

static void fillReadingJson(JsonObject object, const ReadingItem& item) {
  // 与仓库 API 一致：只发送 point_id/location/time/db/period。
  object["point_id"] = item.point_id;
  object["location"] = item.location;
  object["time"] = item.time_iso;
  object["db"] = item.db;
  if (item.period[0] != '\0') object["period"] = item.period;
}

static UploadStatus uploadSingleReading(ReadingItem item) {
  if (WiFi.status() != WL_CONNECTED) return UPLOAD_RETRY;
  if (!normalizeReading(item)) {
    Serial.println("[HTTP] drop invalid db");
    return UPLOAD_DROP;
  }
  if (!backfillTime(item)) return UPLOAD_RETRY;

  tlsEnsureCa();
  HTTPClient http;
  http.setTimeout(10000);
  http.setReuse(false);

  String url = String(API_BASE) + "/api/readings";
  if (!http.begin(g_tlsClient, url)) return UPLOAD_RETRY;

  http.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);
  http.addHeader("Content-Type", "application/json");
  addAuth(http);

  StaticJsonDocument<640> document;
  fillReadingJson(document.to<JsonObject>(), item);

  if (document.overflowed()) {
    http.end();
    return UPLOAD_DROP;
  }

  String payload;
  serializeJson(document, payload);

  int code = http.POST(payload);
  http.end();
  return checkHttpStatus(code, "single");
}

static UploadStatus batchUploadReadings(ReadingItem* items, int count) {
  if (WiFi.status() != WL_CONNECTED || count <= 0) return UPLOAD_RETRY;

  tlsEnsureCa();
  HTTPClient http;
  http.setTimeout(15000);
  http.setReuse(false);

  String url = String(API_BASE) + "/api/readings/batch";
  if (!http.begin(g_tlsClient, url)) return UPLOAD_RETRY;

  http.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);
  http.addHeader("Content-Type", "application/json");
  addAuth(http);

  StaticJsonDocument<8192> document;
  JsonArray readings = document["readings"].to<JsonArray>();

  for (int i = 0; i < count; i++) {
    if (items[i].time_iso[0] == '\0') continue;

    ReadingItem item = items[i];
    if (!normalizeReading(item)) continue;

    JsonObject object = readings.add<JsonObject>();
    fillReadingJson(object, item);
  }

  if (readings.size() == 0) {
    http.end();
    return UPLOAD_DROP;
  }
  if (document.overflowed()) {
    http.end();
    return UPLOAD_RETRY;
  }

  String payload;
  serializeJson(document, payload);

  int code = http.POST(payload);
  http.end();
  return checkHttpStatus(code, "batch");
}

// ============================================================================
// RING CACHE
// ============================================================================
static void pushCache(const ReadingItem& item) {
  if (item.time_iso[0] == '\0' && item.uptime_ms == 0) return;
  if (!cacheMutex) return;
  if (xSemaphoreTake(cacheMutex, pdMS_TO_TICKS(100)) != pdTRUE) return;

  int index = (cacheHead + cacheCnt) % MAX_CACHE_NUM;
  if (cacheCnt >= MAX_CACHE_NUM) {
    cacheHead = (cacheHead + 1) % MAX_CACHE_NUM;
    Serial.println("[Cache] full, overwrite oldest");
  } else {
    cacheCnt++;
  }

  cacheBuf[index] = item;
  xSemaphoreGive(cacheMutex);
}

static bool popCacheThroughSeq(uint32_t maxSeq) {
  if (!cacheMutex) return false;
  if (xSemaphoreTake(cacheMutex, pdMS_TO_TICKS(100)) != pdTRUE) return false;

  int popped = 0;
  while (cacheCnt > 0 &&
         !seqNewer(cacheBuf[cacheHead].seq, maxSeq)) {
    cacheHead = (cacheHead + 1) % MAX_CACHE_NUM;
    cacheCnt--;
    popped++;
  }

  xSemaphoreGive(cacheMutex);
  Serial.printf("[Cache] popped=%d remain=%d\n", popped, cacheCnt);
  return true;
}

static bool flushCache() {
  if (!cacheMutex) return false;
  if (xSemaphoreTake(cacheMutex, pdMS_TO_TICKS(100)) != pdTRUE) return false;

  if (cacheCnt == 0) {
    xSemaphoreGive(cacheMutex);
    return true;
  }

  int count = cacheCnt < BATCH_SIZE ? cacheCnt : BATCH_SIZE;
  uint32_t maxSeq = g_maxUploadSeq;

  for (int i = 0; i < count; i++) {
    uploadBatchBuf[i] = cacheBuf[(cacheHead + i) % MAX_CACHE_NUM];
    if (seqNewer(uploadBatchBuf[i].seq, maxSeq)) {
      maxSeq = uploadBatchBuf[i].seq;
    }
  }

  xSemaphoreGive(cacheMutex);

  for (int i = 0; i < count; i++) {
    if (!backfillTime(uploadBatchBuf[i])) {
      Serial.println("[Cache] hold, NTP not ready");
      return false;
    }
  }

  UploadStatus status = batchUploadReadings(uploadBatchBuf, count);
  if (status == UPLOAD_OK || status == UPLOAD_DROP) {
    popCacheThroughSeq(maxSeq);
    if (seqNewer(maxSeq, g_maxUploadSeq)) g_maxUploadSeq = maxSeq;
    return true;
  }

  Serial.println("[Cache] flush fail, keep");
  return false;
}

static void uploadTask(void*) {
  ReadingItem item;
  uint32_t failStreak = 0;
  uint32_t backoffMs = 0;
  uint32_t lastFlushMs = 0;

  for (;;) {
    bool attempted = false;
    bool success = false;

    BaseType_t got = xQueueReceive(uploadQueue, &item, pdMS_TO_TICKS(500));
    if (got == pdTRUE) {
      attempted = true;
      UploadStatus status = uploadSingleReading(item);
      if (status == UPLOAD_OK) {
        success = true;
      } else if (status == UPLOAD_RETRY) {
        pushCache(item);
      } else {
        Serial.println("[Queue] toxic reading dropped");
      }
    }

    uint32_t now = millis();
    if (now - lastFlushMs >= backoffMs) {
      lastFlushMs = now;
      attempted = true;
      if (flushCache()) success = true;
    }

    if (success) {
      failStreak = 0;
      backoffMs = 0;
    } else if (attempted) {
      failStreak++;
      uint32_t shift = failStreak > 5 ? 5 : failStreak;
      backoffMs = 5000u * (1u << (shift - 1));
      if (backoffMs > 60000u) backoffMs = 60000u;
    }

    esp_task_wdt_reset();
    taskYIELD();
  }
}

// ============================================================================
// WEB API
// ============================================================================
static void handleApiData() {
  StaticJsonDocument<512> document;
  document["point_id"] = POINT_ID;
  document["location"] = LOCATION;

  String timeText = iso8601Time();
  if (timeText.length()) document["measured_at"] = timeText;

  document["leqValid"] = leqValid;
  if (leqValid) document["db"] = lastLeq;
  if (lastLp > -119.0f) document["lp"] = lastLp;

  String payload;
  serializeJson(document, payload);
  server.send(200, "application/json", payload);
}

static void handleApiStatus() {
  StaticJsonDocument<512> document;
  document["uptime_s"] = millis() / 1000;
  document["wifi_st"] = (int)WiFi.status();
  document["rssi"] = WiFi.RSSI();
  document["heap"] = (uint32_t)ESP.getFreeHeap();
  document["queue_len"] = uploadQueue
    ? (uint32_t)uxQueueMessagesWaiting(uploadQueue) : 0;
  document["seq"] = g_seq;
  document["leq_valid"] = leqValid;
  document["last_lp"] = lastLp;

  if (cacheMutex && xSemaphoreTake(cacheMutex, pdMS_TO_TICKS(50)) == pdTRUE) {
    document["cache_cnt"] = cacheCnt;
    xSemaphoreGive(cacheMutex);
  }

  String payload;
  serializeJson(document, payload);
  server.send(200, "application/json", payload);
}

static void handleRoot() {
  server.send(200, "text/plain; charset=utf-8",
              "EchoGrid Node\n/api/data\n/api/status\n");
}

// ============================================================================
// SETUP AND LOOP
// ============================================================================
static bool tryConnectWifi(const NetworkConfig& config, uint32_t timeoutMs) {
  WiFi.mode(WIFI_STA);
  if (config.hostname[0]) WiFi.setHostname(config.hostname);
  WiFi.setSleep(false);
  WiFi.begin(config.ssid, config.pass);

  uint32_t start = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - start < timeoutMs) {
    esp_task_wdt_reset();
    delay(200);
  }

  return WiFi.status() == WL_CONNECTED;
}

void setup() {
  Serial.begin(115200);
  delay(300);
  Serial.flush();

  esp_task_wdt_init(30, true);
  esp_task_wdt_add(nullptr);

  Wire.begin(I2C_SDA_PIN, I2C_SCL_PIN);
  i2cMutex = xSemaphoreCreateMutex();
  if (!i2cMutex) {
    Serial.println("[FATAL] i2c mutex");
    while (true) delay(1000);
  }

  oled.begin();
  oled.setFont(u8g2_font_6x10_tf);
  oledStatus("Booting...", "");

  NetworkConfig config;
  bool connected = nvsLoadNet(config) && tryConnectWifi(config, 30000);

  if (!connected) {
    oledStatus("Config Mode", "BLE: EchoGrid-* ");
    provisioningRun();
  }

  connected = WiFi.status() == WL_CONNECTED;
  oledStatus(connected ? "WiFi OK" : "OFFLINE",
             connected ? WiFi.localIP().toString().c_str() : "No network");

  if (connected) {
    configTime(TZ_OFFSET_SEC, 0,
               "ntp.aliyun.com", "ntp1.aliyun.com");
  }

#if ENABLE_A_WEIGHTING
  designAWeighting((float)MIC_SAMPLE_RATE);
#endif

  uploadQueue = xQueueCreate(QUEUE_DEPTH, sizeof(ReadingItem));
  cacheMutex = xSemaphoreCreateMutex();

  if (!uploadQueue || !cacheMutex) {
    Serial.println("[FATAL] queue/mutex");
    while (true) delay(1000);
  }

  esp_err_t result = i2s_driver_install(MIC_I2S_PORT, &MIC_CFG, 0, nullptr);
  if (result != ESP_OK) {
    Serial.printf("[FATAL] mic %s\n", esp_err_to_name(result));
    while (true) delay(1000);
  }

  result = i2s_set_pin(MIC_I2S_PORT, &MIC_PIN);
  if (result != ESP_OK) {
    Serial.printf("[FATAL] mic pin %s\n", esp_err_to_name(result));
    while (true) delay(1000);
  }
  i2s_zero_dma_buffer(MIC_I2S_PORT);

  static int32_t warmup[256];
  for (int i = 0; i < 3; i++) {
    uint32_t bytesRead = 0;
    i2s_read(MIC_I2S_PORT, warmup, sizeof(warmup), &bytesRead,
             pdMS_TO_TICKS(200));
  }

  if (xTaskCreate(uploadTask, "upload", UPLOAD_TASK_STACK,
                  nullptr, 2, nullptr) != pdPASS) {
    Serial.println("[FATAL] uploadTask");
    while (true) delay(1000);
  }

  xTaskCreate(aht20Task, "aht20", 4096, nullptr, 0, nullptr);
  xTaskCreate(oledTask, "oled", 4096, nullptr, 0, nullptr);

  server.on("/api/data", handleApiData);
  server.on("/api/status", handleApiStatus);
  server.on("/", handleRoot);
  server.begin();

  Serial.println("[Web] started");
}

void loop() {
  server.handleClient();
  updateLeq();
  wifiServiceTick();
  esp_task_wdt_reset();

  if (leqDirty && millis() - lastUploadTick >= UPLOAD_INTERVAL) {
    lastUploadTick = millis();

    ReadingItem item = {};
    copyToBuf(item.point_id, sizeof(item.point_id), String(POINT_ID));
    copyToBuf(item.location, sizeof(item.location), String(LOCATION));

    String timeText = iso8601Time();
    if (timeText.length()) {
      copyToBuf(item.time_iso, sizeof(item.time_iso), timeText);
    } else {
      item.time_iso[0] = '\0';
    }

    item.uptime_ms = millis();
    item.db = lastLeq;
    item.seq = ++g_seq;

    if (normalizeReading(item)) {
      if (xQueueSend(uploadQueue, &item, 0) != pdTRUE) {
        Serial.println("[Queue] full, push cache");
        pushCache(item);
      }
    } else {
      Serial.println("[Loop] invalid db, reading dropped");
    }

    leqDirty = false;
  }
}
