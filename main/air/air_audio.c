// main/air/air_audio.c —— 8 kHz 单声道 IMA ADPCM 流式播放（音频速率由 pack 提供）。
#include "air_audio.h"

#include "bsp_audio.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#ifndef AIR_AUDIO_HOST
#include "esp_timer.h"
#endif

#include <string.h>

static const char *TAG = "air_audio";

#define BLOCK_SAMPLES 2048
#define BLOCK_BYTES 1024
// Decode/write the 2048-sample ADPCM block in 512-sample chunks so the PCM
// staging buffer is only 1 KiB instead of 4 KiB. Predictor/index carry across
// chunks; format and audio output stay identical.
#define PCM_CHUNK_SAMPLES 512
// Keep audio refill above input_task (5) and taskLVGL (4): OP frame decode
// and 15-strip display submission run in input_task and must not starve the
// I2S feed. The task blocks in bsp_audio_write when DMA is full, so a higher
// priority only preempts for tiny ADPCM decode/write slices.
#define AUDIO_TASK_PRIORITY 6
#define AUDIO_LATE_GAP_MS 80u
#define AUDIO_STATS_PERIOD_BLOCKS 128u

static const int step_table[89] = {
    7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50, 55,
    60, 66, 73, 80, 88, 97, 107, 118, 130, 143, 157, 173, 190, 209, 230, 253, 279, 307,
    337, 371, 408, 449, 494, 544, 598, 658, 724, 796, 876, 963, 1060, 1166, 1282, 1411,
    1552, 1707, 1878, 2066, 2272, 2499, 2749, 3024, 3327, 3660, 4026, 4428, 4871, 5358,
    5894, 6484, 7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899, 15289, 16818, 18500,
    20350, 22385, 24623, 27086, 29794, 32767,
};

static const int index_table[16] = {-1, -1, -1, -1, 2, 4, 6, 8,
                                    -1, -1, -1, -1, 2, 4, 6, 8};

#ifdef AIR_AUDIO_HOST
#define AUDIO_LOCK() ((void)0)
#define AUDIO_UNLOCK() ((void)0)
#else
static portMUX_TYPE s_lock = portMUX_INITIALIZER_UNLOCKED;
#define AUDIO_LOCK() taskENTER_CRITICAL(&s_lock)
#define AUDIO_UNLOCK() taskEXIT_CRITICAL(&s_lock)
#endif

static TaskHandle_t s_task;
static volatile bool s_playing;
static volatile bool s_loop;
static volatile uint8_t s_kind;
static volatile uint8_t s_volume = 70;
static volatile uint32_t s_generation;
static const air_pack_t *s_pack;
static int16_t s_pcm[PCM_CHUNK_SAMPLES];

typedef struct {
    const air_pack_t *pack;
    uint8_t kind;
    bool loop;
    bool playing;
    uint8_t volume;
    uint32_t generation;
} audio_snapshot_t;

#ifdef AIR_AUDIO_HOST
typedef struct {
    const air_pack_t *pack;
    uint8_t kind;
    bool loop;
    bool playing;
    uint8_t volume;
    uint32_t generation;
} air_audio_host_state_t;
#endif

static void audio_snapshot(audio_snapshot_t *out)
{
    AUDIO_LOCK();
    out->pack = s_pack;
    out->kind = s_kind;
    out->loop = s_loop;
    out->playing = s_playing;
    out->volume = s_volume;
    out->generation = s_generation;
    AUDIO_UNLOCK();
}

static bool audio_block_is_current(uint32_t generation)
{
    bool current;
    AUDIO_LOCK();
    current = s_playing && s_generation == generation;
    AUDIO_UNLOCK();
    return current;
}

static int64_t audio_now_us(void)
{
#ifdef AIR_AUDIO_HOST
    return 0;
#else
    return esp_timer_get_time();
#endif
}

typedef struct {
    bool active;
    uint8_t kind;
    uint32_t generation;
    uint32_t blocks;
    uint32_t chunks;
    uint32_t late_gaps;
    uint32_t write_errors;
    uint32_t max_gap_ms;
    uint32_t max_write_ms;
    int64_t last_write_end_us;
    bool have_last;
} audio_stats_t;

static void audio_log_stats(const char *event, const audio_stats_t *st,
                            uint8_t kind, uint16_t rate, bool loop)
{
#ifndef AIR_AUDIO_HOST
    ESP_LOGI(TAG,
             "audio %s kind=%u rate=%u loop=%d blocks=%u chunks=%u "
             "late_gaps=%u max_gap_ms=%u max_write_ms=%u write_err=%u",
             event, (unsigned)kind, (unsigned)rate, loop ? 1 : 0,
             (unsigned)st->blocks, (unsigned)st->chunks,
             (unsigned)st->late_gaps, (unsigned)st->max_gap_ms,
             (unsigned)st->max_write_ms, (unsigned)st->write_errors);
#else
    (void)event; (void)st; (void)kind; (void)rate; (void)loop;
#endif
}

