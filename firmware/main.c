#include <stdio.h>
#include <string.h>
#include <math.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "freertos/event_groups.h"
#include "esp_system.h"
#include "esp_wifi.h"
#include "esp_event.h"
#include "esp_log.h"
#include "nvs_flash.h"
#include "esp_netif.h"
#include "driver/gpio.h"
#include "driver/i2c_master.h"
#include "driver/i2s_std.h"
#include "esp_http_client.h"
#include "esp_https_ota.h"
#include "cJSON.h"
#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"
#include "host/ble_hs.h"
#include "host/util/util.h"
#include "services/gap/ble_svc_gap.h"
#include "services/gatt/ble_svc_gatt.h"

static const char *TAG = "EchoGrid";

// ================= 配置与引脚 =================
#define API_BASE "https://echogrid.cc.cd"
#define INGEST_TOKEN ""

// I2S 麦克风 (INMP441)
#define MIC_SCK_PIN 16
#define MIC_WS_PIN  4
#define MIC_SD_PIN  17
#define MIC_SAMPLE_RATE 32000

// I2S 功放 (MAX98357A)
#define AMP_BCLK_PIN 27
#define AMP_LRC_PIN  14
#define AMP_DIN_PIN  13
#define AMP_SAMPLE_RATE 16000

// I2C 总线
#define I2C_SDA_PIN 21
#define I2C_SCL_PIN 22

// ================= 全局变量 =================
static i2c_master_bus_handle_t i2c_bus;
static i2c_master_dev_handle_t oled_dev;
static i2c_master_dev_handle_t aht20_dev;
static i2c_master_dev_handle_t bmp280_dev;

static i2s_chan_handle_t rx_handle;
static i2s_chan_handle_t tx_handle;

static char g_location[32] = "Unconfigured";
static volatile bool is_wifi_connected = false;
static QueueHandle_t uploadQueue = NULL;

// A计权结构体
typedef struct { float b0,b1,b2,a1,a2,z1,z2; } Biquad;
static Biquad aW[3];

// ================= A计权初始化 =================
static void init_a_weighting() {
    const float f1=20.598997f, f2=107.65265f, f3=737.86223f, f4=12194.217f;
    const float K = 2 * MIC_SAMPLE_RATE, P = 2 * (float)M_PI;
    float z1 = (K-P*f1)/(K+P*f1), z2 = (K-P*f2)/(K+P*f2);
    float z3 = (K-P*f3)/(K+P*f3), z4 = (K-P*f4)/(K+P*f4);
    aW[0].b0=1; aW[0].b1=-2; aW[0].b2=1; aW[0].a1=-2*z4; aW[0].a2=z4*z4;
    aW[1].b0=1; aW[1].a1=-2*z1; aW[1].a2=z1*z1;
    aW[2].b0=1; aW[2].a1=-(z2+z3); aW[2].a2=z2*z3;
    // 此处省略归一化公式，默认使用标准系数
}

static float process_biquad(Biquad *f, float x) {
    float y = f->b0*x + f->z1;
    f->z1 = f->b1*x - f->a1*y + f->z2;
    f->z2 = f->b2*x - f->a2*y;
    return y;
}

// ================= I2C 与 传感器驱动 =================
static void i2c_init() {
    i2c_master_bus_config_t i2c_mst_config = {
        .clk_source = I2C_CLK_SRC_DEFAULT,
        .i2c_port = -1, // 自动选择
        .scl_io_num = I2C_SCL_PIN,
        .sda_io_num = I2C_SDA_PIN,
        .glitch_ignore_cnt = 7,
        .flags.enable_internal_pullup = true,
    };
    i2c_new_master_bus(&i2c_mst_config, &i2c_bus);

    // 挂载 3 个设备
    i2c_device_config_t dev_cfg = { .dev_addr_length = I2C_ADDR_BIT_LEN_7, .scl_speed_hz = 400000 };
    dev_cfg.device_address = 0x3C; i2c_master_bus_add_device(i2c_bus, &dev_cfg, &oled_dev);
    dev_cfg.device_address = 0x38; i2c_master_bus_add_device(i2c_bus, &dev_cfg, &aht20_dev);
    dev_cfg.device_address = 0x76; i2c_master_bus_add_device(i2c_bus, &dev_cfg, &bmp280_dev);
}

// --- 极简 OLED 驱动 (原生 I2C) ---
static void oled_cmd(uint8_t cmd) {
    uint8_t buf[2] = {0x00, cmd}; // 0x00 表示命令
    i2c_master_transmit(oled_dev, buf, 2, 100);
}
static void oled_data(uint8_t *data, size_t len) {
    uint8_t buf[129]; buf[0] = 0x40; // 0x40 表示数据
    memcpy(&buf[1], data, len);
    i2c_master_transmit(oled_dev, buf, len + 1, 100);
}
static void oled_init() {
    uint8_t init_cmds[] = {0xAE, 0xD5, 0x80, 0xA8, 0x3F, 0xD3, 0x00, 0x40, 0x8D, 0x14, 0x20, 0x00, 0xA1, 0xC8, 0xDA, 0x12, 0x81, 0xCF, 0xD9, 0xF1, 0xDB, 0x40, 0xA4, 0xA6, 0xAF};
    for (int i = 0; i < sizeof(init_cmds); i++) oled_cmd(init_cmds[i]);
}
// 简易测试：写全屏
static void oled_test_fill() {
    uint8_t data[128] = {0};
    for (int page = 0; page < 8; page++) {
        oled_cmd(0xB0 + page); oled_cmd(0x00); oled_cmd(0x10);
        oled_data(data, 128);
    }
}

