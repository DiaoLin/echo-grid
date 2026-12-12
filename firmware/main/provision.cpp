#include "provision.h"
#include "api.h"
#include "app_config.h"
#include "app_state.h"
#include "config_store.h"
#include "display.h"
#include "wifi.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cJSON.h"
#include "esp_bt.h"
#include "esp_bt_main.h"
#include "esp_gap_ble_api.h"
#include "esp_gatt_common_api.h"
#include "esp_gatts_api.h"
#include "esp_log.h"
#include "esp_mac.h"
#include "esp_random.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "provision";

#define PROV_APP_ID 0
#define PROV_ATTR_NB 6
#define PROV_BUF_SIZE 512

enum {
    IDX_SVC = 0,
    IDX_RX_CHAR,
    IDX_RX_VAL,
    IDX_TX_CHAR,
    IDX_TX_VAL,
    IDX_TX_CCCD,
};

// 128 位 UUID 在 BLE 栈中使用小端字节序。
static const uint8_t s_service_uuid[16] = {
    0x9e, 0xca, 0xdc, 0x24, 0x0e, 0xe5, 0xa9, 0xe0,
    0x93, 0xf3, 0xa3, 0xb5, 0x01, 0x00, 0x40, 0x6e,
};
static const uint8_t s_rx_uuid[16] = {
    0x9e, 0xca, 0xdc, 0x24, 0x0e, 0xe5, 0xa9, 0xe0,
    0x93, 0xf3, 0xa3, 0xb5, 0x02, 0x00, 0x40, 0x6e,
};
static const uint8_t s_tx_uuid[16] = {
    0x9e, 0xca, 0xdc, 0x24, 0x0e, 0xe5, 0xa9, 0xe0,
    0x93, 0xf3, 0xa3, 0xb5, 0x03, 0x00, 0x40, 0x6e,
};

static const uint16_t s_primary_service_uuid = ESP_GATT_UUID_PRI_SERVICE;
static const uint16_t s_char_declaration_uuid = ESP_GATT_UUID_CHAR_DECLARE;
static const uint16_t s_client_config_uuid = ESP_GATT_UUID_CHAR_CLIENT_CONFIG;
static const uint8_t s_char_prop_write =
    ESP_GATT_CHAR_PROP_BIT_WRITE | ESP_GATT_CHAR_PROP_BIT_WRITE_NR;
static const uint8_t s_char_prop_notify = ESP_GATT_CHAR_PROP_BIT_NOTIFY;

static uint8_t s_rx_value[PROV_BUF_SIZE];
static uint8_t s_tx_value[PROV_BUF_SIZE];
static uint8_t s_cccd_value[2] = {0, 0};

static const esp_gatts_attr_db_t s_attr_db[PROV_ATTR_NB] = {
    [IDX_SVC] = {
        { ESP_GATT_AUTO_RSP },
        { ESP_UUID_LEN_16, (uint8_t *)&s_primary_service_uuid,
          ESP_GATT_PERM_READ, 16, 16, (uint8_t *)s_service_uuid },
    },
    [IDX_RX_CHAR] = {
        { ESP_GATT_AUTO_RSP },
        { ESP_UUID_LEN_16, (uint8_t *)&s_char_declaration_uuid,
          ESP_GATT_PERM_READ, 1, 1, (uint8_t *)&s_char_prop_write },
    },
    [IDX_RX_VAL] = {
        { ESP_GATT_RSP_BY_APP },
        { ESP_UUID_LEN_128, (uint8_t *)s_rx_uuid,
          ESP_GATT_PERM_WRITE, PROV_BUF_SIZE, 0, s_rx_value },
    },
    [IDX_TX_CHAR] = {
        { ESP_GATT_AUTO_RSP },
        { ESP_UUID_LEN_16, (uint8_t *)&s_char_declaration_uuid,
          ESP_GATT_PERM_READ, 1, 1, (uint8_t *)&s_char_prop_notify },
    },
    [IDX_TX_VAL] = {
        { ESP_GATT_AUTO_RSP },
        { ESP_UUID_LEN_128, (uint8_t *)s_tx_uuid,
          ESP_GATT_PERM_READ, PROV_BUF_SIZE, 0, s_tx_value },
    },
    [IDX_TX_CCCD] = {
        { ESP_GATT_AUTO_RSP },
        { ESP_UUID_LEN_16, (uint8_t *)&s_client_config_uuid,
          ESP_GATT_PERM_READ | ESP_GATT_PERM_WRITE,
          2, 2, s_cccd_value },
    },
};

