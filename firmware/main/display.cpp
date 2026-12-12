#include "display.h"
#include "app_config.h"

#include <stdio.h>
#include <string.h>

#include "driver/i2c_master.h"
#include "esp_log.h"
#include "qrcode.h"
#include "esp_rom_sys.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "u8g2.h"

// 14px 文泉驿点阵字体：中文 14px，英文约 7px。
// 字体为子集（ui_font.cpp，由 firmware/tools/make_font_subset.py 生成），
// 只包含界面实际用到的字形，约 6.7KB。
extern const uint8_t u8g2_font_wqy14_t_ui[];

#ifndef ECHOGRID_UI_FONT
#define ECHOGRID_UI_FONT u8g2_font_wqy14_t_ui
#endif

static const char *TAG = "display";
static u8g2_t s_u8g2;
static i2c_master_dev_handle_t s_oled;
static SemaphoreHandle_t s_lock;
static uint8_t s_i2c_buf[260];
static size_t s_i2c_len;

// 状态覆盖层（WiFi 连接中、注册设备中……）：显示期间主界面暂停刷新。
static bool s_status_active;
static char s_status_line1[32];
static char s_status_line2[32];

// 主界面四行：14px 字体 + 4/2/2px 行距，总高 64px。
#define ROW1_BASELINE 12
#define ROW2_BASELINE 30
#define ROW3_BASELINE 46
#define ROW4_BASELINE 62

static uint8_t byte_cb(u8x8_t *u8x8, uint8_t msg, uint8_t arg_int, void *arg_ptr)
{
    (void)u8x8;
    switch (msg) {
    case U8X8_MSG_BYTE_INIT:
        return 1;
    case U8X8_MSG_BYTE_START_TRANSFER:
        s_i2c_len = 0;
        return 1;
    case U8X8_MSG_BYTE_SEND:
        if (s_i2c_len + arg_int > sizeof(s_i2c_buf)) return 0;
        memcpy(s_i2c_buf + s_i2c_len, arg_ptr, arg_int);
        s_i2c_len += arg_int;
        return 1;
    case U8X8_MSG_BYTE_END_TRANSFER:
        if (s_i2c_len > 0) {
            esp_err_t err = i2c_master_transmit(s_oled, s_i2c_buf, s_i2c_len, 100);
            if (err != ESP_OK) {
                ESP_LOGE(TAG, "OLED I2C 发送失败：%s", esp_err_to_name(err));
            }
        }
        s_i2c_len = 0;
        return 1;
    case U8X8_MSG_BYTE_SET_DC:
        return 1;
    default:
        return 1;
    }
}

static uint8_t gpio_delay_cb(u8x8_t *u8x8, uint8_t msg, uint8_t arg_int, void *arg_ptr)
{
    (void)u8x8;
    (void)arg_ptr;
    switch (msg) {
    case U8X8_MSG_DELAY_MILLI:
        vTaskDelay(pdMS_TO_TICKS(arg_int));
        return 1;
    case U8X8_MSG_DELAY_10MICRO:
        esp_rom_delay_us(arg_int * 10);
        return 1;
    case U8X8_MSG_DELAY_100NANO:
        esp_rom_delay_us(1);
        return 1;
    case U8X8_MSG_GPIO_AND_DELAY_INIT:
    case U8X8_MSG_GPIO_RESET:
        return 1;
    default:
        return 1;
    }
}

esp_err_t display_init(i2c_master_bus_handle_t bus)
{
    if (!bus) return ESP_ERR_INVALID_ARG;

    i2c_device_config_t dev_cfg = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address = OLED_I2C_ADDR,
        .scl_speed_hz = 400000,
    };
    esp_err_t err = i2c_master_bus_add_device(bus, &dev_cfg, &s_oled);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "添加 OLED I2C 设备失败：%s", esp_err_to_name(err));
        return err;
    }

    if (!s_lock) s_lock = xSemaphoreCreateMutex();
    u8g2_Setup_ssd1306_i2c_128x64_noname_f(
        &s_u8g2, U8G2_R0, byte_cb, gpio_delay_cb);
    u8g2_InitDisplay(&s_u8g2);
    u8g2_SetPowerSave(&s_u8g2, 0);
    u8g2_ClearBuffer(&s_u8g2);
    u8g2_SetFont(&s_u8g2, ECHOGRID_UI_FONT);
    u8g2_SendBuffer(&s_u8g2);

    ESP_LOGI(TAG, "SSD1306 128x64 初始化完成");
    return ESP_OK;
}

static void lock(void)
{
    if (s_lock) xSemaphoreTake(s_lock, portMAX_DELAY);
}

