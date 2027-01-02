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

#ifdef AIR_AUDIO_HOST
typedef void (*air_audio_host_pcm_cb)(const int16_t *pcm, size_t count, void *ctx);
// Decode a whole track through the same chunk decoder as the firmware task
// (512-sample chunks) and feed every chunk to cb. Returns false for bad input.
bool air_audio_host_decode_track(const air_pack_t *pack, uint8_t kind,
                                 air_audio_host_pcm_cb cb, void *ctx,
                                 size_t *out_samples, uint32_t *out_chunks);
#endif