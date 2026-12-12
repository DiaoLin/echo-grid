#include "app_config.h"
#include "app_state.h"
#include "api.h"
#include "audio.h"
#include "config_store.h"
#include "display.h"
#include "ota.h"
#include "provision.h"
#include "sensors.h"
#include "wifi.h"

#include <stdio.h>
#include <string.h>

#include "driver/i2c_master.h"
#include "esp_err.h"
#include "esp_log.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nvs_flash.h"

static const char *TAG = "main";
static bool s_registered;
static bool s_tasks_started;

static void update_time_state(void)
{
    char time_text[8];
    wifi_time_string(time_text, sizeof(time_text));
    app_state_lock();
    snprintf(g_app_state.time_text, sizeof(g_app_state.time_text), "%s", time_text);
    g_app_state.time_valid = strcmp(time_text, "--:--") != 0;
    g_app_state.wifi_connected = wifi_is_connected();
    snprintf(g_app_state.hostname, sizeof(g_app_state.hostname), "%s", g_cfg.hostname);
    snprintf(g_app_state.location, sizeof(g_app_state.location), "%s", g_cfg.location);
    app_state_unlock();
}

static void ui_task(void *arg)
{
    (void)arg;
    bool last_provisioning = false;
    bool last_ble_connected = false;

    while (true) {
        update_time_state();

        if (provision_is_active()) {
            bool connected = provision_is_connected();
            if (!last_provisioning || connected != last_ble_connected) {
                display_provision(provision_qr_url(), connected);
                last_provisioning = true;
                last_ble_connected = connected;
            }
        } else {
            app_state_t snapshot = app_state_snapshot();
            display_main(&snapshot);
            last_provisioning = false;
            last_ble_connected = false;
        }

        vTaskDelay(pdMS_TO_TICKS(1000));
    }
}

static void audio_task(void *arg)
{
    (void)arg;
    while (true) {
        float db = 0.0f;
        esp_err_t err = audio_read_leq(&db, LEQ_WINDOW_MS);
        if (err == ESP_OK) {
            app_state_lock();
            g_app_state.db = db;
            app_state_unlock();
        } else {
            ESP_LOGW(TAG, "读取分贝失败：%s", esp_err_to_name(err));
        }
    }
}

static void sensor_task(void *arg)
{
    (void)arg;
    while (true) {
        float temperature = 0.0f;
        float humidity = 0.0f;
        float pressure = 0.0f;
        esp_err_t err = sensors_read(&temperature, &humidity, &pressure);
        app_state_lock();
        g_app_state.sensors_ok = (err == ESP_OK);
        if (err == ESP_OK) {
            g_app_state.temperature = temperature;
            g_app_state.humidity = humidity;
            g_app_state.pressure = pressure;
        }
        app_state_unlock();

        if (err != ESP_OK) {
            ESP_LOGW(TAG, "传感器读取失败：%s", esp_err_to_name(err));
        }
        vTaskDelay(pdMS_TO_TICKS(SENSOR_PERIOD_MS));
    }
}

static void handle_heartbeat_result(const api_heartbeat_result_t *result)
{
    if (result->has_ota && result->ota_url[0]) {
        if (result->ota_version[0]
            && strcmp(result->ota_version, ECHOGRID_FW_VERSION) == 0) {
            ESP_LOGD(TAG, "后台 OTA 版本与当前版本相同，跳过");
        } else {
            ESP_LOGI(TAG, "后台下发 OTA %s：%s", result->ota_version, result->ota_url);
            esp_err_t err = ota_start(result->ota_url);
            if (err != ESP_OK) {
                ESP_LOGE(TAG, "OTA 未完成：%s", esp_err_to_name(err));
            }
        }
    }

    if (result->has_command) {
        bool ok = false;
        if (strcmp(result->command_type, "speak") == 0 && result->command_text[0]) {
            ESP_LOGI(TAG, "执行语音指令 #%ld", result->command_id);
            esp_err_t err = audio_play_tts(
                result->command_text,
                result->command_voice[0] ? result->command_voice : NULL);
            ok = (err == ESP_OK);
        }
        api_ack_command(result->command_id, ok,
                        ok ? "played" : "failed to play");
    }
}