static void unlock(void)
{
    if (s_lock) xSemaphoreGive(s_lock);
}

static void draw_right(int right, int y, const char *text)
{
    int width = u8g2_GetUTF8Width(&s_u8g2, text);
    u8g2_DrawUTF8(&s_u8g2, right - width, y, text);
}

static void ellipsize(char *out, size_t out_len, const char *src, int max_width)
{
    if (!out || out_len == 0) return;
    snprintf(out, out_len, "%s", src ? src : "");
    if (u8g2_GetUTF8Width(&s_u8g2, out) <= max_width) return;

    size_t len = strlen(out);
    while (len > 0) {
        len--;
        while (len > 0 && ((unsigned char)out[len] & 0xC0) == 0x80) len--;
        out[len] = '\0';

        char tmp[257];
        size_t n = strlen(out);
        if (n > sizeof(tmp) - 3) n = sizeof(tmp) - 3;
        memcpy(tmp, out, n);
        memcpy(tmp + n, "..", 3);
        if (u8g2_GetUTF8Width(&s_u8g2, tmp) <= max_width) {
            snprintf(out, out_len, "%s", tmp);
            return;
        }
    }
    out[0] = '\0';
}

static void draw_wifi_icon(int x, int y, bool connected, int rssi)
{
    // 14x14 图标：底部圆点 + 圆弧（45°~135°，开口向上），弧数随信号强度变化。
    int cx = x + 7;
    int cy = y + 11;
    u8g2_DrawDisc(&s_u8g2, cx, cy, 1, U8G2_DRAW_ALL);

    if (!connected) {
        u8g2_DrawArc(&s_u8g2, cx, cy, 8, 45, 135);
        u8g2_DrawLine(&s_u8g2, x + 1, y + 2, x + 12, y + 12);
        return;
    }

    // 中弱信号一层弧，强信号两层弧，极弱只剩圆点。
    if (rssi >= -80) {
        u8g2_DrawArc(&s_u8g2, cx, cy, 4, 45, 135);
        u8g2_DrawArc(&s_u8g2, cx, cy, 5, 45, 135);
    }
    if (rssi >= -60) {
        u8g2_DrawArc(&s_u8g2, cx, cy, 8, 45, 135);
        u8g2_DrawArc(&s_u8g2, cx, cy, 9, 45, 135);
    }
}

static void draw_main_locked(const app_state_t *s)
{
    char buf[64];

    u8g2_ClearBuffer(&s_u8g2);
    u8g2_SetFont(&s_u8g2, ECHOGRID_UI_FONT);

    // 第一行：hostname | 时间 | WiFi 图标（紧挨时间左侧 3px）
    char hostname[257];
    ellipsize(hostname, sizeof(hostname), s->hostname, 72);
    u8g2_DrawUTF8(&s_u8g2, 0, ROW1_BASELINE, hostname);
    const char *time_text = s->time_valid ? s->time_text : "--:--";
    int time_width = u8g2_GetUTF8Width(&s_u8g2, time_text);
    draw_right(128, ROW1_BASELINE, time_text);
    draw_wifi_icon(128 - time_width - 3 - 14, 0, s->wifi_connected, s->rssi);

    // 第二行：温湿度 | 25.0C/50%
    u8g2_DrawUTF8(&s_u8g2, 0, ROW2_BASELINE, "温湿度");
    if (s->sensors_ok) {
        snprintf(buf, sizeof(buf), "%.1fC/%.0f%%", s->temperature, s->humidity);
    } else {
        snprintf(buf, sizeof(buf), "--C/--%%");
    }
    draw_right(128, ROW2_BASELINE, buf);

    // 第三行：分贝 | 62.3dB
    u8g2_DrawUTF8(&s_u8g2, 0, ROW3_BASELINE, "分贝");
    if (s->db > 0.1f) {
        snprintf(buf, sizeof(buf), "%.1fdB", s->db);
    } else {
        snprintf(buf, sizeof(buf), "--dB");
    }
    draw_right(128, ROW3_BASELINE, buf);

    // 第四行：气压 | 1013hPa
    u8g2_DrawUTF8(&s_u8g2, 0, ROW4_BASELINE, "气压");
    if (s->sensors_ok && s->pressure > 1.0f) {
        snprintf(buf, sizeof(buf), "%.0fhPa", s->pressure);
    } else {
        snprintf(buf, sizeof(buf), "----hPa");
    }
    draw_right(128, ROW4_BASELINE, buf);

    u8g2_SendBuffer(&s_u8g2);
}

void display_main(const app_state_t *state)
{
    if (!state || !s_oled) return;
    lock();
    draw_main_locked(state);
    unlock();
}

