#include "audio.h"
#include "app_config.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cJSON.h"
#include "driver/i2s_std.h"
#include "esp_crt_bundle.h"
#include "esp_heap_caps.h"
#include "esp_http_client.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/stream_buffer.h"
#include "freertos/task.h"

static const char *TAG = "audio";
static i2s_chan_handle_t s_rx;
static i2s_chan_handle_t s_tx;
static float s_volume = 0.85f;
static bool s_carry_valid;
static uint8_t s_carry_byte;

// TTS 播放：HTTP 接收与 I2S 播放通过流缓冲解耦，
// 避免网络抖动导致 I2S DMA 欠载（欠载时硬件会反复播放最后一个缓冲区）。
#define TTS_STREAM_BYTES (16 * 1024)   // 约 0.5 秒 @16kHz/16bit
static StreamBufferHandle_t s_pcm_stream;
static SemaphoreHandle_t s_tts_lock;
static TaskHandle_t s_play_task;
static volatile bool s_stream_done;
static volatile bool s_play_failed;

// 整段加载模式：先把音频收进内存，再统一播放（短提示音用）。
static bool s_full_mode;
static uint8_t *s_full_buf;
static size_t s_full_len;
static size_t s_full_cap;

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

// 把 PCM 数据送入流缓冲；缓冲满时阻塞，形成对 HTTP 的自然背压。
static esp_err_t push_samples(const int16_t *buffer, size_t count)
{
    size_t remaining = count * sizeof(int16_t);
    const uint8_t *p = (const uint8_t *)buffer;
    while (remaining > 0) {
        size_t sent = xStreamBufferSend(s_pcm_stream, p, remaining,
                                        pdMS_TO_TICKS(1000));
        if (sent == 0) {
            return s_play_failed || s_stream_done ? ESP_FAIL : ESP_ERR_TIMEOUT;
        }
        p += sent;
        remaining -= sent;
    }
    return ESP_OK;
}

// 整段加载模式：把 PCM 追加到内存缓冲。
#define FULL_MAX_BYTES (192 * 1024)

static esp_err_t full_append(const int16_t *samples, size_t count)
{
    size_t need = s_full_len + count * sizeof(int16_t);
    if (need > FULL_MAX_BYTES) return ESP_ERR_NO_MEM;
    if (need > s_full_cap) {
        size_t cap = s_full_cap ? s_full_cap : 16 * 1024;
        while (cap < need) cap *= 2;
        uint8_t *p = (uint8_t *)realloc(s_full_buf, cap);
        if (!p) return ESP_ERR_NO_MEM;
        s_full_buf = p;
        s_full_cap = cap;
    }
    memcpy(s_full_buf + s_full_len, samples, count * sizeof(int16_t));
    s_full_len += count * sizeof(int16_t);
    return ESP_OK;
}

// 按当前模式投递已解码的采样。
static esp_err_t deliver_samples(const int16_t *buffer, size_t count)
{
    return s_full_mode ? full_append(buffer, count) : push_samples(buffer, count);
}

static void tts_play_task(void *arg)
{
    (void)arg;
    static int16_t samples[256];
    static const int16_t silence[256] = {};

    // 先攒够 0.25 秒数据再开播，避免开头就欠载。
    const size_t prebuffer = 8 * 1024;
    while (!s_stream_done && xStreamBufferBytesAvailable(s_pcm_stream) < prebuffer) {
        vTaskDelay(pdMS_TO_TICKS(20));
    }

    bool started = false;
    while (true) {
        size_t n = xStreamBufferReceive(s_pcm_stream, samples, sizeof(samples),
                                        pdMS_TO_TICKS(100));
        if (n > 0) {
            started = true;
            if (write_samples(samples, n / sizeof(int16_t)) != ESP_OK) {
                s_play_failed = true;
                break;
            }
        } else if (s_stream_done) {
            break;
        } else if (started) {
            // 网络短暂停顿：补静音，避免 I2S 欠载复读最后一段音频。
            write_samples(silence, sizeof(silence) / sizeof(silence[0]));
        }
    }
    s_play_task = NULL;
    vTaskDelete(NULL);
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
            esp_err_t err = deliver_samples(buffer, count);
            if (err != ESP_OK) return err;
            count = 0;
        }
    }

    return deliver_samples(buffer, count);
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

    // TTS 播放用的流缓冲与互斥锁
    if (!s_pcm_stream) s_pcm_stream = xStreamBufferCreate(TTS_STREAM_BYTES, 1);
    if (!s_tts_lock) s_tts_lock = xSemaphoreCreateMutex();
    if (!s_pcm_stream || !s_tts_lock) return ESP_ERR_NO_MEM;

    i2s_chan_config_t tx_chan_cfg = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_1, I2S_ROLE_MASTER);
    // 更大的 DMA 缓冲（约 256ms），进一步容忍网络抖动
    tx_chan_cfg.dma_desc_num = 8;
    tx_chan_cfg.dma_frame_num = 512;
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