static esp_gatt_if_t s_gatts_if = ESP_GATT_IF_NONE;
static uint16_t s_conn_id;
static uint16_t s_handles[PROV_ATTR_NB];
static bool s_active;
static bool s_connected;
static bool s_busy;
static bool s_authenticated;
static esp_bd_addr_t s_remote_bda;
static int64_t s_last_activity_us;

static char s_name[20];
static char s_qr_url[256];
static uint8_t s_token[8];
static uint8_t s_oob[8];   // 8 字节 OOB 足以防误配网，且能让二维码保持低版本、易于扫描
static char s_token_b64[16];
static char s_oob_b64[16];
static uint8_t s_mfg_data[10];

static uint8_t s_prepare_buf[PROV_BUF_SIZE];
static size_t s_prepare_len;
static bool s_prepare_active;

static app_config_t s_pending_cfg;

static void b64url_encode(const uint8_t *data, size_t len, char *out, size_t out_len)
{
    static const char table[] =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
    size_t i = 0;
    size_t j = 0;

    while (i + 3 <= len && j + 4 < out_len) {
        uint32_t value = ((uint32_t)data[i] << 16)
                       | ((uint32_t)data[i + 1] << 8)
                       | data[i + 2];
        out[j++] = table[(value >> 18) & 0x3F];
        out[j++] = table[(value >> 12) & 0x3F];
        out[j++] = table[(value >> 6) & 0x3F];
        out[j++] = table[value & 0x3F];
        i += 3;
    }

    if (i < len && j + 3 < out_len) {
        uint32_t value = (uint32_t)data[i] << 16;
        out[j++] = table[(value >> 18) & 0x3F];
        if (i + 1 < len) {
            value |= (uint32_t)data[i + 1] << 8;
            out[j++] = table[(value >> 12) & 0x3F];
            out[j++] = table[(value >> 6) & 0x3F];
        } else {
            out[j++] = table[(value >> 12) & 0x3F];
        }
    }
    out[j] = '\0';
}

static void set_activity(void)
{
    s_last_activity_us = esp_timer_get_time();
}

static void notify_code(uint8_t code, const char *payload)
{
    if (!s_connected || s_gatts_if == ESP_GATT_IF_NONE || !s_handles[IDX_TX_VAL]) {
        return;
    }

    uint8_t buffer[128];
    size_t length = 1;
    buffer[0] = code;
    if (payload && payload[0]) {
        size_t copy = strlen(payload);
        if (copy > sizeof(buffer) - 1) copy = sizeof(buffer) - 1;
        memcpy(buffer + 1, payload, copy);
        length += copy;
    }
    esp_ble_gatts_send_indicate(
        s_gatts_if, s_conn_id, s_handles[IDX_TX_VAL], length, buffer, false);
}

static void start_advertising(void)
{
    if (!s_active) return;
    esp_ble_adv_params_t adv_params = {};
    adv_params.adv_int_min = 0x20;
    adv_params.adv_int_max = 0x40;
    adv_params.adv_type = ADV_TYPE_IND;
    adv_params.own_addr_type = BLE_ADDR_TYPE_PUBLIC;
    adv_params.channel_map = ADV_CHNL_ALL;
    adv_params.adv_filter_policy = ADV_FILTER_ALLOW_SCAN_ANY_CON_ANY;
    esp_err_t err = esp_ble_gap_start_advertising(&adv_params);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "启动广播失败：%s", esp_err_to_name(err));
    }
}

static bool mac_is_valid(const char *mac)
{
    if (!mac || strlen(mac) != 17) return false;
    for (int i = 0; i < 17; ++i) {
        if (i % 3 == 2) {
            if (mac[i] != ':') return false;
        } else if (!isxdigit((unsigned char)mac[i])) {
            return false;
        }
    }
    return true;
}

