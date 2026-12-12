#pragma once

#include <stddef.h>
#include <stdint.h>

// 告警提示音：「警告，环境噪声过大，请注意。」16kHz/16-bit/单声道。
extern const int16_t alert_pcm[];
extern const size_t alert_pcm_samples;
