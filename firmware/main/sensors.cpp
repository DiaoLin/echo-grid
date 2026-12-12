#include "sensors.h"

#include <stddef.h>
extern "C" {
#include "env_sensor.h"
}
#include "esp_err.h"
#include "esp_log.h"

static const char *TAG = "sensors";
static i2c_master_bus_handle_t s_bus;
static env_sensor_t s_sensor;
static bool s_ready;

esp_err_t sensors_init(i2c_master_bus_handle_t *bus_out)
{
    esp_err_t err = env_sensor_create_bus(&s_bus);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "创建 I2C 总线失败：%s", esp_err_to_name(err));
        return err;
    }

    err = env_sensor_init(s_bus, &s_sensor);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "初始化 AHT20/BMP280 失败：%s", esp_err_to_name(err));
        s_ready = false;
    } else {
        s_ready = true;
        ESP_LOGI(TAG, "AHT20/BMP280 初始化完成");
    }

    if (bus_out) *bus_out = s_bus;
    return err;
}

esp_err_t sensors_read(float *temperature, float *humidity, float *pressure)
{
    if (!s_ready && s_bus) {
        if (env_sensor_init(s_bus, &s_sensor) == ESP_OK) {
            s_ready = true;
            ESP_LOGI(TAG, "传感器重新初始化成功");
        }
    }
    if (!s_ready) return ESP_ERR_INVALID_STATE;

    env_sensor_reading_t reading;
    esp_err_t err = env_sensor_read(&s_sensor, &reading);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "读取传感器失败：%s", esp_err_to_name(err));
        s_ready = false;
        return err;
    }

    if (temperature) *temperature = reading.temperature;
    if (humidity) *humidity = reading.humidity;
    if (pressure) *pressure = reading.pressure;
    return ESP_OK;
}

bool sensors_ready(void)
{
    return s_ready;
}