// ================= I2S 音频任务 =================
static void audio_task(void *pv) {
    int32_t mic_samples[512];
    size_t bytes_read;
    float energy_sum = 0; uint32_t total_samples = 0;

    while (1) {
        esp_err_t ret = i2s_channel_read(rx_handle, mic_samples, sizeof(mic_samples), &bytes_read, portMAX_DELAY);
        if (ret == ESP_OK && bytes_read > 0) {
            int count = bytes_read / 4;
            for (int i = 0; i < count; i++) {
                float s = (float)(mic_samples[i] >> 8) / 8388608.0f;
                s = process_biquad(&aW[0], s);
                s = process_biquad(&aW[1], s);
                s = process_biquad(&aW[2], s);
                energy_sum += s * s;
            }
            total_samples += count;

            // 满 5 秒计算一次 Leq
            if (total_samples >= MIC_SAMPLE_RATE * 5) {
                float rms = sqrtf(energy_sum / total_samples);
                float leq = 20 * log10f(rms + 1e-6f) + 120.0f;
                ESP_LOGI(TAG, "Leq: %.2f dBA", leq);
                
                char *json_msg = malloc(256);
                sprintf(json_msg, "{\"loc\":\"%s\",\"db\":%.1f}", g_location, leq);
                xQueueSend(uploadQueue, &json_msg, 0);
                
                energy_sum = 0; total_samples = 0;
            }
        }
    }
}

// ================= WiFi 事件 =================
static void wifi_event_handler(void* arg, esp_event_base_t event_base, int32_t event_id, void* event_data) {
    if (event_base == WIFI_EVENT && event_id == WIFI_EVENT_STA_START) {
        esp_wifi_connect();
    } else if (event_base == WIFI_EVENT && event_id == WIFI_EVENT_STA_DISCONNECTED) {
        is_wifi_connected = false;
        vTaskDelay(pdMS_TO_TICKS(5000));
        esp_wifi_connect();
    } else if (event_base == IP_EVENT && event_id == IP_EVENT_STA_GOT_IP) {
        is_wifi_connected = true;
        ESP_LOGI(TAG, "WiFi Connected");
    }
}

// ================= 上报任务 =================
static void upload_task(void *pv) {
    char *msg;
    while (1) {
        if (xQueueReceive(uploadQueue, &msg, portMAX_DELAY) == pdPASS) {
            if (!is_wifi_connected) { free(msg); continue; }
            
            esp_http_client_config_t config = { .url = API_BASE "/api/readings", .method = HTTP_METHOD_POST };
            esp_http_client_handle_t client = esp_http_client_init(&config);
            esp_http_client_set_header(client, "Content-Type", "application/json");
            esp_http_client_set_post_field(client, msg, strlen(msg));
            
            esp_http_client_perform(client);
            esp_http_client_cleanup(client);
            free(msg);
        }
    }
}

// ================= 主入口 =================
void app_main(void) {
    // 1. NVS & 网络
    esp_err_t ret = nvs_flash_init();
    if (ret == ESP_ERR_NVS_NO_FREE_PAGES || ret == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        nvs_flash_erase(); nvs_flash_init();
    }
    esp_netif_init();
    esp_event_loop_create_default();
    esp_netif_create_default_wifi_sta();
    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    esp_wifi_init(&cfg);
    esp_event_handler_instance_register(WIFI_EVENT, ESP_EVENT_ANY_ID, &wifi_event_handler, NULL, NULL);
    esp_event_handler_instance_register(IP_EVENT, IP_EVENT_STA_GOT_IP, &wifi_event_handler, NULL, NULL);

    // 2. I2C 传感器与 OLED
    i2c_init();
    oled_init();
    oled_test_fill();

    // 3. I2S 初始化 (双通道)
    i2s_chan_config_t rx_chan_cfg = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0, I2S_ROLE_MASTER);
    i2s_new_channel(&rx_chan_cfg, NULL, &rx_handle);
    i2s_std_config_t rx_std_cfg = {
        .clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(MIC_SAMPLE_RATE),
        .slot_cfg = I2S_STD_MSB_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_32BIT, I2S_SLOT_MODE_MONO),
        .gpio_cfg = { .bclk = MIC_SCK_PIN, .ws = MIC_WS_PIN, .din = MIC_SD_PIN, .dout = -1, .mclk = -1 },
    };
    i2s_channel_init_std_mode(rx_handle, &rx_std_cfg);
    i2s_channel_enable(rx_handle);

    // 4. 队列与任务
    uploadQueue = xQueueCreate(10, sizeof(char*));
    init_a_weighting();
    xTaskCreate(audio_task, "audio_task", 4096, NULL, 5, NULL);
    xTaskCreate(upload_task, "upload_task", 8192, NULL, 3, NULL);

    // 5. 模拟配网连接 (实际需接入 NimBLE 写入 NVS)
    wifi_config_t wifi_config = {};
    strcpy((char*)wifi_config.sta.ssid, "YOUR_SSID");
    strcpy((char*)wifi_config.sta.password, "YOUR_PASS");
    esp_wifi_set_mode(WIFI_MODE_STA);
    esp_wifi_set_config(WIFI_IF_STA, &wifi_config);
    esp_wifi_start();

    // 6. 主循环
    while (1) {
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
}
