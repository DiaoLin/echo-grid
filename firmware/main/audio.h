#pragma once

#include <stdbool.h>
#include <stddef.h>
#include "esp_err.h"

esp_err_t audio_init(void);
esp_err_t audio_read_leq(float *db, int window_ms);
esp_err_t audio_play_tts(const char *text, const char *voice);
void audio_set_volume(float volume);
