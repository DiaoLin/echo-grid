#pragma once

#include <stdbool.h>
#include "driver/i2c_master.h"
#include "esp_err.h"
#include "app_state.h"

esp_err_t display_init(i2c_master_bus_handle_t bus);
void display_main(const app_state_t *state);
void display_provision(const char *qr_url, bool ble_connected);
void display_message(const char *line1, const char *line2);
// 状态覆盖层：显示期间主界面暂停刷新；传 NULL 清除恢复。
void display_status(const char *line1, const char *line2);
bool display_status_active(void);
