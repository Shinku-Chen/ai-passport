#pragma once
#include "esp_err.h"
#include <stddef.h>
#include <stdint.h>
esp_err_t bsp_audio_init(void);
int stub_audio_init_calls(void);
int stub_audio_format_before_init(void);
void stub_audio_fail_init(int on);
void bsp_audio_set_volume(uint8_t percent);
int stub_audio_volume(void);
int stub_audio_volume_calls(void);
esp_err_t bsp_audio_set_format(uint32_t hz, uint8_t bits, uint8_t ch);
esp_err_t bsp_audio_write(const void *pcm, size_t bytes);
