// tests/yahbs/stubs/bsp_audio.h —— host sink boundary.
#pragma once
#include "esp_err.h"
#include <stddef.h>
#include <stdint.h>

esp_err_t bsp_audio_init(void);
esp_err_t bsp_audio_set_format(uint32_t hz, uint8_t bits, uint8_t ch);
esp_err_t bsp_audio_write(const void *pcm, size_t bytes);
void bsp_audio_set_volume(uint8_t percent);
