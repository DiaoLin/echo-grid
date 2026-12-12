#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"

esp_err_t wifi_init(void);
esp_err_t wifi_connect(const char *ssid, const char *pass, const char *hostname, int timeout_ms);
esp_err_t wifi_reconnect(void);
// 设置 STA 网卡 MAC（"AA:BB:CC:DD:EE:FF"）。需在 wifi_init 之后、连接之前调用。
esp_err_t wifi_set_sta_mac(const char *mac_str);
bool wifi_is_connected(void);
esp_err_t wifi_get_ip(char *out, size_t out_len);
int wifi_get_rssi(void);
int wifi_last_disconnect_reason(void);
void wifi_start_sntp(void);
bool wifi_time_valid(void);
void wifi_wait_time(int timeout_ms);
// 备用时间同步：从任意 HTTP(S) 服务的 Date 响应头取时间（NTP 被防火墙拦截时使用）。
bool wifi_sync_time_http(const char *url);
void wifi_time_string(char *out, size_t out_len);
void wifi_time_iso8601(char *out, size_t out_len);
void wifi_get_sta_mac(uint8_t mac[6]);
