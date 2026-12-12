#pragma once

#include <stdbool.h>
#include <stddef.h>
#include "esp_err.h"

typedef struct {
    bool has_ota;
    char ota_version[32];
    char ota_url[1024];
    bool has_command;
    long command_id;
    char command_type[16];
    char command_text[4096];
    char command_voice[65];
} api_heartbeat_result_t;

esp_err_t api_init(void);
esp_err_t api_register_device(void);
esp_err_t api_send_reading(float db, bool sensors_ok,
                           float temperature, float humidity, float pressure);
esp_err_t api_heartbeat(api_heartbeat_result_t *result);
esp_err_t api_ack_command(long command_id, bool ok, const char *message);