static void network_task(void *arg)
{
    (void)arg;
    int64_t last_reading = 0;
    int64_t last_heartbeat = 0;
    int64_t last_register = 0;
    int64_t last_reconnect = 0;
    int64_t last_db_alert = 0;

    while (true) {
        int64_t now = esp_timer_get_time();

        if (!wifi_is_connected()) {
            if (now - last_reconnect > 5LL * 1000 * 1000) {
                last_reconnect = now;
                wifi_reconnect();
            }
            vTaskDelay(pdMS_TO_TICKS(1000));
            continue;
        }

        if (!s_registered && wifi_time_valid()
            && now - last_register > 15LL * 1000 * 1000) {
            last_register = now;
            s_registered = (api_register_device() == ESP_OK);
            if (!s_registered) {
                ESP_LOGW(TAG, "设备注册失败，稍后重试");
            }
        }

        app_state_t snapshot = app_state_snapshot();
        if (snapshot.db > DB_ALERT_THRESHOLD
            && !provision_is_active()
            && (last_db_alert == 0
                || now - last_db_alert > (int64_t)DB_ALERT_COOLDOWN_MS * 1000)) {
            last_db_alert = now;
            ESP_LOGW(TAG, "分贝超过阈值 %.1f dB，播放语音提示", snapshot.db);
            char alert_text[96];
            snprintf(alert_text, sizeof(alert_text),
                     "警告，当前环境噪声为%.0f分贝，已超过%.0f分贝，请注意。",
                     snapshot.db, (double)DB_ALERT_THRESHOLD);
            esp_err_t tts_err = audio_play_tts(alert_text, NULL);
            if (tts_err != ESP_OK) {
                ESP_LOGW(TAG, "噪声告警 TTS 失败：%s", esp_err_to_name(tts_err));
            }
        }

        if (now - last_reading > (int64_t)READING_PERIOD_MS * 1000) {
            last_reading = now;
            if (snapshot.db > 0.1f) {
                api_send_reading(snapshot.db, snapshot.sensors_ok,
                                 snapshot.temperature, snapshot.humidity,
                                 snapshot.pressure);
            }
        }

        if (now - last_heartbeat > (int64_t)HEARTBEAT_PERIOD_MS * 1000) {
            last_heartbeat = now;
            api_heartbeat_result_t result;
            if (api_heartbeat(&result) == ESP_OK) {
                handle_heartbeat_result(&result);
            }
        }

        vTaskDelay(pdMS_TO_TICKS(1000));
    }
}

static void start_runtime_tasks(void)
{
    if (s_tasks_started) return;
    s_tasks_started = true;

    xTaskCreate(audio_task, "audio", 4096, NULL, 4, NULL);
    xTaskCreate(sensor_task, "sensor", 4096, NULL, 3, NULL);
    xTaskCreate(network_task, "network", 24576, NULL, 5, NULL);
}

extern "C" void app_main(void)
{
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        err = nvs_flash_init();
    }
    ESP_ERROR_CHECK(err);

    app_state_init();
    config_store_load(&g_cfg);

    i2c_master_bus_handle_t bus = NULL;
    sensors_init(&bus);
    if (bus) {
        display_init(bus);
        display_message("EchoGrid", "启动中...");
    } else {
        ESP_LOGE(TAG, "I2C 总线不可用，OLED 与传感器无法工作");
    }

    audio_init();
    wifi_init();
    api_init();

    app_state_lock();
    snprintf(g_app_state.hostname, sizeof(g_app_state.hostname), "%s", g_cfg.hostname);
    snprintf(g_app_state.location, sizeof(g_app_state.location), "%s", g_cfg.location);
    g_app_state.sensors_ok = sensors_ready();
    app_state_unlock();

    xTaskCreate(ui_task, "ui", 4096, NULL, 2, NULL);

    if (g_cfg.ssid[0]) {
        char message[64];
        snprintf(message, sizeof(message), "%s", g_cfg.ssid);
        display_message("连接 WiFi", message);
        ESP_LOGI(TAG, "连接 WiFi：%s", g_cfg.ssid);

        err = wifi_connect(g_cfg.ssid, g_cfg.pass, g_cfg.hostname,
                           WIFI_CONNECT_TIMEOUT_MS);
        if (err == ESP_OK) {
            wifi_start_sntp();
            wifi_wait_time(5000);
            s_registered = (api_register_device() == ESP_OK);
            start_runtime_tasks();

            while (true) {
                provision_tick();
                vTaskDelay(pdMS_TO_TICKS(1000));
            }
        }

        ESP_LOGW(TAG, "WiFi 连接失败：%s，进入蓝牙配网", esp_err_to_name(err));
        display_message("WiFi 失败", "进入配网模式");
        vTaskDelay(pdMS_TO_TICKS(1000));
    }

    err = provision_start();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "启动配网失败：%s", esp_err_to_name(err));
        display_message("配网失败", "请重启设备");
    }

    while (true) {
        provision_tick();
        vTaskDelay(pdMS_TO_TICKS(500));
    }
}