static void provision_connect_task(void *arg)
{
    (void)arg;
    app_config_t cfg = s_pending_cfg;

    notify_code(PROV_ACCEPTED, NULL);
    esp_err_t err = wifi_connect(cfg.ssid, cfg.pass, cfg.hostname,
                                 WIFI_CONNECT_TIMEOUT_MS);
    if (err == ESP_OK) {
        char ip[46] = {0};
        wifi_get_ip(ip, sizeof(ip));
        memcpy(&g_cfg, &cfg, sizeof(g_cfg));
        esp_err_t save = config_store_save_wifi(&g_cfg);
        if (save != ESP_OK) {
            notify_code(PROV_ERR_NVS_WRITE, "NVS 写入失败");
            s_busy = false;
            vTaskDelete(NULL);
            return;
        }
        ESP_LOGI(TAG, "配网成功，IP=%s", ip);
        // 注册走 HTTPS，证书校验需要正确的系统时间。最多等 5 秒 SNTP，
        // 若被防火墙拦截 NTP，则用 HTTP Date 头兜底。
        wifi_start_sntp();
        wifi_wait_time(5000);
        if (!wifi_time_valid()) {
            char http_url[128];
            const char *host = strstr(ECHOGRID_API_BASE, "://");
            host = host ? host + 3 : ECHOGRID_API_BASE;
            snprintf(http_url, sizeof(http_url), "http://%s", host);
            wifi_sync_time_http(http_url);
        }
        if (api_register_device() != ESP_OK) {
            ESP_LOGW(TAG, "配网后注册失败，重启后由主循环重试");
            notify_code(PROV_ERR_REGISTER, "已连接 WiFi，后台注册失败，重启后重试");
        }
        notify_code(PROV_OK, ip);
        vTaskDelay(pdMS_TO_TICKS(3000));
        esp_restart();
    } else {
        uint8_t code = PROV_ERR_WIFI_TIMEOUT;
        const char *message = "WiFi 连接超时";
        int reason = wifi_last_disconnect_reason();
        if (reason == WIFI_REASON_AUTH_FAIL
            || reason == WIFI_REASON_4WAY_HANDSHAKE_TIMEOUT) {
            code = PROV_ERR_WIFI_AUTH;
            message = "WiFi 认证失败，请检查密码";
        } else if (reason == WIFI_REASON_NO_AP_FOUND) {
            code = PROV_ERR_WIFI_NO_AP;
            message = "找不到指定热点";
        }
        ESP_LOGW(TAG, "配网连接失败：%s（reason=%d）", esp_err_to_name(err), reason);
        notify_code(code, message);
        s_busy = false;
        set_activity();
    }
    vTaskDelete(NULL);
}

