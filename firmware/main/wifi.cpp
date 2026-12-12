#include "wifi.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_sntp.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"
#include "freertos/task.h"

static const char *TAG = "wifi";
static EventGroupHandle_t s_events;
static esp_netif_t *s_netif;
static bool s_connected;
static volatile int s_last_reason;
static char s_ip[46] = {0};

#define WIFI_CONNECTED_BIT BIT0
#define WIFI_FAIL_BIT BIT1

static void wifi_event_handler(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    (void)arg;
    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
        wifi_event_sta_disconnected_t *event = (wifi_event_sta_disconnected_t *)data;
        s_connected = false;
        s_last_reason = event ? event->reason : 0;
        xEventGroupClearBits(s_events, WIFI_CONNECTED_BIT);
        xEventGroupSetBits(s_events, WIFI_FAIL_BIT);
        ESP_LOGW(TAG, "WiFi 断开，reason=%d", s_last_reason);
    } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        ip_event_got_ip_t *event = (ip_event_got_ip_t *)data;
        snprintf(s_ip, sizeof(s_ip), IPSTR, IP2STR(&event->ip_info.ip));
        s_connected = true;
        xEventGroupClearBits(s_events, WIFI_FAIL_BIT);
        xEventGroupSetBits(s_events, WIFI_CONNECTED_BIT);
        ESP_LOGI(TAG, "WiFi 已连接，IP：%s", s_ip);
    }
}

esp_err_t wifi_init(void)
{
    if (s_events) return ESP_OK;

    s_events = xEventGroupCreate();
    if (!s_events) return ESP_ERR_NO_MEM;

    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    s_netif = esp_netif_create_default_wifi_sta();
    if (!s_netif) return ESP_FAIL;

    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&cfg));
    ESP_ERROR_CHECK(esp_event_handler_instance_register(
        WIFI_EVENT, ESP_EVENT_ANY_ID, wifi_event_handler, NULL, NULL));
    ESP_ERROR_CHECK(esp_event_handler_instance_register(
        IP_EVENT, IP_EVENT_STA_GOT_IP, wifi_event_handler, NULL, NULL));
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
    ESP_ERROR_CHECK(esp_wifi_start());
    return ESP_OK;
}

esp_err_t wifi_connect(const char *ssid, const char *pass, const char *hostname, int timeout_ms)
{
    if (!ssid || !ssid[0]) return ESP_ERR_INVALID_ARG;
    if (!s_events) return ESP_ERR_INVALID_STATE;

    if (hostname && hostname[0]) {
        esp_netif_set_hostname(s_netif, hostname);
    }

    wifi_config_t config = {0};
    size_t ssid_len = strlen(ssid);
    const char *password = pass ? pass : "";
    size_t pass_len = strlen(password);
    // ESP-IDF 的 SSID 可以正好 32 字节、WPA PSK 可以正好 64 字节，
    // 不能用 snprintf（会少复制最后一个字节）。
    if (ssid_len > sizeof(config.sta.ssid)
        || pass_len > sizeof(config.sta.password)) {
        return ESP_ERR_INVALID_ARG;
    }
    memcpy(config.sta.ssid, ssid, ssid_len);
    memcpy(config.sta.password, password, pass_len);
    config.sta.threshold.authmode = WIFI_AUTH_OPEN;
    config.sta.pmf_cfg.capable = true;
    config.sta.pmf_cfg.required = false;

    // 上一次连接可能还在后台重试，先断开再写入新配置，避免 esp_wifi_connect 返回忙。
    esp_wifi_disconnect();
    vTaskDelay(pdMS_TO_TICKS(100));
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_STA, &config));
    xEventGroupClearBits(s_events, WIFI_CONNECTED_BIT | WIFI_FAIL_BIT);
    s_connected = false;
    s_last_reason = 0;

    esp_err_t err = esp_wifi_connect();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "启动 WiFi 连接失败：%s", esp_err_to_name(err));
        return err;
    }

    EventBits_t bits = xEventGroupWaitBits(
        s_events, WIFI_CONNECTED_BIT | WIFI_FAIL_BIT, pdFALSE, pdFALSE,
        pdMS_TO_TICKS(timeout_ms));

    if (bits & WIFI_CONNECTED_BIT) return ESP_OK;
    if (bits & WIFI_FAIL_BIT) return ESP_FAIL;
    return ESP_ERR_TIMEOUT;
}

esp_err_t wifi_reconnect(void)
{
    if (s_connected) return ESP_OK;
    return esp_wifi_connect();
}

bool wifi_is_connected(void)
{
    return s_connected;
}

esp_err_t wifi_get_ip(char *out, size_t out_len)
{
    if (!out || out_len == 0) return ESP_ERR_INVALID_ARG;
    if (!s_connected) {
        out[0] = '\0';
        return ESP_ERR_INVALID_STATE;
    }
    snprintf(out, out_len, "%s", s_ip);
    return ESP_OK;
}

int wifi_get_rssi(void)
{
    wifi_ap_record_t ap = {0};
    if (esp_wifi_sta_get_ap_info(&ap) == ESP_OK) return ap.rssi;
    return -127;
}

int wifi_last_disconnect_reason(void)
{
    return s_last_reason;
}

void wifi_start_sntp(void)
{
    static bool started;
    if (started) return;
    started = true;

    setenv("TZ", "CST-8", 1);
    tzset();
    esp_sntp_setoperatingmode(SNTP_OPMODE_POLL);
    esp_sntp_setservername(0, "pool.ntp.org");
    esp_sntp_setservername(1, "ntp.aliyun.com");
    esp_sntp_init();
}

bool wifi_time_valid(void)
{
    // 2024-01-01；TLS 证书校验需要正确的系统时间，未同步前不要发起 HTTPS。
    return time(NULL) >= 1704067200;
}

void wifi_wait_time(int timeout_ms)
{
    int waited = 0;
    while (!wifi_time_valid() && waited < timeout_ms) {
        vTaskDelay(pdMS_TO_TICKS(500));
        waited += 500;
    }
}

void wifi_time_string(char *out, size_t out_len)
{
    if (!out || out_len == 0) return;
    time_t now = time(NULL);
    struct tm tm_now;
    localtime_r(&now, &tm_now);
    if (tm_now.tm_year + 1900 < 2024) {
        snprintf(out, out_len, "--:--");
        return;
    }
    strftime(out, out_len, "%H:%M", &tm_now);
}

void wifi_time_iso8601(char *out, size_t out_len)
{
    if (!out || out_len == 0) return;
    time_t now = time(NULL);
    struct tm tm_now;
    gmtime_r(&now, &tm_now);
    strftime(out, out_len, "%Y-%m-%dT%H:%M:%SZ", &tm_now);
}

void wifi_get_sta_mac(uint8_t mac[6])
{
    esp_wifi_get_mac(WIFI_IF_STA, mac);
}
