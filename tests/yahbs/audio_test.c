// tests/yahbs/audio_test.c —— 真 pack + 真 Ogg/Opus 固定点解码 + 真音频 owner，桩仅限 sink。
#include "bsp_audio.h"
#include "yahbs_audio.h"
#include "yahbs_pack.h"
#include "opus.h"

#include <math.h>
#include <pthread.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static uint32_t g_fail;
#define CHECK(cond, ...) do { if (!(cond)) { \
    fprintf(stderr, "FAIL %s:%d: ", __FILE__, __LINE__); \
    fprintf(stderr, __VA_ARGS__); fprintf(stderr, "\n"); g_fail++; } } while (0)

static uint8_t g_pack[8 * 1024 * 1024];
static uint32_t g_rate, g_bits, g_ch;
static volatile int g_writes;
static volatile int g_fail_after;
static volatile int g_nonzero;
static volatile int g_clipped;
static volatile int g_wrong_bytes;
static pthread_mutex_t g_sink_lock = PTHREAD_MUTEX_INITIALIZER;


esp_err_t bsp_audio_init(void) { return ESP_OK; }

esp_err_t bsp_audio_set_format(uint32_t hz, uint8_t bits, uint8_t ch)
{
    g_rate = hz; g_bits = bits; g_ch = ch;
    return ESP_OK;
}

esp_err_t bsp_audio_write(const void *pcm, size_t bytes)
{
    pthread_mutex_lock(&g_sink_lock);
    int n = g_writes++;
    if (g_fail_after >= 0 && n >= g_fail_after) {
        pthread_mutex_unlock(&g_sink_lock);
        return ESP_FAIL;
    }
    if (bytes != 480) g_wrong_bytes++;
    const int16_t *p = pcm;
    for (size_t i = 0; i < bytes / 2; i++) {
        if (p[i]) g_nonzero++;
        if (p[i] == 32767 || p[i] == -32768) g_clipped++;
    }
    pthread_mutex_unlock(&g_sink_lock);
    return ESP_OK;
}

void bsp_audio_set_volume(uint8_t percent) { (void)percent; }

static uint32_t asset(const char *name)
{
    uint32_t id = 0;
    if (!yahbs_pack_find_asset(name, &id)) {
        fprintf(stderr, "missing asset %s\n", name);
        exit(2);
    }
    return id;
}

static void wait_ms(int ms) { usleep((useconds_t)ms * 1000); }

