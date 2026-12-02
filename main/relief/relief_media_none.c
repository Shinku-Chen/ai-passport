// No-media build: every audio/OP entry point is a bounded no-op.
#include "relief_media.h"
#include <string.h>

bool relief_media_init(const uint8_t *script, size_t script_size,
                       const uint8_t *images, size_t image_size)
{
    (void)script; (void)script_size; (void)images; (void)image_size;
    return true;
}

bool relief_media_play(uint32_t track) { (void)track; return false; }
bool relief_media_play_op(uint32_t track) { (void)track; return false; }
void relief_media_stop(void) { }
bool relief_media_deinit(void) { return true; }
bool relief_media_is_playing(void) { return false; }
uint32_t relief_media_current_track(void) { return 0xffffffffu; }
uint32_t relief_media_position_ms(void) { return 0; }
uint32_t relief_media_track_count(void) { return 0; }
bool relief_media_track_info(uint32_t track, relief_media_track_t *out)
{
    (void)track; (void)out; return false;
}
bool relief_media_failed(void) { return false; }
void relief_media_tick(void) { }
bool relief_media_stats(relief_media_stats_t *out)
{
    if (out) memset(out, 0, sizeof(*out));
    return true;
}
bool relief_media_decode_block(const uint8_t *src, size_t len,
                               int16_t pcm[RELIEF_MEDIA_BLOCK_SAMPLES])
{
    (void)src; (void)len; (void)pcm; return false;
}
#ifdef RELIEF_MEDIA_HOST
size_t relief_media_test_pump(int16_t pcm[RELIEF_MEDIA_BLOCK_SAMPLES])
{
    (void)pcm; return 0;
}
#endif