static void handle_json(const uint8_t *data, size_t length)
{
    set_activity();
    if (length == 0 || length > PROV_BUF_SIZE) {
        notify_code(PROV_ERR_INVALID_JSON, "空数据或数据过长");
        return;
    }

    cJSON *root = cJSON_ParseWithLength((const char *)data, length);
    if (!root) {
        notify_code(PROV_ERR_INVALID_JSON, NULL);
        return;
    }

    cJSON *oob = cJSON_GetObjectItemCaseSensitive(root, "oob");
    if (cJSON_IsString(oob) && oob->valuestring) {
        if (strcmp(oob->valuestring, s_oob_b64) != 0) {
            notify_code(PROV_ERR_OOB, NULL);
            cJSON_Delete(root);
            return;
        }
        s_authenticated = true;
        notify_code(PROV_OOB_OK, NULL);
        ESP_LOGI(TAG, "OOB 校验通过");
    }

    cJSON *ssid = cJSON_GetObjectItemCaseSensitive(root, "ssid");
    if (!ssid) {
        if (s_authenticated) {
            cJSON_Delete(root);
            return; // 只发送 OOB 校验包的场景
        }
        notify_code(PROV_ERR_MISSING_SSID, NULL);
        cJSON_Delete(root);
        return;
    }

    if (!s_authenticated) {
        notify_code(PROV_ERR_NOT_AUTH, NULL);
        cJSON_Delete(root);
        return;
    }
    if (s_busy) {
        notify_code(PROV_ERR_BUSY, NULL);
        cJSON_Delete(root);
        return;
    }

    if (!cJSON_IsString(ssid) || !ssid->valuestring) {
        notify_code(PROV_ERR_MISSING_SSID, NULL);
        cJSON_Delete(root);
        return;
    }
    size_t ssid_len = strlen(ssid->valuestring);
    if (ssid_len < 1 || ssid_len > 32) {
        notify_code(PROV_ERR_SSID_LEN, NULL);
        cJSON_Delete(root);
        return;
    }

    cJSON *pass = cJSON_GetObjectItemCaseSensitive(root, "pass");
    const char *pass_text = (cJSON_IsString(pass) && pass->valuestring)
        ? pass->valuestring : "";
    if (strlen(pass_text) > 64) {
        notify_code(PROV_ERR_PASS_LEN, NULL);
        cJSON_Delete(root);
        return;
    }

    cJSON *hostname = cJSON_GetObjectItemCaseSensitive(root, "hostname");
    const char *hostname_text = (cJSON_IsString(hostname) && hostname->valuestring)
        ? hostname->valuestring : "";
    if (strlen(hostname_text) > 31) {
        notify_code(PROV_ERR_HOST_LEN, NULL);
        cJSON_Delete(root);
        return;
    }

    cJSON *mac = cJSON_GetObjectItemCaseSensitive(root, "mac");
    const char *mac_text = (cJSON_IsString(mac) && mac->valuestring)
        ? mac->valuestring : "";
    if (mac_text[0] && !mac_is_valid(mac_text)) {
        notify_code(PROV_ERR_MAC_FORMAT, NULL);
        cJSON_Delete(root);
        return;
    }

    memset(&s_pending_cfg, 0, sizeof(s_pending_cfg));
    memcpy(&s_pending_cfg, &g_cfg, sizeof(s_pending_cfg));
    snprintf(s_pending_cfg.ssid, sizeof(s_pending_cfg.ssid), "%s", ssid->valuestring);
    snprintf(s_pending_cfg.pass, sizeof(s_pending_cfg.pass), "%s", pass_text);
    if (hostname_text[0]) {
        snprintf(s_pending_cfg.hostname, sizeof(s_pending_cfg.hostname), "%s",
                 hostname_text);
    }
    if (mac_text[0]) {
        snprintf(s_pending_cfg.mac, sizeof(s_pending_cfg.mac), "%s", mac_text);
        for (char *p = s_pending_cfg.mac; *p; ++p) *p = (char)toupper((unsigned char)*p);
        snprintf(s_pending_cfg.device_id, sizeof(s_pending_cfg.device_id), "%s",
                 s_pending_cfg.mac);
    }
    config_derive_point_id(s_pending_cfg.hostname, s_pending_cfg.point_id);

    s_busy = true;
    if (xTaskCreate(provision_connect_task, "prov_connect", 24576, NULL, 5, NULL) != pdPASS) {
        s_busy = false;
        notify_code(PROV_ERR_BUSY, "无法创建设置任务");
    }
    cJSON_Delete(root);
}

static void send_write_response(esp_ble_gatts_cb_param_t *param, esp_gatt_status_t status)
{
    if (!param->write.need_rsp) return;
    esp_gatt_rsp_t response = {0};
    response.attr_value.handle = param->write.handle;
    response.attr_value.len = param->write.len;
    response.attr_value.offset = param->write.offset;
    if (param->write.len <= sizeof(response.attr_value.value)) {
        memcpy(response.attr_value.value, param->write.value, param->write.len);
    }
    esp_ble_gatts_send_response(
        s_gatts_if, param->write.conn_id, param->write.trans_id, status, &response);
}

