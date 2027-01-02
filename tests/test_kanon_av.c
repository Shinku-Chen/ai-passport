// tests/test_kanon_av.c -- Host regression for Kanon OP 670-frame/5fps/768-cue
// timeline, full OP dual-strip DMA pipeline, 8 kHz IMA ADPCM decode, and audio
// refill headroom model.
#include "air_audio.h"
#include "air_image.h"
#include "air_op_dma.h"
#include "air_pack.h"
#include "bsp_audio.h"
#include "esp_err.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Device audio/BSP stubs needed to link air_audio.c in host mode. */
esp_err_t bsp_audio_init(void) { return ESP_OK; }
esp_err_t bsp_audio_set_format(uint32_t hz, uint8_t bits, uint8_t ch) { (void)hz; (void)bits; (void)ch; return ESP_OK; }
void bsp_audio_set_volume(uint8_t percent) { (void)percent; }
esp_err_t bsp_audio_write(const void *pcm, size_t bytes) { (void)pcm; (void)bytes; return ESP_OK; }
BaseType_t xTaskCreate(void (*fn)(void *), const char *name, uint32_t stack, void *arg, int prio, TaskHandle_t *out)
{ (void)fn; (void)name; (void)stack; (void)arg; (void)prio; if (out) *out = NULL; return pdPASS; }
void vTaskDelay(unsigned ticks) { (void)ticks; }

static int g_fail;
#define CHECK(cond, ...) do { if (!(cond)) { fprintf(stderr, "FAIL: "); fprintf(stderr, __VA_ARGS__); fprintf(stderr, "\n"); g_fail++; } } while (0)

static const air_pack_t *g_pack;
static uint16_t g_canvas[AIR_CANVAS_W * AIR_CANVAS_H];

typedef struct {
    unsigned decodes, submits, drains, bad_geometry, bad_bswap, fails;
    uint16_t last_image;
} fake_io_t;

static bool f_begin(void *ctx) { fake_io_t *s = (fake_io_t *)ctx; return s != NULL; }
static bool f_decode(void *ctx, uint16_t image_index, uint16_t *canvas)
{
    fake_io_t *s = (fake_io_t *)ctx;
    s->decodes++; s->last_image = image_index;
    air_canvas_t c; memset(&c, 0, sizeof(c));
    if (!air_image_bind(&c, canvas)) { s->fails++; return false; }
    if (!air_image_op(&c, g_pack, image_index)) { s->fails++; return false; }
    return true;
}
static bool f_submit(void *ctx, int y, int rows, const uint16_t *pixels)
{
    fake_io_t *s = (fake_io_t *)ctx;
    const int strip = (int)(s->submits % AIR_OP_STRIP_COUNT);
    const int expect_y = AIR_OP_VIDEO_Y + strip * AIR_OP_STRIP_ROWS;
    if (y != expect_y || rows != AIR_OP_STRIP_ROWS || !pixels) s->bad_geometry++;
    if (pixels && y >= 0 && y < AIR_CANVAS_H) {
        const uint16_t expect = (uint16_t)((g_canvas[y * AIR_CANVAS_W] >> 8) | (g_canvas[y * AIR_CANVAS_W] << 8));
        if (pixels[0] != expect) s->bad_bswap++;
    }
    s->submits++;
    return true;
}
static bool f_drain(void *ctx, unsigned transfers, uint32_t timeout_ms)
{ (void)transfers; (void)timeout_ms; fake_io_t *s = (fake_io_t *)ctx; s->drains++; return true; }
static bool f_release(void *ctx) { return ctx != NULL; }