esp_err_t audio_play_pcm(const int16_t *samples, size_t count)
{
    if (!samples || count == 0 || !s_tx) return ESP_ERR_INVALID_ARG;
    if (xSemaphoreTake(s_tts_lock, portMAX_DELAY) != pdTRUE) {
        return ESP_ERR_INVALID_STATE;
    }

    static int16_t buffer[256];
    esp_err_t err = ESP_OK;
    for (size_t i = 0; i < count; i += 256) {
        size_t n = count - i;
        if (n > 256) n = 256;
        for (size_t j = 0; j < n; ++j) buffer[j] = scale_sample(samples[i + j]);
        err = write_samples(buffer, n);
        if (err != ESP_OK) break;
    }

    xSemaphoreGive(s_tts_lock);
    return err;
}

esp_err_t audio_play_tts(const char *text, const char *voice, bool stream)
{
    if (!text || !text[0] || !s_tx || !s_pcm_stream) return ESP_ERR_INVALID_ARG;
    // 同一时间只允许一路 TTS，避免两段音频混进同一个缓冲。
    if (xSemaphoreTake(s_tts_lock, 0) != pdTRUE) return ESP_ERR_INVALID_STATE;

    cJSON *root = cJSON_CreateObject();
    if (!root) {
        xSemaphoreGive(s_tts_lock);
        return ESP_ERR_NO_MEM;
    }
    cJSON_AddStringToObject(root, "text", text);
    cJSON_AddStringToObject(root, "format", "pcm");
    cJSON_AddNumberToObject(root, "sample_rate", AMP_SAMPLE_RATE);
    if (voice && voice[0]) {
        cJSON_AddStringToObject(root, "voice", voice);
    }
    char *body = cJSON_PrintUnformatted(root);
    cJSON_Delete(root);
    if (!body) {
        xSemaphoreGive(s_tts_lock);
        return ESP_ERR_NO_MEM;
    }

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
        xSemaphoreGive(s_tts_lock);
        return ESP_FAIL;
    }

    xStreamBufferReset(s_pcm_stream);
    s_stream_done = false;
    s_play_failed = false;
    // 剩余堆不足时自动回退到流式播放，避免整段缓冲把内存耗尽。
    bool use_stream = stream
        || heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT) < 180 * 1024;
    if (!stream && use_stream) {
        ESP_LOGW(TAG, "可用内存不足，本次改用流式播放");
    }
    s_full_mode = !use_stream;
    s_full_len = 0;

    // 流式模式：先启动播放任务，HTTP 一边收一边播。
    // 整段模式：先下载完，再启动播放任务统一播放。
    if (use_stream) {
        if (xTaskCreate(tts_play_task, "tts_play", 4096, NULL, 5, &s_play_task) != pdPASS) {
            s_play_task = NULL;
            esp_http_client_cleanup(client);
            free(body);
            xSemaphoreGive(s_tts_lock);
            return ESP_ERR_NO_MEM;
        }
    }

    esp_http_client_set_header(client, "Content-Type", "application/json");
    esp_http_client_set_post_field(client, body, (int)strlen(body));
    s_carry_valid = false;
    esp_err_t err = esp_http_client_perform(client);
    s_carry_valid = false;
    int status = esp_http_client_get_status_code(client);
    esp_http_client_cleanup(client);
    free(body);
    s_full_mode = false;

    if (!use_stream && err == ESP_OK && status == 200 && s_full_len > 0) {
        // 整段播放：数据已在内存，直接送播放任务。
        if (xTaskCreate(tts_play_task, "tts_play", 4096, NULL, 5, &s_play_task) == pdPASS) {
            push_samples((const int16_t *)s_full_buf, s_full_len / sizeof(int16_t));
        }
    }
    free(s_full_buf);
    s_full_buf = NULL;
    s_full_len = 0;
    s_full_cap = 0;

    // 通知播放任务收尾，并等缓冲里的音频播完。
    s_stream_done = true;
    for (int i = 0; i < 200 && s_play_task; ++i) {
        vTaskDelay(pdMS_TO_TICKS(50));
    }
    xSemaphoreGive(s_tts_lock);

    if (err != ESP_OK) {
        ESP_LOGW(TAG, "TTS 请求失败：%s", esp_err_to_name(err));
        return err;
    }
    if (status != 200) {
        ESP_LOGW(TAG, "TTS 返回 HTTP %d", status);
        return ESP_FAIL;
    }
    if (s_play_failed) {
        ESP_LOGW(TAG, "TTS 播放失败");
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