static void decode_chunk(const uint8_t *nibbles, int sample_offset, int count,
                         int32_t *predictor, int *index, int16_t *pcm)
{
    for (int i = 0; i < count; ++i) {
        const int si = sample_offset + i;
        const uint8_t b = nibbles[si >> 1];
        const uint8_t nib = (si & 1) ? (b & 0x0F) : (b >> 4);
        const int step = step_table[*index];
        int diff = step >> 3;
        if (nib & 4) diff += step;
        if (nib & 2) diff += step >> 1;
        if (nib & 1) diff += step >> 2;
        *predictor += (nib & 8) ? -diff : diff;
        if (*predictor > 32767) *predictor = 32767;
        if (*predictor < -32768) *predictor = -32768;
        *index += index_table[nib & 7];
        if (*index < 0) *index = 0;
        if (*index > 88) *index = 88;
        pcm[i] = (int16_t)*predictor;
    }
}

static void audio_finish(uint32_t generation)
{
    AUDIO_LOCK();
    if (s_generation == generation) {
        s_playing = false;
    }
    AUDIO_UNLOCK();
}

static void audio_task(void *arg)
{
    (void)arg;
    audio_stats_t st;
    memset(&st, 0, sizeof(st));
    for (;;) {
        audio_snapshot_t req;
        audio_snapshot(&req);
        if (!req.playing) {
            if (st.active) {
                audio_log_stats("end", &st, st.kind, 0, req.loop);
                st.active = false;
            }
            vTaskDelay(pdMS_TO_TICKS(20));
            continue;
        }
        const air_audio_t *track = req.pack ? air_audio(req.pack, req.kind) : NULL;
        if (!req.pack || !track || track->len < 4) {
            audio_finish(req.generation);
            continue;
        }
        if (!st.active || st.generation != req.generation || st.kind != req.kind) {
            memset(&st, 0, sizeof(st));
            st.active = true;
            st.kind = req.kind;
            st.generation = req.generation;
            ESP_LOGI(TAG, "audio start kind=%u rate=%u loop=%d bytes=%u priority=%d",
                     (unsigned)req.kind, (unsigned)track->rate, req.loop ? 1 : 0,
                     (unsigned)track->len, AUDIO_TASK_PRIORITY);
        }
        (void)bsp_audio_set_format(track->rate, 16, 1);
        bsp_audio_set_volume(req.volume);
        const uint8_t *data = req.pack->imgdata + track->off;
        uint32_t pos = 0;
        bool interrupted = false;
        bool write_failed = false;
        while (pos + 4 + BLOCK_BYTES <= track->len) {
            if (!audio_block_is_current(req.generation)) {
                interrupted = true;
                break;
            }
            const uint8_t *h = data + pos;
            int32_t predictor = (int16_t)(h[0] | ((uint16_t)h[1] << 8));
            int index = h[2] & 0x7F;
            if (index > 88) index = 88;
            const uint8_t *nibbles = h + 4;
            int decoded = 0;
            while (decoded < BLOCK_SAMPLES && !interrupted) {
                int count = BLOCK_SAMPLES - decoded;
                if (count > PCM_CHUNK_SAMPLES) count = PCM_CHUNK_SAMPLES;
                decode_chunk(nibbles, decoded, count, &predictor, &index, s_pcm);
                const int64_t w0 = audio_now_us();
                if (st.have_last) {
                    const uint32_t gap = (uint32_t)((w0 - st.last_write_end_us) / 1000);
                    if (gap > st.max_gap_ms) st.max_gap_ms = gap;
                    if (gap > AUDIO_LATE_GAP_MS) st.late_gaps++;
                }
                const esp_err_t werr = bsp_audio_write(s_pcm, (size_t)count * sizeof(int16_t));
                const int64_t w1 = audio_now_us();
                const uint32_t wms = (uint32_t)((w1 - w0) / 1000);
                if (wms > st.max_write_ms) st.max_write_ms = wms;
                st.last_write_end_us = w1;
                st.have_last = true;
                st.chunks++;
                if (werr != ESP_OK) {
                    st.write_errors++;
                    ESP_LOGW(TAG, "I2S 写入失败，停止播放 (err=%d)", (int)werr);
                    audio_finish(req.generation);
                    write_failed = true;
                    interrupted = true;
                    break;
                }
                decoded += count;
                if (!audio_block_is_current(req.generation)) {
                    interrupted = true;
                    break;
                }
            }
            if (interrupted) break;
            pos += 4 + BLOCK_BYTES;
            st.blocks++;
            if ((st.blocks % AUDIO_STATS_PERIOD_BLOCKS) == 0u) {
                audio_log_stats("stats", &st, req.kind, track->rate, req.loop);
            }
        }
        if (interrupted) {
            audio_log_stats(write_failed ? "error" : "switch", &st, req.kind, track->rate, req.loop);
            st.active = false;
            continue;
        }
        if (audio_block_is_current(req.generation) && req.loop) {
            audio_log_stats("loop", &st, req.kind, track->rate, req.loop);
            vTaskDelay(pdMS_TO_TICKS(30));
            continue;
        }
        const bool still_current = audio_block_is_current(req.generation);
        audio_log_stats(still_current ? "done" : "switch", &st, req.kind, track->rate, req.loop);
        st.active = false;
        audio_finish(req.generation);
    }
}

