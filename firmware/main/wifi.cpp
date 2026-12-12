#include "wifi.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/time.h>
#include <time.h>

#include "esp_event.h"
#include "esp_http_client.h"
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

// 有的校园网 DHCP 只下发 IPv6 DNS 或根本不下发 DNS，导致域名解析直接失败。
// 拿不到 IPv4 DNS 时补上公共 DNS 兜底。
static void ensure_dns(void)
{
    esp_netif_dns_info_t dns = {};
    if (esp_netif_get_dns_info(s_netif, ESP_NETIF_DNS_MAIN, &dns) == ESP_OK
        && dns.ip.u_addr.ip4.addr != 0) {
        ESP_LOGI(TAG, "DNS 主服务器：" IPSTR, IP2STR(&dns.ip.u_addr.ip4));
    } else {
        dns = {};
        dns.ip.type = ESP_IPADDR_TYPE_V4;
        dns.ip.u_addr.ip4.addr = ESP_IP4TOADDR(223, 5, 5, 5);
        esp_netif_set_dns_info(s_netif, ESP_NETIF_DNS_MAIN, &dns);
        ESP_LOGW(TAG, "DHCP 未提供 DNS，主 DNS 设为 223.5.5.5");
    }

    esp_netif_dns_info_t backup = {};
    if (esp_netif_get_dns_info(s_netif, ESP_NETIF_DNS_BACKUP, &backup) != ESP_OK
        || backup.ip.u_addr.ip4.addr == 0) {
        backup = {};
        backup.ip.type = ESP_IPADDR_TYPE_V4;
        backup.ip.u_addr.ip4.addr = ESP_IP4TOADDR(119, 29, 29, 29);
        esp_netif_set_dns_info(s_netif, ESP_NETIF_DNS_BACKUP, &backup);
    }
}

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
        ensure_dns();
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

esp_err_t wifi_set_sta_mac(const char *mac_str)
{
    if (!mac_str || strlen(mac_str) != 17) return ESP_ERR_INVALID_ARG;

    uint8_t mac[6];
    if (sscanf(mac_str, "%2hhx:%2hhx:%2hhx:%2hhx:%2hhx:%2hhx",
               &mac[0], &mac[1], &mac[2], &mac[3], &mac[4], &mac[5]) != 6) {
        return ESP_ERR_INVALID_ARG;
    }
    // 必须是单播地址，且不能全 0
    if ((mac[0] & 0x01) != 0) return ESP_ERR_INVALID_ARG;
    if ((mac[0] | mac[1] | mac[2] | mac[3] | mac[4] | mac[5]) == 0) {
        return ESP_ERR_INVALID_ARG;
    }

    esp_err_t err = esp_wifi_set_mac(WIFI_IF_STA, mac);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "设置 STA MAC 失败：%s", esp_err_to_name(err));
        return err;
    }
    ESP_LOGI(TAG, "STA MAC 已设置为 %s", mac_str);
    return ESP_OK;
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

// 解析 "Sat, 12 Dec 2026 15:39:29 GMT" 为 Unix 时间戳。
static bool parse_http_date(const char *date, time_t *out)
{
    char weekday[4] = {0};
    char month_name[4] = {0};
    int day = 0, year = 0, hour = 0, minute = 0, second = 0;
    if (!date || sscanf(date, "%3s, %d %3s %d %d:%d:%d",
                        weekday, &day, month_name, &year,
                        &hour, &minute, &second) != 7) {
        return false;
    }
    static const char *months[] = {
        "Jan", "Feb", "Mar", "Apr", "May", "Jun",
        "Jul", "Aug", "Sep", "Oct", "Nov", "Dec",
    };
    int month = -1;
    for (int i = 0; i < 12; ++i) {
        if (strcmp(month_name, months[i]) == 0) {
            month = i;
            break;
        }
    }
    if (month < 0 || day < 1 || day > 31 || year < 2024) return false;

    // 公历日期转 1970-01-01 起的天数（Howard Hinnant 算法，月份 1-12）。
    int month1 = month + 1;
    int y = year - (month1 <= 2);
    int era = (y >= 0 ? y : y - 399) / 400;
    unsigned yoe = (unsigned)(y - era * 400);
    unsigned doy = (unsigned)((153 * (month1 > 2 ? month1 - 3 : month1 + 9) + 2) / 5 + day - 1);
    unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    long days = (long)era * 146097 + (long)doe - 719468;

    *out = (time_t)days * 86400 + hour * 3600 + minute * 60 + second;
    return true;
}

bool wifi_sync_time_http(const char *url)
{
    if (!url || !url[0]) return false;

    esp_http_client_config_t cfg = {};
    cfg.url = url;
    cfg.timeout_ms = 5000;
    cfg.method = HTTP_METHOD_HEAD;
    cfg.disable_auto_redirect = true;   // 只要响应头里的 Date，重定向也无所谓

    esp_http_client_handle_t client = esp_http_client_init(&cfg);
    if (!client) return false;

    bool ok = false;
    if (esp_http_client_open(client, 0) == ESP_OK) {
        esp_http_client_fetch_headers(client);
        char *date = NULL;
        if (esp_http_client_get_header(client, "Date", &date) == ESP_OK && date) {
            time_t t = 0;
            if (parse_http_date(date, &t)) {
                struct timeval tv = {.tv_sec = t, .tv_usec = 0};
                settimeofday(&tv, NULL);
                ok = wifi_time_valid();
                ESP_LOGI(TAG, "已从 HTTP Date 同步时间：%s", ok ? "成功" : "无效");
            }
        }
    } else {
        ESP_LOGW(TAG, "HTTP 时间同步请求失败");
    }
    esp_http_client_close(client);
    esp_http_client_cleanup(client);
    return ok;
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