static void gatts_event_handler(esp_gatts_cb_event_t event, esp_gatt_if_t gatts_if,
                                esp_ble_gatts_cb_param_t *param)
{
    switch (event) {
    case ESP_GATTS_REG_EVT: {
        s_gatts_if = gatts_if;
        esp_ble_gap_set_device_name(s_name);
        esp_ble_adv_data_t adv_data = {};
        adv_data.set_scan_rsp = false;
        adv_data.include_name = true;
        adv_data.include_txpower = false;
        adv_data.min_interval = 0x20;
        adv_data.max_interval = 0x40;
        adv_data.appearance = 0;
        adv_data.manufacturer_len = sizeof(s_mfg_data);
        adv_data.p_manufacturer_data = s_mfg_data;
        adv_data.service_data_len = 0;
        adv_data.p_service_data = NULL;
        adv_data.service_uuid_len = 0;
        adv_data.p_service_uuid = NULL;
        adv_data.flag = ESP_BLE_ADV_FLAG_GEN_DISC | ESP_BLE_ADV_FLAG_BREDR_NOT_SPT;
        esp_ble_gap_config_adv_data(&adv_data);
        esp_ble_gatts_create_attr_tab(s_attr_db, gatts_if, PROV_ATTR_NB, 0);
        break;
    }

    case ESP_GATTS_CREAT_ATTR_TAB_EVT:
        if (param->add_attr_tab.status == ESP_GATT_OK
            && param->add_attr_tab.num_handle == PROV_ATTR_NB) {
            memcpy(s_handles, param->add_attr_tab.handles, sizeof(s_handles));
            esp_ble_gatts_start_service(s_handles[IDX_SVC]);
            ESP_LOGI(TAG, "GATT 属性表创建完成");
        } else {
            ESP_LOGE(TAG, "GATT 属性表创建失败：%d", param->add_attr_tab.status);
        }
        break;

    case ESP_GATTS_CONNECT_EVT:
        s_conn_id = param->connect.conn_id;
        memcpy(s_remote_bda, param->connect.remote_bda, sizeof(s_remote_bda));
        s_connected = true;
        s_authenticated = false;
        s_prepare_active = false;
        s_prepare_len = 0;
        set_activity();
        esp_ble_gap_stop_advertising();
        esp_ble_gatt_set_local_mtu(185);
        app_state_lock();
        g_app_state.ble_connected = true;
        app_state_unlock();
        ESP_LOGI(TAG, "手机已连接，等待 OOB 校验");
        break;

    case ESP_GATTS_DISCONNECT_EVT:
        s_connected = false;
        s_authenticated = false;
        s_prepare_active = false;
        s_prepare_len = 0;
        set_activity();
        app_state_lock();
        g_app_state.ble_connected = false;
        app_state_unlock();
        ESP_LOGW(TAG, "手机断开连接");
        start_advertising();
        break;

    case ESP_GATTS_MTU_EVT:
        ESP_LOGI(TAG, "MTU=%d", param->mtu.mtu);
        break;

    case ESP_GATTS_WRITE_EVT:
        if (param->write.handle == s_handles[IDX_RX_VAL]) {
            set_activity();
            if (param->write.is_prep) {
                if (param->write.offset == 0) s_prepare_len = 0;
                if (param->write.offset + param->write.len <= PROV_BUF_SIZE) {
                    memcpy(s_prepare_buf + param->write.offset,
                           param->write.value, param->write.len);
                    size_t end = param->write.offset + param->write.len;
                    if (end > s_prepare_len) s_prepare_len = end;
                    s_prepare_active = true;
                    send_write_response(param, ESP_GATT_OK);
                } else {
                    send_write_response(param, ESP_GATT_INVALID_ATTR_LEN);
                }
            } else {
                send_write_response(param, ESP_GATT_OK);
                handle_json(param->write.value, param->write.len);
            }
        }
        break;

    case ESP_GATTS_EXEC_WRITE_EVT: {
        bool execute = param->exec_write.exec_write_flag == ESP_GATT_PREP_WRITE_EXEC
            && s_prepare_active;
        size_t length = s_prepare_len;
        s_prepare_active = false;
        s_prepare_len = 0;
        // 长写（prepare/execute）必须回复 Execute Write Response，否则手机会一直等待。
        esp_ble_gatts_send_response(
            s_gatts_if, param->exec_write.conn_id, param->exec_write.trans_id,
            ESP_GATT_OK, NULL);
        if (execute) {
            handle_json(s_prepare_buf, length);
        }
        break;
    }

    default:
        break;
    }
}

