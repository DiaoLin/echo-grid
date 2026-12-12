#pragma once

#include <stdint.h>
#include "sdkconfig.h"

#define ECHOGRID_FW_VERSION "0.1.0"
#define ECHOGRID_HARDWARE "esp32"

#ifndef CONFIG_ECHOGRID_API_BASE
#define CONFIG_ECHOGRID_API_BASE "https://echogrid.cc.cd"
#endif
#ifndef CONFIG_ECHOGRID_INGEST_TOKEN
#define CONFIG_ECHOGRID_INGEST_TOKEN ""
#endif
#ifndef CONFIG_ECHOGRID_DB_OFFSET
#define CONFIG_ECHOGRID_DB_OFFSET 120
#endif

#define ECHOGRID_API_BASE CONFIG_ECHOGRID_API_BASE
#define ECHOGRID_INGEST_TOKEN CONFIG_ECHOGRID_INGEST_TOKEN
#define ECHOGRID_DB_OFFSET ((float)CONFIG_ECHOGRID_DB_OFFSET)

// ================= 配置与引脚 =================
// I2S 麦克风 (INMP441)
#define MIC_SCK_PIN 16
#define MIC_WS_PIN 4
#define MIC_SD_PIN 17
#define MIC_SAMPLE_RATE 32000

// I2S 功放 (MAX98357A)
#define AMP_BCLK_PIN 27
#define AMP_LRC_PIN 14
#define AMP_DIN_PIN 13
#define AMP_SAMPLE_RATE 16000

// I2C 总线
#define I2C_SDA_PIN 21
#define I2C_SCL_PIN 22
// NFP1315 屏幕模组，控制器为 SSD1315（兼容 SSD1306 指令集）。
// 这里用 7 位地址 0x3C；模块资料上的 0x78 是 8 位地址（0x3C << 1）。
#define OLED_I2C_ADDR 0x3C

// ================= 运行参数 =================
#define MIC_FRAME_SAMPLES 512
#define LEQ_WINDOW_MS 5000
#define SENSOR_PERIOD_MS 10000
#define READING_PERIOD_MS 30000
#define HEARTBEAT_PERIOD_MS 60000
#define WIFI_CONNECT_TIMEOUT_MS 15000
#define PROVISION_IDLE_TIMEOUT_MS (5 * 60 * 1000)
#define DB_ALERT_THRESHOLD 80.0f
#define DB_ALERT_COOLDOWN_MS (60 * 1000)
#define BLE_DEVICE_NAME_PREFIX "EchoGrid-"

// BLE GATT（与后端/网页约定一致）
#define PROV_SERVICE_UUID "6E400001-B5A3-F393-E0A9-E50E24DCCA9E"
#define PROV_RX_UUID      "6E400002-B5A3-F393-E0A9-E50E24DCCA9E"
#define PROV_TX_UUID      "6E400003-B5A3-F393-E0A9-E50E24DCCA9E"

// BLE 返回码
#define PROV_OK 0x00
#define PROV_ACCEPTED 0x01
#define PROV_OOB_OK 0x02
#define PROV_ERR_INVALID_JSON 0x10
#define PROV_ERR_MISSING_SSID 0x11
#define PROV_ERR_SSID_LEN 0x12
#define PROV_ERR_PASS_LEN 0x13
#define PROV_ERR_HOST_LEN 0x14
#define PROV_ERR_MAC_FORMAT 0x15
#define PROV_ERR_OOB 0x16
#define PROV_ERR_NOT_AUTH 0x17
#define PROV_ERR_NVS_WRITE 0x18
#define PROV_ERR_REGISTER 0x19
#define PROV_ERR_WIFI_TIMEOUT 0x20
#define PROV_ERR_WIFI_AUTH 0x21
#define PROV_ERR_WIFI_NO_AP 0x22
#define PROV_ERR_BUSY 0x30

const char *app_firmware_version(void);
const char *app_api_base(void);
const char *app_ingest_token(void);
