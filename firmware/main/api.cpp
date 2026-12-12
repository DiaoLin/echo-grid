#include "api.h"
#include "app_config.h"
#include "config_store.h"
#include "wifi.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cJSON.h"
#include "esp_crt_bundle.h"
#include "esp_http_client.h"
#include "esp_log.h"
#include "esp_timer.h"

static const char *TAG = "api";
static char s_response[8192];
static size_t s_response_len;

static esp_err_t http_event_handler(esp_http_client_event_t *evt)
{
    if (evt->event_id == HTTP_EVENT_ON_DATA && evt->data && evt->data_len > 0) {
        size_t space = sizeof(s_response) - 1 - s_response_len;
        size_t copy = (size_t)evt->data_len < space ? (size_t)evt->data_len : space;
        if (copy > 0) {
            memcpy(s_response + s_response_len, evt->data, copy);
            s_response_len += copy;
            s_response[s_response_len] = '\0';
        }
    }
    return ESP_OK;
}

static esp_err_t http_json(const char *method, const char *path,
                           const char *body, int *status_out)
{
    char url[640];
    snprintf(url, sizeof(url), "%s%s", ECHOGRID_API_BASE, path);

    esp_http_client_config_t cfg = {};
    cfg.url = url;
    cfg.timeout_ms = 15000;
    cfg.crt_bundle_attach = esp_crt_bundle_attach;
    cfg.event_handler = http_event_handler;
    cfg.buffer_size = 4096;
    cfg.buffer_size_tx = 2048;
    esp_http_client_handle_t client = esp_http_client_init(&cfg);
    if (!client) return ESP_FAIL;

    if (strcmp(method, "GET") == 0) {
        esp_http_client_set_method(client, HTTP_METHOD_GET);
    } else {
        esp_http_client_set_method(client, HTTP_METHOD_POST);
        esp_http_client_set_header(client, "Content-Type", "application/json");
        esp_http_client_set_post_field(client, body ? body : "{}",
                                       body ? (int)strlen(body) : 2);
    }

    if (ECHOGRID_INGEST_TOKEN[0]) {
        esp_http_client_set_header(client, "X-API-Key", ECHOGRID_INGEST_TOKEN);
    }

    s_response_len = 0;
    s_response[0] = '\0';
    esp_err_t err = esp_http_client_perform(client);
    int status = esp_http_client_get_status_code(client);
    if (status_out) *status_out = status;
    esp_http_client_cleanup(client);

    if (err != ESP_OK) {
        ESP_LOGW(TAG, "%s %s 请求失败：%s", method, path, esp_err_to_name(err));
        return err;
    }
    if (status < 200 || status >= 300) {
        ESP_LOGW(TAG, "%s %s 返回 HTTP %d：%s", method, path, status, s_response);
        return ESP_FAIL;
    }
    return ESP_OK;
}

esp_err_t api_init(void)
{
    ESP_LOGI(TAG, "后端地址：%s", ECHOGRID_API_BASE);
    if (!ECHOGRID_INGEST_TOKEN[0]) {
        ESP_LOGW(TAG, "未配置 INGEST_TOKEN；如果后端启用令牌，设备注册会被拒绝");
    }
    return ESP_OK;
}

esp_err_t api_register_device(void)
{
    if (!wifi_is_connected()) return ESP_ERR_INVALID_STATE;

    char ip[46] = {0};
    wifi_get_ip(ip, sizeof(ip));
    int rssi = wifi_get_rssi();

    cJSON *root = cJSON_CreateObject();
    if (!root) return ESP_ERR_NO_MEM;
    cJSON_AddStringToObject(root, "device_id", g_cfg.device_id);
    cJSON_AddStringToObject(root, "point_id", g_cfg.point_id);
    cJSON_AddStringToObject(root, "hostname", g_cfg.hostname);
    cJSON_AddStringToObject(root, "mac", g_cfg.mac);
    cJSON_AddStringToObject(root, "location", g_cfg.location);
    cJSON_AddStringToObject(root, "firmware_version", ECHOGRID_FW_VERSION);
    cJSON_AddStringToObject(root, "hardware", ECHOGRID_HARDWARE);
    if (ip[0]) cJSON_AddStringToObject(root, "ip", ip);
    cJSON_AddNumberToObject(root, "rssi", rssi);

    char *body = cJSON_PrintUnformatted(root);
    cJSON_Delete(root);
    if (!body) return ESP_ERR_NO_MEM;

    int status = 0;
    esp_err_t err = http_json("POST", "/api/devices/register", body, &status);
    free(body);
    if (err == ESP_OK && (status == 200 || status == 201)) {
        ESP_LOGI(TAG, "设备注册成功");
        return ESP_OK;
    }
    return ESP_FAIL;
}

