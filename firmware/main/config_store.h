#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"

typedef struct {
    char ssid[33];
    char pass[65];
    char hostname[257];
    char mac[18];
    char point_id[33];
    char location[513];
    char device_id[18];
} app_config_t;

extern app_config_t g_cfg;

void config_store_defaults(app_config_t *cfg);
esp_err_t config_store_load(app_config_t *cfg);
esp_err_t config_store_save_wifi(const app_config_t *cfg);
esp_err_t config_store_save_runtime(const app_config_t *cfg);
esp_err_t config_store_save_location(const app_config_t *cfg);

void config_mac_to_string(const uint8_t mac[6], char out[18]);
// 清空 NVS（远程删除设备后使用），重启后进入配网模式。
esp_err_t config_store_erase(void);
void config_derive_point_id(const char *hostname, char out[33]);