static uint64_t g_fnv;
static size_t g_pcm_samples;
static unsigned g_pcm_chunks;
static int32_t g_pcm_min, g_pcm_max;
static void fnv_byte(uint8_t b) { g_fnv ^= b; g_fnv *= 0x100000001b3ULL; }
static void pcm_cb(const int16_t *pcm, size_t count, void *ctx)
{
    (void)ctx;
    g_pcm_chunks++;
    for (size_t i = 0; i < count; ++i) {
        const uint16_t u = (uint16_t)pcm[i];
        fnv_byte((uint8_t)(u & 0xFFu));
        fnv_byte((uint8_t)(u >> 8));
        if ((int32_t)pcm[i] < g_pcm_min) g_pcm_min = pcm[i];
        if ((int32_t)pcm[i] > g_pcm_max) g_pcm_max = pcm[i];
    }
    g_pcm_samples += count;
}

typedef struct { int capacity_ms; int underrun_ms; int op_frames_done; int max_op_latency_ms; } sim_result_t;
static sim_result_t sim_audio(int desc_num, int op_work_ms, bool audio_preempts, int seconds, int loop_pause_ms)
{
    const int desc_ms = (BSP_I2S_DMA_FRAME_NUM / 8);
    const int capacity = desc_num * desc_ms;
    int dma = capacity, op_rem = 0;
    sim_result_t r; memset(&r, 0, sizeof(r)); r.capacity_ms = capacity;
    for (int t = 0; t < seconds * 1000; ++t) {
        if (op_work_ms > 0 && t > 0 && (t % 200) == 0) op_rem += op_work_ms;
        if (dma > 0) dma--; else r.underrun_ms++;
        const bool paused = (loop_pause_ms > 0 && (t % 1000) < loop_pause_ms);
        const bool space = dma <= capacity - desc_ms;
        if (paused) { if (op_rem > 0) op_rem--; }
        else if (audio_preempts) {
            if (space) dma += desc_ms;
            else if (op_rem > 0) { op_rem--; if (op_rem == 0) r.op_frames_done++; }
        } else {
            if (op_rem > 0) { op_rem--; if (op_rem == 0) r.op_frames_done++; }
            else if (space) dma += desc_ms;
        }
    }
    return r;
}

