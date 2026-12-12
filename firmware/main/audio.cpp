#include "audio.h"
#include "app_config.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cJSON.h"
#include "driver/i2s_std.h"
#include "esp_crt_bundle.h"
#include "esp_http_client.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "audio";
static i2s_chan_handle_t s_rx;
static i2s_chan_handle_t s_tx;
static float s_volume = 0.85f;
static bool s_carry_valid;
static uint8_t s_carry_byte;

static int16_t scale_sample(int16_t sample)
{
    int32_t value = (int32_t)(sample * s_volume);
    if (value > 32767) value = 32767;
    if (value < -32768) value = -32768;
    return (int16_t)value;
}

static esp_err_t write_samples(const int16_t *buffer, size_t count)
{
    if (count == 0) return ESP_OK;
    size_t written = 0;
    esp_err_t err = i2s_channel_write(
        s_tx, buffer, count * sizeof(int16_t), &written, portMAX_DELAY);
    if (err != ESP_OK) return err;
    return written == count * sizeof(int16_t) ? ESP_OK : ESP_FAIL;
}

static esp_err_t tts_http_event(esp_http_client_event_t *evt)
{
    if (evt->event_id != HTTP_EVENT_ON_DATA || !evt->data || evt->data_len <= 0) {
        return ESP_OK;
    }
    // 只播放 200 响应；错误响应体是 JSON，不能当作 PCM 送给功放。
    if (evt->client && esp_http_client_get_status_code(evt->client) != 200) {
        return ESP_OK;
    }

    const uint8_t *bytes = (const uint8_t *)evt->data;
    size_t length = (size_t)evt->data_len;
    static int16_t buffer[512];
    size_t count = 0;

    while (length > 0) {
        int16_t sample;
        if (s_carry_valid) {
            // 上一个 HTTP 数据块剩下 1 字节，与新块首字节组成一个 PCM 采样。
            sample = (int16_t)((uint16_t)s_carry_byte | ((uint16_t)bytes[0] << 8));
            bytes += 1;
            length -= 1;
            s_carry_valid = false;
        } else if (length >= 2) {
            sample = (int16_t)((uint16_t)bytes[0] | ((uint16_t)bytes[1] << 8));
            bytes += 2;
            length -= 2;
        } else {
            s_carry_byte = bytes[0];
            s_carry_valid = true;
            length = 0;
            break;
        }

        buffer[count++] = scale_sample(sample);
        if (count == sizeof(buffer) / sizeof(buffer[0])) {
            esp_err_t err = write_samples(buffer, count);
            if (err != ESP_OK) return err;
            count = 0;
        }
    }

    return write_samples(buffer, count);
}

esp_err_t audio_init(void)
{
    i2s_chan_config_t rx_chan_cfg = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0, I2S_ROLE_MASTER);
    esp_err_t err = i2s_new_channel(&rx_chan_cfg, NULL, &s_rx);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "创建 I2S RX 通道失败：%s", esp_err_to_name(err));
        return err;
    }

    i2s_std_config_t rx_cfg = {
        .clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(MIC_SAMPLE_RATE),
        .slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(
            I2S_DATA_BIT_WIDTH_32BIT, I2S_SLOT_MODE_MONO),
        .gpio_cfg = {
            .mclk = I2S_GPIO_UNUSED,
            .bclk = static_cast<gpio_num_t>(MIC_SCK_PIN),
            .ws = static_cast<gpio_num_t>(MIC_WS_PIN),
            .dout = I2S_GPIO_UNUSED,
            .din = static_cast<gpio_num_t>(MIC_SD_PIN),
        },
    };
    err = i2s_channel_init_std_mode(s_rx, &rx_cfg);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "初始化 I2S RX 失败：%s", esp_err_to_name(err));
        return err;
    }
    i2s_channel_enable(s_rx);

    i2s_chan_config_t tx_chan_cfg = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_1, I2S_ROLE_MASTER);
    err = i2s_new_channel(&tx_chan_cfg, &s_tx, NULL);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "创建 I2S TX 通道失败：%s", esp_err_to_name(err));
        return err;
    }

    i2s_std_config_t tx_cfg = {
        .clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(AMP_SAMPLE_RATE),
        .slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(
            I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_MONO),
        .gpio_cfg = {
            .mclk = I2S_GPIO_UNUSED,
            .bclk = static_cast<gpio_num_t>(AMP_BCLK_PIN),
            .ws = static_cast<gpio_num_t>(AMP_LRC_PIN),
            .dout = static_cast<gpio_num_t>(AMP_DIN_PIN),
            .din = I2S_GPIO_UNUSED,
        },
    };
    err = i2s_channel_init_std_mode(s_tx, &tx_cfg);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "初始化 I2S TX 失败：%s", esp_err_to_name(err));
        return err;
    }
    i2s_channel_enable(s_tx);

    ESP_LOGI(TAG, "I2S 麦克风 %d Hz、功放 %d Hz 初始化完成",
             MIC_SAMPLE_RATE, AMP_SAMPLE_RATE);
    return ESP_OK;
}