static void gap_event_handler(esp_gap_ble_cb_event_t event, esp_ble_gap_cb_param_t *param)
{
    switch (event) {
    case ESP_GAP_BLE_ADV_DATA_SET_COMPLETE_EVT:
        start_advertising();
        break;
    case ESP_GAP_BLE_ADV_START_COMPLETE_EVT:
        if (param->adv_start_cmpl.status == ESP_BT_STATUS_SUCCESS) {
            ESP_LOGI(TAG, "BLE 广播已启动：%s", s_name);
        } else {
            ESP_LOGE(TAG, "BLE 广播启动失败：%d", param->adv_start_cmpl.status);
        }
        break;
    default:
        break;
    }
}

esp_err_t provision_start(void)
{
    if (s_active) return ESP_OK;

    for (size_t i = 0; i < sizeof(s_token); ++i) s_token[i] = (uint8_t)esp_random();
    for (size_t i = 0; i < sizeof(s_oob); ++i) s_oob[i] = (uint8_t)esp_random();
    b64url_encode(s_token, sizeof(s_token), s_token_b64, sizeof(s_token_b64));
    b64url_encode(s_oob, sizeof(s_oob), s_oob_b64, sizeof(s_oob_b64));

    snprintf(s_qr_url, sizeof(s_qr_url), "%s/p?t=%s&o=%s",
             ECHOGRID_API_BASE, s_token_b64, s_oob_b64);

    uint8_t mac[6] = {0};
    esp_read_mac(mac, ESP_MAC_WIFI_STA);
    snprintf(s_name, sizeof(s_name), "EchoGrid-%02X%02X", mac[4], mac[5]);

    memset(s_mfg_data, 0, sizeof(s_mfg_data));
    s_mfg_data[0] = 0xFF;
    s_mfg_data[1] = 0xFF;
    memcpy(s_mfg_data + 2, s_token, sizeof(s_token));

    ESP_ERROR_CHECK(esp_bt_controller_mem_release(ESP_BT_MODE_CLASSIC_BT));
    esp_bt_controller_config_t bt_cfg = BT_CONTROLLER_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_bt_controller_init(&bt_cfg));
    ESP_ERROR_CHECK(esp_bt_controller_enable(ESP_BT_MODE_BLE));
    ESP_ERROR_CHECK(esp_bluedroid_init());
    ESP_ERROR_CHECK(esp_bluedroid_enable());
    s_active = true;
    s_connected = false;
    s_authenticated = false;
    s_busy = false;
    s_prepare_active = false;
    s_prepare_len = 0;
    set_activity();

    ESP_ERROR_CHECK(esp_ble_gatts_register_callback(gatts_event_handler));
    ESP_ERROR_CHECK(esp_ble_gap_register_callback(gap_event_handler));
    ESP_ERROR_CHECK(esp_ble_gatts_app_register(PROV_APP_ID));
    ESP_ERROR_CHECK(esp_ble_gatt_set_local_mtu(185));

    app_state_lock();
    g_app_state.provisioning = true;
    g_app_state.ble_connected = false;
    app_state_unlock();

    ESP_LOGI(TAG, "BLE 配网已启动，请在屏幕上扫码");
    display_provision(s_qr_url, false);
    return ESP_OK;
}

void provision_stop(void)
{
    s_active = false;
    esp_ble_gap_stop_advertising();
}

bool provision_is_active(void)
{
    return s_active;
}

bool provision_is_connected(void)
{
    return s_connected;
}

const char *provision_qr_url(void)
{
    return s_qr_url;
}

void provision_tick(void)
{
    if (!s_active) return;
    if (s_busy) {
        set_activity();
        return;
    }
    if ((esp_timer_get_time() - s_last_activity_us)
        > (int64_t)PROVISION_IDLE_TIMEOUT_MS * 1000) {
        ESP_LOGW(TAG, "配网空闲超过 5 分钟，重启设备");
        esp_restart();
    }
}