esp_err_t api_send_reading(float db, bool sensors_ok,
                           float temperature, float humidity, float pressure)
{
    if (!wifi_is_connected()) return ESP_ERR_INVALID_STATE;

    char time_text[32];
    wifi_time_iso8601(time_text, sizeof(time_text));
    if (atoi(time_text) < 2024) {
        ESP_LOGW(TAG, "系统时间尚未同步，跳过本次读数上报");
        return ESP_ERR_INVALID_STATE;
    }

    cJSON *root = cJSON_CreateObject();
    if (!root) return ESP_ERR_NO_MEM;
    cJSON_AddStringToObject(root, "point_id", g_cfg.point_id);
    cJSON_AddStringToObject(root, "location", g_cfg.location);
    cJSON_AddStringToObject(root, "time", time_text);
    cJSON_AddNumberToObject(root, "db", db);
    if (sensors_ok) {
        if (temperature >= -40.0f && temperature <= 85.0f) {
            cJSON_AddNumberToObject(root, "temperature", temperature);
        }
        if (humidity >= 0.0f && humidity <= 100.0f) {
            cJSON_AddNumberToObject(root, "humidity", humidity);
        }
        if (pressure >= 300.0f && pressure <= 1100.0f) {
            cJSON_AddNumberToObject(root, "pressure", pressure);
        }
    }

    char *body = cJSON_PrintUnformatted(root);
    cJSON_Delete(root);
    if (!body) return ESP_ERR_NO_MEM;

    int status = 0;
    esp_err_t err = http_json("POST", "/api/readings", body, &status);
    free(body);
    if (err == ESP_OK && (status == 200 || status == 201)) {
        ESP_LOGI(TAG, "读数上报成功：%.1f dB", db);
        return ESP_OK;
    }
    return ESP_FAIL;
}

static void copy_json_string(cJSON *object, const char *key, char *out, size_t out_len)
{
    cJSON *item = cJSON_GetObjectItemCaseSensitive(object, key);
    if (cJSON_IsString(item) && item->valuestring) {
        snprintf(out, out_len, "%s", item->valuestring);
    }
}

