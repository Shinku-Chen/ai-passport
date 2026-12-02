// Offline two-track IMA ADPCM playback. No network or Opus runtime is required.
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define RELIEF_MEDIA_BLOCK_BYTES 132u
#define RELIEF_MEDIA_BLOCK_SAMPLES 256u
typedef struct {
    const char *name;
    uint32_t duration_ms, sample_rate;
    uint32_t data_offset, data_size;
} relief_media_track_t;

bool relief_media_init(const uint8_t *script, size_t script_size,
                     const uint8_t *images, size_t image_size);
bool relief_media_play(uint32_t track);
// Also starts the opening's timestamped frame sequence. Call tick under the
// LVGL lock; the audio worker never accesses LVGL or the image decoder.
bool relief_media_play_op(uint32_t track);
void relief_media_stop(void);
// Stops worker before releasing its data. False means it has not exited yet;
// callers must preserve source packages and retry rather than freeing live data.
bool relief_media_deinit(void);
bool relief_media_is_playing(void);
uint32_t relief_media_current_track(void);
uint32_t relief_media_position_ms(void);
uint32_t relief_media_track_count(void);
bool relief_media_track_info(uint32_t track, relief_media_track_t *out);
bool relief_media_failed(void);
void relief_media_tick(void);
typedef struct {
    uint32_t blocks, samples;
    uint32_t write_gap_max_us, write_max_us, write_total_us, wall_ms;
    uint32_t frames, frame_gap_max_us;
    uint32_t end_reason;   // 1 natural, 2 stopped, 3 failed
} relief_media_stats_t;
bool relief_media_stats(relief_media_stats_t *out);

// Shared production block decoder, independent of ESP-IDF and host-testable.
bool relief_media_decode_block(const uint8_t *src, size_t len,
                             int16_t pcm[RELIEF_MEDIA_BLOCK_SAMPLES]);
#ifdef RELIEF_MEDIA_HOST
// Consume the next real ADPCM block without a hardware I2S sink.
size_t relief_media_test_pump(int16_t pcm[RELIEF_MEDIA_BLOCK_SAMPLES]);
#endif