typedef struct {
    int x;
    int y;
    int size;
} qr_ctx_t;

static void qr_display_cb(esp_qrcode_handle_t qrcode, void *user_data)
{
    qr_ctx_t *ctx = (qr_ctx_t *)user_data;
    int modules = esp_qrcode_get_size(qrcode);
    if (modules <= 0) return;

    const int quiet = 0;
    int inner = ctx->size - quiet * 2;
    int module = inner / modules;
    if (module < 1) module = 1;
    int pixels = module * modules;
    int ox = ctx->x + (ctx->size - pixels) / 2;
    int oy = ctx->y + (ctx->size - pixels) / 2;

    // 标准二维码：白色背景 + 黑色模块，兼容不支持反色二维码的扫描器。
    u8g2_SetDrawColor(&s_u8g2, 1);
    u8g2_DrawBox(&s_u8g2, ctx->x, ctx->y, ctx->size, ctx->size);
    u8g2_SetDrawColor(&s_u8g2, 0);

    for (int y = 0; y < modules; ++y) {
        for (int x = 0; x < modules; ++x) {
            if (esp_qrcode_get_module(qrcode, x, y)) {
                u8g2_DrawBox(&s_u8g2, ox + x * module, oy + y * module, module, module);
            }
        }
    }
    u8g2_SetDrawColor(&s_u8g2, 1);
}

static void draw_provision_locked(const char *qr_url, bool ble_connected)
{
    u8g2_ClearBuffer(&s_u8g2);
    u8g2_SetFont(&s_u8g2, ECHOGRID_UI_FONT);

    if (ble_connected) {
        // 蓝牙已连接：全屏提示在手机上继续。
        const char *lines[] = { "请在手机", "上继续完成", "配置" };
        int y = 18;
        for (size_t i = 0; i < sizeof(lines) / sizeof(lines[0]); ++i) {
            int width = u8g2_GetUTF8Width(&s_u8g2, lines[i]);
            u8g2_DrawUTF8(&s_u8g2, (128 - width) / 2, y, lines[i]);
            y += 20;
        }
    } else {
        // 左侧提示，右侧二维码。
        u8g2_DrawUTF8(&s_u8g2, 0, 14, "扫码配网");
        u8g2_DrawUTF8(&s_u8g2, 0, 30, "Chrome");
        u8g2_DrawUTF8(&s_u8g2, 0, 46, "/Edge");
        u8g2_DrawUTF8(&s_u8g2, 0, 62, "浏览器");

        if (qr_url && qr_url[0]) {
            qr_ctx_t ctx = { .x = 64, .y = 0, .size = 64 };
            esp_qrcode_config_t cfg = {
                .display_func_with_cb = qr_display_cb,
                .max_qrcode_version = 10,
                // 低纠错等级让同一内容用更少的模块，64px 屏幕上模块更大更易扫
                .qrcode_ecc_level = ESP_QRCODE_ECC_LOW,
                .user_data = &ctx,
            };
            esp_err_t err = esp_qrcode_generate(&cfg, qr_url);
            if (err != ESP_OK) {
                ESP_LOGE(TAG, "生成二维码失败：%s", esp_err_to_name(err));
            }
        }
    }

    u8g2_SendBuffer(&s_u8g2);
}

void display_provision(const char *qr_url, bool ble_connected)
{
    if (!s_oled) return;
    lock();
    draw_provision_locked(qr_url, ble_connected);
    unlock();
}

static void draw_message_locked(const char *line1, const char *line2)
{
    u8g2_ClearBuffer(&s_u8g2);
    u8g2_SetFont(&s_u8g2, ECHOGRID_UI_FONT);
    if (line1) u8g2_DrawUTF8(&s_u8g2, 0, 26, line1);
    if (line2) u8g2_DrawUTF8(&s_u8g2, 0, 46, line2);
    u8g2_SendBuffer(&s_u8g2);
}

void display_message(const char *line1, const char *line2)
{
    if (!s_oled) return;
    lock();
    draw_message_locked(line1, line2);
    unlock();
}

void display_status(const char *line1, const char *line2)
{
    if (!s_oled) return;
    lock();
    if (line1 && line1[0]) {
        snprintf(s_status_line1, sizeof(s_status_line1), "%s", line1);
        snprintf(s_status_line2, sizeof(s_status_line2), "%s", line2 ? line2 : "");
        s_status_active = true;
        draw_message_locked(s_status_line1, s_status_line2[0] ? s_status_line2 : NULL);
    } else {
        s_status_active = false;
    }
    unlock();
}

bool display_status_active(void)
{
    return s_status_active;
}
