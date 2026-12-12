#pragma once

#include <stdbool.h>
#include "driver/i2c_master.h"
#include "esp_err.h"

esp_err_t sensors_init(i2c_master_bus_handle_t *bus_out);
esp_err_t sensors_read(float *temperature, float *humidity, float *pressure);
bool sensors_ready(void);
