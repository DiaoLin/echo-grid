#pragma once

#include <stdbool.h>
#include <stddef.h>
#include "esp_err.h"

esp_err_t audio_init(void);
esp_err_t audio_read_leq(float *db, int window_ms);
// stream=true 边收边播；stream=false 整段下载到内存后再播放（短提示音更稳）。
esp_err_t audio_play_tts(const char *text, const char *voice, bool stream);
// 播放一段已在内存（如 flash 常量区）的 16-bit PCM。
esp_err_t audio_play_pcm(const int16_t *samples, size_t count);
void audio_set_volume(float volume);
