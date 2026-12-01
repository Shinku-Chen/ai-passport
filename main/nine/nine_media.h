// Offline Ogg Opus playback with a single owner for decoder and sink.
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define NINE_MEDIA_BLOCK_BYTES 132u
#define NINE_MEDIA_BLOCK_SAMPLES 256u

typedef struct {
    const char *name;
    uint32_t duration_ms, sample_rate, channels;
    uint32_t data_offset, data_size;
    uint32_t pre_skip, valid_samples, container_granule;
    uint32_t max_packet, max_frame_samples, serial;
    uint32_t kind;              // 0 Opus Ogg, 1 v1 IMA ADPCM
    bool loop;
} nine_media_track_t;

bool nine_media_init(const uint8_t *script, size_t script_size,
                     const uint8_t *images, size_t image_size);
// Returns true only after the first valid PCM was accepted by the sink and the
// generation was still current. A false result is a visible start failure.
bool nine_media_play(uint32_t track);
bool nine_media_play_op(uint32_t track);
// Waits for the owner to release decoder/sink state. False means no ACK.
bool nine_media_stop(void);
bool nine_media_wait_stopped(uint32_t timeout_ms);
bool nine_media_deinit(void);
bool nine_media_is_playing(void);
bool nine_media_started(void);
bool nine_media_failed(void);
uint32_t nine_media_current_track(void);
uint32_t nine_media_position_ms(void);
uint32_t nine_media_submitted_samples(void);
uint32_t nine_media_completed_loops(void);
uint32_t nine_media_track_count(void);
bool nine_media_track_info(uint32_t track, nine_media_track_t *out);
// Compatibility only: update audio/opening status, never render OP frames.
void nine_media_tick(void);

// Shared production IMA block decoder (v1 packs), independent of ESP-IDF.
bool nine_media_decode_block(const uint8_t *src, size_t len,
                             int16_t pcm[NINE_MEDIA_BLOCK_SAMPLES]);
#ifdef NINE_MEDIA_HOST
size_t nine_media_test_pump(int16_t pcm[NINE_MEDIA_BLOCK_SAMPLES]);
void nine_media_test_advance(uint32_t ms);
void nine_media_test_fail(int fail);
// Test-only explicit deadlines; the same production paths use these values.
void nine_media_test_set_timeouts(uint32_t start_ms, uint32_t stop_ms);
bool nine_media_owner_busy(void);
#endif
