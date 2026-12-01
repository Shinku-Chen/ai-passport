// main/aoitori/aoitori_audio.h —— libopus 解码任务 + I2S 输出。
#pragma once

#include "aoitori_pack.h"

#include <stdbool.h>
#include <stdint.h>

#define AOI_AUDIO_NONE (-1)
#define AOI_AUDIO_TITLE 0
#define AOI_AUDIO_TRUE 1
#define AOI_AUDIO_OP 2

bool aoi_audio_init(aoi_pack_t *pk);
bool aoi_audio_play(int track, bool loop);
bool aoi_audio_stop(void);
bool aoi_audio_shutdown(void);
int aoi_audio_track(void);
bool aoi_audio_fault(void);
void aoi_audio_clear_fault(void);
bool aoi_audio_pending(void);
bool aoi_audio_playing(void);
uint32_t aoi_audio_samples(void);
uint32_t aoi_audio_packets(void);
uint32_t aoi_audio_last_decode_us(void);
