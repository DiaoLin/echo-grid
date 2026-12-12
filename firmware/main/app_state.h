#pragma once

#include <stdbool.h>
#include <stdint.h>

typedef struct {
    bool provisioning;
    bool ble_connected;
    bool wifi_connected;
    bool sensors_ok;
    bool time_valid;
    int rssi;
    float db;
    float temperature;
    float humidity;
    float pressure;
    char hostname[257];
    char location[513];
    char time_text[8];
} app_state_t;

extern app_state_t g_app_state;

void app_state_init(void);
void app_state_lock(void);
void app_state_unlock(void);
app_state_t app_state_snapshot(void);