bool air_audio_init(void)
{
    if (s_task) return true;
    if (bsp_audio_init() != ESP_OK) {
        ESP_LOGW(TAG, "音频初始化失败，静音运行");
        return false;
    }
    if (xTaskCreate(audio_task, "air_audio", 4096, NULL, AUDIO_TASK_PRIORITY, &s_task) != pdPASS) {
        ESP_LOGE(TAG, "音频任务创建失败");
        s_task = NULL;
        return false;
    }
    ESP_LOGI(TAG, "音频任务已启动 (priority=%d)", AUDIO_TASK_PRIORITY);
    return true;
}

void air_audio_play(const air_pack_t *pack, uint8_t kind, bool loop, uint8_t volume)
{
    if (!pack || kind >= pack->meta.audio_count) return;
    AUDIO_LOCK();
    s_volume = volume;
    s_pack = pack;
    s_kind = kind;
    s_loop = loop;
    s_playing = true;
    s_generation++;
    AUDIO_UNLOCK();
}

void air_audio_stop(void)
{
    AUDIO_LOCK();
    s_playing = false;
    s_loop = false;
    s_generation++;
    AUDIO_UNLOCK();
}

bool air_audio_playing(void)
{
    bool playing;
    AUDIO_LOCK();
    playing = s_playing;
    AUDIO_UNLOCK();
    return playing;
}

void air_audio_set_volume(uint8_t volume)
{
    volume = volume > 100 ? 100 : volume;
    AUDIO_LOCK();
    s_volume = volume;
    AUDIO_UNLOCK();
    bsp_audio_set_volume(volume);
}

#ifdef AIR_AUDIO_HOST
void air_audio_host_reset(void)
{
    AUDIO_LOCK();
    s_pack = NULL;
    s_kind = 0;
    s_loop = false;
    s_playing = false;
    s_volume = 70;
    s_generation = 0;
    AUDIO_UNLOCK();
}

air_audio_host_state_t air_audio_host_state(void)
{
    audio_snapshot_t snap;
    air_audio_host_state_t st;
    audio_snapshot(&snap);
    st.pack = snap.pack;
    st.kind = snap.kind;
    st.loop = snap.loop;
    st.playing = snap.playing;
    st.volume = snap.volume;
    st.generation = snap.generation;
    return st;
}

bool air_audio_host_generation_valid(uint32_t generation)
{
    return audio_block_is_current(generation);
}

bool air_audio_host_decode_track(const air_pack_t *pack, uint8_t kind,
                                 air_audio_host_pcm_cb cb, void *ctx,
                                 size_t *out_samples, uint32_t *out_chunks)
{
    if (!pack || !cb) return false;
    const air_audio_t *track = air_audio(pack, kind);
    if (!track || track->len < 4) return false;
    const uint8_t *data = pack->imgdata + track->off;
    uint32_t pos = 0;
    size_t total = 0;
    uint32_t chunks = 0;
    while (pos + 4 + BLOCK_BYTES <= track->len) {
        const uint8_t *h = data + pos;
        int32_t predictor = (int16_t)(h[0] | ((uint16_t)h[1] << 8));
        int index = h[2] & 0x7F;
        if (index > 88) index = 88;
        const uint8_t *nibbles = h + 4;
        int decoded = 0;
        while (decoded < BLOCK_SAMPLES) {
            int count = BLOCK_SAMPLES - decoded;
            if (count > PCM_CHUNK_SAMPLES) count = PCM_CHUNK_SAMPLES;
            int16_t pcm[PCM_CHUNK_SAMPLES];
            decode_chunk(nibbles, decoded, count, &predictor, &index, pcm);
            cb(pcm, (size_t)count, ctx);
            decoded += count;
            total += (size_t)count;
            chunks++;
        }
        pos += 4 + BLOCK_BYTES;
    }
    if (out_samples) *out_samples = total;
    if (out_chunks) *out_chunks = chunks;
    return true;
}
#endif
