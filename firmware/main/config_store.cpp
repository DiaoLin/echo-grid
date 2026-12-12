#include "config_store.h"
#include "app_config.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>

#include "esp_log.h"
#include "esp_mac.h"
#include "esp_system.h"
#include "nvs.h"
#include "nvs_flash.h"

static const char *TAG = "config";
static const char *NVS_NAMESPACE = "echogrid";

app_config_t g_cfg;

static void copy_str(char *dst, size_t dst_len, const char *src)
{
    if (dst_len == 0) return;
    if (!src) {
        dst[0] = '\0';
        return;
    }
    snprintf(dst, dst_len, "%s", src);
}

void config_mac_to_string(const uint8_t mac[6], char out[18])
{
    snprintf(out, 18, "%02X:%02X:%02X:%02X:%02X:%02X",
             mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
}

void config_derive_point_id(const char *hostname, char out[33])
{
    size_t j = 0;
    if (hostname) {
        for (size_t i = 0; hostname[i] && j < 32; ++i) {
            unsigned char c = (unsigned char)hostname[i];
            if (isalnum(c) || c == '_' || c == '-') {
                out[j++] = (char)c;
            } else if (c == ' ' || c == '.') {
                out[j++] = '-';
            }
        }
    }
    if (j == 0) {
        uint8_t mac[6] = {0};
        esp_read_mac(mac, ESP_MAC_WIFI_STA);
        snprintf(out, 33, "EG-%02X%02X", mac[4], mac[5]);
    } else {
        out[j] = '\0';
    }
}

void config_store_defaults(app_config_t *cfg)
{
    memset(cfg, 0, sizeof(*cfg));
    uint8_t mac[6] = {0};
    esp_read_mac(mac, ESP_MAC_WIFI_STA);
    config_mac_to_string(mac, cfg->mac);
    copy_str(cfg->device_id, sizeof(cfg->device_id), cfg->mac);
    snprintf(cfg->hostname, sizeof(cfg->hostname), "echogrid-%02x%02x", mac[4], mac[5]);
    config_derive_point_id(cfg->hostname, cfg->point_id);
    copy_str(cfg->location, sizeof(cfg->location), "未设置");
}

static void read_str(nvs_handle_t handle, const char *key, char *dst, size_t dst_len)
{
    size_t required = dst_len;
    esp_err_t err = nvs_get_str(handle, key, dst, &required);
    if (err != ESP_OK && err != ESP_ERR_NVS_NOT_FOUND) {
        ESP_LOGW(TAG, "读取 NVS %s 失败：%s", key, esp_err_to_name(err));
    }
}

esp_err_t config_store_load(app_config_t *cfg)
{
    config_store_defaults(cfg);

    nvs_handle_t handle;
    esp_err_t err = nvs_open(NVS_NAMESPACE, NVS_READONLY, &handle);
    if (err == ESP_ERR_NVS_NOT_FOUND) {
        return ESP_OK;
    }
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "打开 NVS 失败：%s", esp_err_to_name(err));
        return err;
    }

    read_str(handle, "ssid", cfg->ssid, sizeof(cfg->ssid));
    read_str(handle, "pass", cfg->pass, sizeof(cfg->pass));
    read_str(handle, "hostname", cfg->hostname, sizeof(cfg->hostname));
    read_str(handle, "mac", cfg->mac, sizeof(cfg->mac));
    read_str(handle, "point_id", cfg->point_id, sizeof(cfg->point_id));
    read_str(handle, "location", cfg->location, sizeof(cfg->location));
    read_str(handle, "device_id", cfg->device_id, sizeof(cfg->device_id));
    nvs_close(handle);

    if (cfg->hostname[0] == '\0') {
        if (strlen(cfg->mac) >= 17) {
            snprintf(cfg->hostname, sizeof(cfg->hostname), "echogrid-%c%c%c%c",
                     cfg->mac[12], cfg->mac[13], cfg->mac[15], cfg->mac[16]);
        } else {
            copy_str(cfg->hostname, sizeof(cfg->hostname), "echogrid-0000");
        }
    }
    if (cfg->device_id[0] == '\0') {
        copy_str(cfg->device_id, sizeof(cfg->device_id), cfg->mac);
    }
    if (cfg->point_id[0] == '\0') {
        config_derive_point_id(cfg->hostname, cfg->point_id);
    }
    if (cfg->location[0] == '\0') {
        copy_str(cfg->location, sizeof(cfg->location), "未设置");
    }
    return ESP_OK;
}

static esp_err_t save_keys(const app_config_t *cfg, bool include_wifi)
{
    nvs_handle_t handle;
    esp_err_t err = nvs_open(NVS_NAMESPACE, NVS_READWRITE, &handle);
    if (err != ESP_OK) return err;

    if (include_wifi) {
        err = nvs_set_str(handle, "ssid", cfg->ssid);
        if (err == ESP_OK) err = nvs_set_str(handle, "pass", cfg->pass);
    }
    if (err == ESP_OK) err = nvs_set_str(handle, "hostname", cfg->hostname);
    if (err == ESP_OK) err = nvs_set_str(handle, "mac", cfg->mac);
    if (err == ESP_OK) err = nvs_set_str(handle, "point_id", cfg->point_id);
    if (err == ESP_OK) err = nvs_set_str(handle, "location", cfg->location);
    if (err == ESP_OK) err = nvs_set_str(handle, "device_id", cfg->device_id);
    if (err == ESP_OK) err = nvs_commit(handle);
    nvs_close(handle);

    if (err != ESP_OK) {
        ESP_LOGE(TAG, "写入 NVS 失败：%s", esp_err_to_name(err));
    }
    return err;
}

esp_err_t config_store_save_wifi(const app_config_t *cfg)
{
    return save_keys(cfg, true);
}

esp_err_t config_store_save_runtime(const app_config_t *cfg)
{
    return save_keys(cfg, false);
}

esp_err_t config_store_save_location(const app_config_t *cfg)
{
    return save_keys(cfg, false);
}

esp_err_t config_store_erase(void)
{
    // 整个 NVS 分区擦除：WiFi、设备标识、后台配置全部清空，
    // 下次启动无 SSID 即进入蓝牙配网。
    esp_err_t err = nvs_flash_erase();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "擦除 NVS 失败：%s", esp_err_to_name(err));
    } else {
        ESP_LOGW(TAG, "NVS 已擦除，重启后进入配网模式");
    }
    return err;
}