int main(int argc, char **argv)
{
    if (argc < 2) { fprintf(stderr, "usage: %s pack.bin\n", argv[0]); return 2; }
    FILE *f = fopen(argv[1], "rb"); if (!f) { fprintf(stderr, "pack open failed\n"); return 2; }
    fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
    unsigned char *blob = (unsigned char *)malloc((size_t)n);
    if (!blob || fread(blob, 1, (size_t)n, f) != (size_t)n) return 2;
    fclose(f);
    air_pack_t p; const char *err = NULL;
    if (!air_pack_open(&p, blob, (uint32_t)n, &err)) { fprintf(stderr, "pack: %s\n", err ? err : "?"); return 1; }
    g_pack = &p;

    // 1) OP cue timeline: 768 sampled cues at 5 fps -> 670 unique source keyframes.
    const air_op_t *op = air_op(&p);
    CHECK(op && op->count == 670 && op->fps == 5 && op->duration_ms == 153570, "OP meta 670/5fps/153570ms");
    CHECK(p.op_cue_count == 768, "OP cue count 768");
    CHECK(air_op_cue_ms(&p, 0) == 0, "first OP cue at 0 ms");
    CHECK(air_op_cue_ms(&p, 767) == 153400, "last OP cue at 153400 ms");
    uint16_t prev = 0, changes = 0;
    for (uint16_t k = 0; k < p.op_cue_count; ++k) {
        const uint32_t cue = air_op_cue_ms(&p, k);
        CHECK(cue == (uint32_t)k * 200u, "OP cue %u == %u ms", k, (unsigned)k * 200u);
        const uint16_t local = air_op_frame_at(&p, cue);
        if (k == 0) CHECK(local == 0, "OP first cue maps to frame 0");
        else CHECK(local >= prev, "OP frame monotonic");
        if (k > 0 && local != prev) {
            CHECK(local == prev + 1, "OP cue advances one unique frame (k=%u prev=%u local=%u)", k, prev, local);
            changes++;
        }
        prev = local;
    }
    CHECK(prev == 669 && changes == 669, "OP 670 unique frames from 768 cues (last=%u changes=%u)", prev, changes);
    CHECK(air_op_frame_at(&p, op->duration_ms) == 669, "OP end clamps to last frame 669");
    for (uint32_t ms = 0; ms <= op->duration_ms; ms += 50) {
        const uint16_t a = air_op_frame_at(&p, ms);
        const uint16_t b = air_op_frame_at(&p, ms + 50 <= op->duration_ms ? ms + 50 : ms);
        CHECK(a <= b && a < 670, "OP 50ms monotonic at %u", (unsigned)ms);
    }
    printf("OP_TIMELINE frames=%u cues=%u fps=5 duration_ms=%u last_cue_ms=%u\n",
           (unsigned)op->count, (unsigned)p.op_cue_count, (unsigned)op->duration_ms,
           (unsigned)air_op_cue_ms(&p, (uint16_t)(p.op_cue_count - 1)));

    // 2) Full OP strip pipeline over all 670 unique frames.
    fake_io_t io; memset(&io, 0, sizeof(io));
    air_op_dma_io_t dio = { .ctx = &io, .begin = f_begin, .decode = f_decode, .submit = f_submit,
                            .drain = f_drain, .release = f_release };
    air_op_dma_t dma; memset(&dma, 0, sizeof(dma));
    CHECK(air_op_dma_begin(&dma, op, (uint16_t)op->first_image, g_canvas, &dio), "OP dma begin");
    CHECK(air_op_dma_frames_submitted(&dma) == 1, "OP begin submits first frame");
    for (uint16_t k = 1; k < op->count; ++k) {
        if (!air_op_dma_advance(&dma, k)) { CHECK(false, "OP advance frame %u", k); break; }
    }
    CHECK(air_op_dma_end(&dma, 200), "OP dma end");
    CHECK(io.decodes == 670, "OP decoded 670 frames (got %u)", io.decodes);
    CHECK(io.submits == 670u * AIR_OP_STRIP_COUNT, "OP submitted %u strips (got %u)", 670u * AIR_OP_STRIP_COUNT, io.submits);
    CHECK(io.fails == 0 && io.bad_geometry == 0 && io.bad_bswap == 0, "OP strips geometry/bswap/decode clean (fails=%u geom=%u bswap=%u)", io.fails, io.bad_geometry, io.bad_bswap);
    CHECK(air_op_dma_frames_submitted(&dma) == 670 && air_op_dma_decode_failures(&dma) == 0, "OP stats 670/0");
    CHECK(io.last_image == (uint16_t)(op->first_image + 669), "OP last image index");

    // 3) 8 kHz mono IMA ADPCM full-track decode via firmware chunk decoder.
    struct { uint8_t kind; size_t samples; uint32_t chunks; uint32_t blocks; uint64_t fnv; } tracks[2] = {
        { 0, 497u * 2048u, 497u * 4u, 497u, 0x27a1fd99c0b796f8ull },
        { 1, 600u * 2048u, 600u * 4u, 600u, 0xaa1981c9b8202526ull },
    };
    for (int i = 0; i < 2; ++i) {
        const air_audio_t *t = air_audio(&p, tracks[i].kind);
        CHECK(t && t->rate == 8000 && t->channels == 1, "track %d is 8k mono", i);
        CHECK(t && t->len == tracks[i].blocks * 1028u, "track %d blocks*1028", i);
        g_fnv = 0xcbf29ce484222325ULL; g_pcm_samples = 0; g_pcm_chunks = 0; g_pcm_min = 32767; g_pcm_max = -32768;
        CHECK(air_audio_host_decode_track(&p, tracks[i].kind, pcm_cb, NULL, &g_pcm_samples, &g_pcm_chunks), "decode track %d", i);
        CHECK(g_pcm_samples == tracks[i].samples, "track %d samples %zu != %zu", i, g_pcm_samples, tracks[i].samples);
        CHECK(g_pcm_chunks == tracks[i].chunks, "track %d chunks %u != %u", i, g_pcm_chunks, tracks[i].chunks);
        CHECK(g_pcm_min >= -32768 && g_pcm_max <= 32767 && g_pcm_max > g_pcm_min, "track %d PCM range", i);
        CHECK(g_fnv == tracks[i].fnv, "track %d PCM checksum %016llx != %016llx", i, (unsigned long long)g_fnv, (unsigned long long)tracks[i].fnv);
        printf("AUDIO track=%u rate=8000 samples=%zu chunks=%u duration_ms=%zu fnv=%016llx\n",
               tracks[i].kind, g_pcm_samples, g_pcm_chunks, g_pcm_samples / 8u, (unsigned long long)g_fnv);
    }
    {
        const size_t op_audio_ms = (600u * 2048u) / 8u;
        CHECK(op_audio_ms >= op->duration_ms, "OP audio covers OP video duration");
        CHECK(op_audio_ms - op->duration_ms <= 300u, "OP audio/video duration delta <= 300 ms (got %zu ms)", op_audio_ms - op->duration_ms);
        CHECK(512u * 1000u / 8000u == 64u, "ADPCM chunk 512 samples = 64 ms");
        CHECK(4u * 512u == 2048u && 2048u * 1000u / 8000u == 256u, "ADPCM block 2048 samples = 256 ms");
        printf("OP_SYNC frames=670 fps=5 frame_ms=200 last_cue_ms=%u duration_ms=%u audio_ms=%zu delta_ms=%zu\n",
               air_op_cue_ms(&p, 767), (unsigned)op->duration_ms, op_audio_ms, op_audio_ms - op->duration_ms);
    }

    // 4) Audio refill / underrun model (30 ms per descriptor at 8 kHz mono).
    CHECK(BSP_I2S_DMA_DESC_NUM == 6 && BSP_I2S_DMA_FRAME_NUM == 240, "BSP I2S 6 x 240 config");
    const sim_result_t old_bad = sim_audio(4, 150, false, 4, 0);
    const sim_result_t new_preempt = sim_audio(BSP_I2S_DMA_DESC_NUM, 150, true, 4, 0);
    const sim_result_t new_long_preempt = sim_audio(BSP_I2S_DMA_DESC_NUM, 240, true, 4, 0);
    const sim_result_t new_buffer_only = sim_audio(BSP_I2S_DMA_DESC_NUM, 150, false, 4, 0);
    const sim_result_t new_loop_gap = sim_audio(BSP_I2S_DMA_DESC_NUM, 0, true, 4, 30);
    printf("UNDERRUN_MODEL old(4desc=120ms,prio4,150msOP)=%dms new(6desc=180ms,prio6,150msOP)=%dms "
           "new(240msOP)=%dms new(no-preempt,150msOP)=%dms loopGap30=%dms\n",
           old_bad.underrun_ms, new_preempt.underrun_ms, new_long_preempt.underrun_ms,
           new_buffer_only.underrun_ms, new_loop_gap.underrun_ms);
    CHECK(old_bad.capacity_ms == 120 && old_bad.underrun_ms > 0, "old 120ms/prio4 model reproduces underrun");
    CHECK(new_preempt.capacity_ms == 180 && new_preempt.underrun_ms == 0, "new 180ms/prio6 model no underrun under 150ms OP work");
    CHECK(new_long_preempt.underrun_ms == 0, "new prio6 model no underrun under 240ms OP work");
    CHECK(new_buffer_only.underrun_ms == 0, "new 180ms buffer alone survives 150ms non-preemptible OP work");
    CHECK(new_loop_gap.underrun_ms == 0, "30ms BGM loop pause within 180ms buffer");

    if (g_fail) { fprintf(stderr, "FAILURES: %d\n", g_fail); free(blob); return 1; }
    printf("KANON_AV_TESTS_OK\n");
    free(blob); return 0;
}
