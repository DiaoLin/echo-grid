#pragma once

#include <stdbool.h>
#include "esp_err.h"

esp_err_t provision_start(void);
void provision_stop(void);
bool provision_is_active(void);
bool provision_is_connected(void);
const char *provision_qr_url(void);
void provision_tick(void);