int main(int argc, char **argv)
{
    if (argc < 2) { fprintf(stderr, "usage: %s pack\n", argv[0]); return 2; }
    FILE *f = fopen(argv[1], "rb");
    if (!f) { perror("pack"); return 2; }
    size_t n = fread(g_pack, 1, sizeof(g_pack), f);
    fclose(f);
    char err[160] = {0};
    CHECK(yahbs_pack_load(g_pack, (uint32_t)n, err, sizeof(err)), "pack: %s", err);
    uint32_t bgm = asset("daily.mp3");
    uint32_t rain = asset("rain.mp3");
    uint32_t notify = asset("notify.mp3");
    yahbs_asset_t a_bgm, a_rain, a_se;
    yahbs_pack_asset(bgm, &a_bgm);
    yahbs_pack_asset(rain, &a_rain);
    yahbs_pack_asset(notify, &a_se);

    printf("opus_decoder_get_size(1)=%d\n", opus_decoder_get_size(1));
    g_fail_after = -1;
    CHECK(yahbs_audio_init(70), "audio init");
    wait_ms(30);
    CHECK(g_rate == 24000 && g_bits == 16 && g_ch == 1, "sink format %u/%u/%u",
          (unsigned)g_rate, (unsigned)g_bits, (unsigned)g_ch);

    CHECK(yahbs_audio_play_bgm((int32_t)bgm, 0, 100), "play bgm");
    CHECK(yahbs_audio_play_amb((int32_t)rain, 60, 0), "play rain");
    CHECK(yahbs_audio_play_se((int32_t)notify, 100), "play notify");
    wait_ms(400);

    yahbs_audio_ch_t st[3];
    yahbs_audio_status(&st[0], &st[1], &st[2]);
    printf("status bgm=%u/%u rain=%u/%u se=%u/%u writes=%d nz=%d clip=%d\n",
           st[0].state, (unsigned)st[0].played, st[1].state, (unsigned)st[1].played,
           st[2].state, (unsigned)st[2].played, g_writes, g_nonzero, g_clipped);
    CHECK(st[0].state == YAHBS_AUDIO_PLAYING, "bgm playing (state %u)", st[0].state);
    CHECK(st[1].state == YAHBS_AUDIO_PLAYING, "rain playing (state %u)", st[1].state);
    CHECK(st[2].state == YAHBS_AUDIO_PLAYING || st[2].state == YAHBS_AUDIO_IDLE,
          "se playing/idle (state %u)", st[2].state);
    CHECK(st[0].ack_started && st[1].ack_started, "start ACK after written block");
    CHECK(st[0].played > 0 && st[0].played <= a_bgm.samples, "bgm samples %u/%u",
          (unsigned)st[0].played, (unsigned)a_bgm.samples);
    CHECK(st[1].played > 0 && st[1].played <= a_rain.samples, "rain samples");
    CHECK(g_writes >= 30, "writes %d", g_writes);
    CHECK(g_nonzero > 5000, "non-silent samples %d", g_nonzero);
    CHECK(g_wrong_bytes == 0, "tick frame bytes");
    CHECK(g_clipped < 50, "clipping %d", g_clipped);

    // Boundary: cancel a channel after its first sink block was already
    // accepted. Samples already in the sink are not rewound, but the owner must
    // stop producing and must not publish a late next block.
    uint32_t bgm_token = yahbs_audio_gen(0);
    uint8_t bgm_ch = 0;
    uint32_t bgm_played = st[0].played;
    CHECK(bgm_token != 0 && yahbs_audio_cancel(&bgm_token, &bgm_ch, 1),
          "cancel after sink");
    wait_ms(30);
    yahbs_audio_status(&st[0], NULL, NULL);
    CHECK(st[0].state == YAHBS_AUDIO_IDLE, "canceled bgm idle (%u)", st[0].state);
    uint32_t held = st[0].played;
    wait_ms(30);
    yahbs_audio_status(&st[0], NULL, NULL);
    CHECK(st[0].played == held, "canceled bgm produces no more samples");
    (void)bgm_played;

    // Stop the ambience channel; its samples must stop being produced.
    CHECK(yahbs_audio_stop_amb(100), "stop rain");
    wait_ms(260);
    yahbs_audio_status(&st[0], &st[1], &st[2]);
    CHECK(st[1].state == YAHBS_AUDIO_IDLE, "rain idle after stop (%u)", st[1].state);
    CHECK(st[1].ack_stopped, "stop ACK for rain");
    uint32_t rain_played = st[1].played;
    wait_ms(120);
    yahbs_audio_status(&st[0], &st[1], &st[2]);
    CHECK(st[1].played == rain_played, "stopped channel produces no more samples");

    // Transactional write failure: samples are not committed, app sees ERROR.
    g_fail_after = g_writes;
    CHECK(yahbs_audio_play_se((int32_t)notify, 100), "play notify 2");
    wait_ms(150);
    const char *fault = yahbs_audio_take_fault();
    yahbs_audio_status(&st[0], &st[1], &st[2]);
    printf("fault=%s state=%u\n", fault ? fault : "(none)", st[2].state);
    CHECK(fault != NULL, "write failure surfaced");
    CHECK(st[2].state == YAHBS_AUDIO_ERROR, "se error state %u", st[2].state);

    if (g_fail) {
        fprintf(stderr, "%u failure(s)\n", (unsigned)g_fail);
        return 1;
    }
    printf("OK\n");
    return 0;
}
