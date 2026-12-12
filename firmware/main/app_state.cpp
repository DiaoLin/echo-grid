#include "app_state.h"

#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

app_state_t g_app_state;
static SemaphoreHandle_t s_lock;

void app_state_init(void)
{
    memset(&g_app_state, 0, sizeof(g_app_state));
    if (!s_lock) {
        s_lock = xSemaphoreCreateMutex();
    }
    g_app_state.time_text[0] = '\0';
}

void app_state_lock(void)
{
    if (s_lock) xSemaphoreTake(s_lock, portMAX_DELAY);
}

void app_state_unlock(void)
{
    if (s_lock) xSemaphoreGive(s_lock);
}

app_state_t app_state_snapshot(void)
{
    app_state_lock();
    app_state_t copy = g_app_state;
    app_state_unlock();
    return copy;
}