esp_err_t api_heartbeat(api_heartbeat_result_t *result)
{
    if (result) memset(result, 0, sizeof(*result));
    if (!wifi_is_connected()) return ESP_ERR_INVALID_STATE;

    char ip[46] = {0};
    wifi_get_ip(ip, sizeof(ip));

    cJSON *root = cJSON_CreateObject();
    if (!root) return ESP_ERR_NO_MEM;
    cJSON_AddStringToObject(root, "firmware_version", ECHOGRID_FW_VERSION);
    cJSON_AddStringToObject(root, "hardware", ECHOGRID_HARDWARE);
    if (ip[0]) cJSON_AddStringToObject(root, "ip", ip);
    cJSON_AddNumberToObject(root, "rssi", wifi_get_rssi());
    cJSON_AddNumberToObject(root, "uptime_seconds",
                            (double)(esp_timer_get_time() / 1000000LL));

    char *body = cJSON_PrintUnformatted(root);
    cJSON_Delete(root);
    if (!body) return ESP_ERR_NO_MEM;

    char path[160];
    snprintf(path, sizeof(path), "/api/devices/%s/heartbeat", g_cfg.device_id);

    int status = 0;
    esp_err_t err = http_json("POST", path, body, &status);
    free(body);
    if (err == ESP_OK && status == 404) {
        // 设备已在后台被删除，调用方应清空配置并重启进入配网。
        ESP_LOGW(TAG, "设备已被后台删除（HTTP 404）");
        return ESP_ERR_NOT_FOUND;
    }
    if (err != ESP_OK || status != 200) return ESP_FAIL;

    cJSON *response = cJSON_Parse(s_response);
    if (!response) return ESP_FAIL;

    cJSON *data = cJSON_GetObjectItemCaseSensitive(response, "data");
    if (!cJSON_IsObject(data)) {
        cJSON_Delete(response);
        return ESP_FAIL;
    }
    cJSON *config = cJSON_GetObjectItemCaseSensitive(data, "config");
    if (cJSON_IsObject(config)) {
        char location[513] = {0};
        char point_id[33] = {0};
        char hostname[257] = {0};
        copy_json_string(config, "location", location, sizeof(location));
        copy_json_string(config, "point_id", point_id, sizeof(point_id));
        copy_json_string(config, "hostname", hostname, sizeof(hostname));

        bool changed = false;
        if (location[0] && strcmp(location, g_cfg.location) != 0) {
            snprintf(g_cfg.location, sizeof(g_cfg.location), "%s", location);
            changed = true;
        }
        if (point_id[0] && strcmp(point_id, g_cfg.point_id) != 0) {
            snprintf(g_cfg.point_id, sizeof(g_cfg.point_id), "%s", point_id);
            changed = true;
        }
        if (hostname[0] && strcmp(hostname, g_cfg.hostname) != 0) {
            snprintf(g_cfg.hostname, sizeof(g_cfg.hostname), "%s", hostname);
            changed = true;
        }
        if (changed) {
            config_store_save_runtime(&g_cfg);
            ESP_LOGI(TAG, "已同步后台配置：地点=%s 测点=%s", g_cfg.location, g_cfg.point_id);
        }
    }

    if (result) {
        cJSON *ota = cJSON_GetObjectItemCaseSensitive(data, "ota");
        if (cJSON_IsObject(ota)) {
            char url[1024] = {0};
            copy_json_string(ota, "url", url, sizeof(url));
            if (url[0]) {
                result->has_ota = true;
                snprintf(result->ota_url, sizeof(result->ota_url), "%s", url);
                copy_json_string(ota, "version", result->ota_version,
                                 sizeof(result->ota_version));
            }
        }

        cJSON *command = cJSON_GetObjectItemCaseSensitive(data, "command");
        if (cJSON_IsObject(command)) {
            cJSON *id = cJSON_GetObjectItemCaseSensitive(command, "id");
            if (cJSON_IsNumber(id)) {
                result->has_command = true;
                result->command_id = (long)id->valuedouble;
                copy_json_string(command, "type", result->command_type,
                                 sizeof(result->command_type));
                cJSON *payload = cJSON_GetObjectItemCaseSensitive(command, "payload");
                if (cJSON_IsObject(payload)) {
                    copy_json_string(payload, "text", result->command_text,
                                     sizeof(result->command_text));
                    copy_json_string(payload, "voice", result->command_voice,
                                     sizeof(result->command_voice));
                }
            }
        }
    }

    cJSON_Delete(response);
    return ESP_OK;
}

esp_err_t api_ack_command(long command_id, bool ok, const char *message)
{
    if (!wifi_is_connected()) return ESP_ERR_INVALID_STATE;

    cJSON *root = cJSON_CreateObject();
    if (!root) return ESP_ERR_NO_MEM;
    cJSON_AddStringToObject(root, "status", ok ? "done" : "failed");
    cJSON *result = cJSON_AddObjectToObject(root, "result");
    if (message) cJSON_AddStringToObject(result, "message", message);

    char *body = cJSON_PrintUnformatted(root);
    cJSON_Delete(root);
    if (!body) return ESP_ERR_NO_MEM;

    char path[192];
    snprintf(path, sizeof(path), "/api/devices/%s/commands/%ld/ack",
             g_cfg.device_id, command_id);
    int status = 0;
    esp_err_t err = http_json("POST", path, body, &status);
    free(body);
    return (err == ESP_OK && status >= 200 && status < 300) ? ESP_OK : ESP_FAIL;
}
