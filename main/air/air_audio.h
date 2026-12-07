// main/air/air_audio.h —— 标题曲 / OP 音频的 IMA ADPCM 播放。
#pragma once

#include "air_pack.h"

#include <stdbool.h>
#include <stdint.h>

bool air_audio_init(void);
void air_audio_play(const air_pack_t *pack, uint8_t kind, bool loop, uint8_t volume);
void air_audio_stop(void);
bool air_audio_playing(void);
void air_audio_set_volume(uint8_t volume);