esp_err_t audio_read_leq(float *db, int window_ms)
{
    if (!db || !s_rx) return ESP_ERR_INVALID_ARG;

    static int32_t samples[MIC_FRAME_SAMPLES];
    double sum_sq = 0.0;
    uint64_t count = 0;
    int64_t start = esp_timer_get_time();

    while ((esp_timer_get_time() - start) < (int64_t)window_ms * 1000) {
        size_t bytes_read = 0;
        esp_err_t err = i2s_channel_read(
            s_rx, samples, sizeof(samples), &bytes_read, pdMS_TO_TICKS(1000));
        if (err != ESP_OK) {
            ESP_LOGW(TAG, "I2S 读取失败：%s", esp_err_to_name(err));
            break;
        }
        size_t n = bytes_read / sizeof(int32_t);
        for (size_t i = 0; i < n; ++i) {
            // INMP441 的 24 位数据左对齐在 32 位 slot 中。
            float value = (float)samples[i] / 2147483648.0f;
            sum_sq += (double)value * (double)value;
        }
        count += n;
    }

    if (count == 0) return ESP_FAIL;
    double rms = sqrt(sum_sq / (double)count);
    if (rms < 1e-9) rms = 1e-9;
    double db_value = 20.0 * log10(rms) + (double)ECHOGRID_DB_OFFSET;
    if (db_value < 0.0) db_value = 0.0;
    if (db_value > 200.0) db_value = 200.0;
    *db = (float)db_value;
    return ESP_OK;
}

esp_err_t audio_play_tts(const char *text, const char *voice)
{
    if (!text || !text[0] || !s_tx) return ESP_ERR_INVALID_ARG;

    cJSON *root = cJSON_CreateObject();
    if (!root) return ESP_ERR_NO_MEM;
    cJSON_AddStringToObject(root, "text", text);
    cJSON_AddStringToObject(root, "format", "pcm");
    cJSON_AddNumberToObject(root, "sample_rate", AMP_SAMPLE_RATE);
    if (voice && voice[0]) {
        cJSON_AddStringToObject(root, "voice", voice);
    }
    char *body = cJSON_PrintUnformatted(root);
    cJSON_Delete(root);
    if (!body) return ESP_ERR_NO_MEM;

    char url[256];
    snprintf(url, sizeof(url), "%s/api/tts", ECHOGRID_API_BASE);

    esp_http_client_config_t cfg = {};
    cfg.url = url;
    cfg.method = HTTP_METHOD_POST;
    cfg.timeout_ms = 30000;
    cfg.crt_bundle_attach = esp_crt_bundle_attach;
    cfg.event_handler = tts_http_event;
    cfg.buffer_size = 4096;
    cfg.buffer_size_tx = 2048;
    esp_http_client_handle_t client = esp_http_client_init(&cfg);
    if (!client) {
        free(body);
        return ESP_FAIL;
    }

    esp_http_client_set_header(client, "Content-Type", "application/json");
    esp_http_client_set_post_field(client, body, (int)strlen(body));
    s_carry_valid = false;
    esp_err_t err = esp_http_client_perform(client);
    s_carry_valid = false;
    int status = esp_http_client_get_status_code(client);
    esp_http_client_cleanup(client);
    free(body);

    if (err != ESP_OK) {
        ESP_LOGW(TAG, "TTS 请求失败：%s", esp_err_to_name(err));
        return err;
    }
    if (status != 200) {
        ESP_LOGW(TAG, "TTS 返回 HTTP %d", status);
        return ESP_FAIL;
    }
    ESP_LOGI(TAG, "TTS 播放完成");
    return ESP_OK;
}

void audio_set_volume(float volume)
{
    if (volume < 0.0f) volume = 0.0f;
    if (volume > 1.0f) volume = 1.0f;
    s_volume = volume;
}
