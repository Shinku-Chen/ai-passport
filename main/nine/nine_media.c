#include "nine_media.h"
#include "nine_image.h"
#include "nine_format.h"
#include "nine_ogg.h"
#include <limits.h>
#include <stdlib.h>
#include <string.h>

#if !defined(NINE_MEDIA_HOST) || defined(NINE_MEDIA_OWNER_HOST)
#include "opus.h"
#endif
#if defined(NINE_MEDIA_OWNER_HOST)
#include "bsp_audio.h"
#include <windows.h>
// Windows host owner uses Win32 events/critical sections.

#elif !defined(NINE_MEDIA_HOST)
#include "bsp_audio.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#endif

static const int s_steps[89] = {
    7,8,9,10,11,12,13,14,16,17,19,21,23,25,28,31,34,37,41,45,50,55,60,66,
    73,80,88,97,107,118,130,143,157,173,190,209,230,253,279,307,337,371,408,
    449,494,544,598,658,724,796,876,963,1060,1166,1282,1411,1552,1707,1878,
    2066,2272,2499,2749,3024,3327,3660,4026,4428,4871,5358,5894,6484,7132,
    7845,8630,9493,10442,11487,12635,13899,15289,16818,18500,20350,22385,
    24623,27086,29794,32767
};
static const int s_index[16] = {-1,-1,-1,-1,2,4,6,8,-1,-1,-1,-1,2,4,6,8};

bool nine_media_decode_block(const uint8_t *src, size_t len, int16_t pcm[256])
{
    if (!src || !pcm || len != NINE_MEDIA_BLOCK_BYTES || src[2] > 88 || src[3])
        return false;
    int predictor = (int16_t)((uint16_t)src[0] | (uint16_t)src[1] << 8);
    int index = src[2];
    pcm[0] = (int16_t)predictor;
    for (unsigned i = 1; i < NINE_MEDIA_BLOCK_SAMPLES; ++i) {
        unsigned n = i - 1;
        unsigned code = (src[4 + n / 2] >> ((n & 1u) * 4)) & 15u;
        int step = s_steps[index];
        int difference = step >> 3;
        if (code & 1) difference += step >> 2;
        if (code & 2) difference += step >> 1;
        if (code & 4) difference += step;
        predictor += code & 8 ? -difference : difference;
        if (predictor > 32767) predictor = 32767;
        if (predictor < -32768) predictor = -32768;
        index += s_index[code];
        if (index < 0) index = 0;
        if (index > 88) index = 88;
        pcm[i] = (int16_t)predictor;
    }
    return true;
}

typedef struct {
    const uint8_t *script, *images;
    size_t script_size, image_size;
    uint32_t table, count, stride, strings, string_size, version;
    volatile uint32_t requested, current, generation, opening;
    volatile uint32_t submitted, valid_samples, rate, channels, duration, loops;
    volatile uint32_t started_gen, start_ack_gen, stop_ack_gen;
    volatile uint32_t run_gen, done_gen;
    volatile uint32_t fail_cause;   // 0 none, 1 start, 2 run/sink, 3 stop timeout
    volatile bool start_ack_ok, stop_ack_ok;
    volatile bool owner_busy, owner_exited;
    volatile bool initialized, playing, started, closing;
} media_t;
static media_t s_media;

#if defined(NINE_MEDIA_HOST)
static uint32_t s_start_timeout_ms = 5000, s_stop_timeout_ms = 5000;
#define START_TIMEOUT_MS s_start_timeout_ms
#define STOP_TIMEOUT_MS s_stop_timeout_ms
#else
#define START_TIMEOUT_MS 5000u
#define STOP_TIMEOUT_MS 5000u
#endif

#if defined(NINE_MEDIA_OWNER_HOST)
static CRITICAL_SECTION s_lock;
static HANDLE s_start, s_stop, s_done, s_wake, s_thread;
#define LOCK() EnterCriticalSection(&s_lock)
#define UNLOCK() LeaveCriticalSection(&s_lock)
#elif !defined(NINE_MEDIA_HOST)
static portMUX_TYPE s_mutex = portMUX_INITIALIZER_UNLOCKED;
static SemaphoreHandle_t s_start, s_stop, s_done;
static TaskHandle_t s_task;
#define LOCK() taskENTER_CRITICAL(&s_mutex)
#define UNLOCK() taskEXIT_CRITICAL(&s_mutex)
#else
#define LOCK() ((void)0)
#define UNLOCK() ((void)0)
#endif

static uint32_t rd32(const uint8_t *p)
{ return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
static bool in_range(size_t size, uint32_t off, uint32_t len)
{ return off <= size && len <= size - off; }
static uint32_t crc32_bytes(const uint8_t *p, size_t n)
{
    uint32_t crc = UINT32_MAX;
    while (n--) {
        crc ^= *p++;
        for (unsigned bit = 0; bit < 8; ++bit)
            crc = (crc >> 1) ^ (0xedb88320u & (0u - (crc & 1u)));
    }
    return ~crc;
}

bool nine_media_track_info(uint32_t track, nine_media_track_t *out)
{
    if (!s_media.initialized || !out || track >= s_media.count) return false;
    const uint8_t *p = s_media.images + s_media.table + (size_t)track * s_media.stride;
    uint32_t name = rd32(p + 4);
    if (name >= s_media.string_size ||
        !memchr(s_media.script + s_media.strings + name, 0, s_media.string_size - name))
        return false;
    memset(out, 0, sizeof(*out));
    out->name = (const char *)s_media.script + s_media.strings + name;
    out->data_offset = rd32(p + 8);
    out->data_size = rd32(p + 12);
    out->duration_ms = rd32(p + 16);
    out->sample_rate = rd32(p + 20);
    out->channels = rd32(p + 24);
    out->kind = rd32(p);
    if (!in_range(s_media.image_size, out->data_offset, out->data_size) ||
        !out->data_size || !out->duration_ms || out->duration_ms > 24u * 60u * 60u * 1000u)
        return false;
    if (s_media.version >= NINE_FORMAT_VERSION_2) {
        out->pre_skip = rd32(p + 32);
        out->valid_samples = rd32(p + 36);
        out->container_granule = rd32(p + 40);
        out->max_packet = rd32(p + 44);
        out->max_frame_samples = rd32(p + 48);
        out->loop = (rd32(p + 52) & 1u) != 0;
        out->serial = rd32(p + 56);
        return out->kind == NINE_AUDIO_OGG_OPUS &&
               (out->channels == 1 || out->channels == 2) &&
               out->sample_rate == 48000 && out->valid_samples &&
               out->max_packet && out->max_packet <= NINE_OGG_MAX_PACKET &&
               out->max_frame_samples && out->max_frame_samples <= NINE_OGG_MAX_FRAME;
    }
    out->channels = 1;
    out->valid_samples = (uint32_t)(((uint64_t)out->duration_ms * 8000 + 999) / 1000);
    out->max_packet = NINE_MEDIA_BLOCK_BYTES;
    out->max_frame_samples = NINE_MEDIA_BLOCK_SAMPLES;
    return out->kind == NINE_AUDIO_IMA_ADPCM && out->sample_rate == 8000 &&
           out->data_size % NINE_MEDIA_BLOCK_BYTES == 0 &&
           (out->valid_samples + 255) / 256 == out->data_size / NINE_MEDIA_BLOCK_BYTES;
}

#if !defined(NINE_MEDIA_HOST) || defined(NINE_MEDIA_OWNER_HOST)
static bool current_generation(uint32_t gen)
{
    LOCK(); bool ok = s_media.initialized && !s_media.closing &&
                    s_media.generation == gen && s_media.requested != NINE_NONE;
    UNLOCK(); return ok;
}
static bool stop_requested(uint32_t gen) { return !current_generation(gen); }

static uint32_t mono_ms(void)
{
#if defined(NINE_MEDIA_OWNER_HOST)
    return (uint32_t)GetTickCount64();
#elif !defined(NINE_MEDIA_HOST)
    int64_t us = esp_timer_get_time();
    return us > 0 ? (uint32_t)((uint64_t)us / 1000u) : 0;
#else
    return (uint32_t)((uint64_t)clock() * 1000u / (uint64_t)CLOCKS_PER_SEC);
#endif
}

// Timeouts use a real monotonic deadline. A loaded host may miss a wake, but it
// must not turn 5 s into an unbounded poll or count lost slices as progress.
static uint32_t wait_slice(uint32_t deadline)
{
    int32_t left = (int32_t)(deadline - mono_ms());
    if (left <= 0) return 0;
    return (uint32_t)left > 10u ? 10u : (uint32_t)left;
}

static void wake_owner(void)
{
#if defined(NINE_MEDIA_OWNER_HOST)
    SetEvent(s_wake);
#elif !defined(NINE_MEDIA_HOST)
    if (s_task) xTaskNotifyGive(s_task);
#endif
}
static void signal_start(void)
{
#if defined(NINE_MEDIA_OWNER_HOST)
    SetEvent(s_start);
#elif !defined(NINE_MEDIA_HOST)
    xSemaphoreGive(s_start);
#endif
}
static void signal_stop(void)
{
#if defined(NINE_MEDIA_OWNER_HOST)
    SetEvent(s_stop);
#elif !defined(NINE_MEDIA_HOST)
    xSemaphoreGive(s_stop);
#endif
}

// START ACK is published by sink_write() under the same lock that re-checks the
// generation after the sink accepted the PCM. A start failure is per-generation.
static void give_start(uint32_t gen, bool ok)
{
    LOCK();
    if (s_media.generation == gen) {
        s_media.start_ack_gen = gen;
        s_media.start_ack_ok = ok;
        if (!ok) s_media.fail_cause = 1;
    }
    UNLOCK();
    signal_start();
}

// Release ACK: owner_busy is cleared only after decoder/PCM resources are gone.
static void release_owner(uint32_t gen, bool run_ok)
{
    LOCK();
    s_media.owner_busy = false;
    s_media.run_gen = 0;
    s_media.done_gen = gen;
    s_media.stop_ack_gen = gen;
    s_media.stop_ack_ok = run_ok;
    s_media.playing = false;
    s_media.started = false;
    s_media.current = NINE_NONE;
    if (!run_ok && s_media.generation == gen) s_media.fail_cause = 2;
    UNLOCK();
    signal_stop();
}

static bool wait_start(uint32_t gen, uint32_t timeout_ms)
{
    const uint32_t deadline = mono_ms() + timeout_ms;
    for (;;) {
        LOCK();
        const bool ready = s_media.generation == gen &&
                           s_media.start_ack_gen == gen && s_media.start_ack_ok;
        const bool bad = s_media.generation != gen ||
                         (s_media.start_ack_gen == gen && !s_media.start_ack_ok) ||
                         s_media.stop_ack_gen == gen;
        UNLOCK();
        if (ready) return true;
        if (bad) return false;
        uint32_t slice = wait_slice(deadline);
        if (!slice) return false;
#if defined(NINE_MEDIA_OWNER_HOST)
        WaitForSingleObject(s_start, slice);
#elif !defined(NINE_MEDIA_HOST)
        xSemaphoreTake(s_start, pdMS_TO_TICKS(slice));
#endif
    }
}

static bool wait_owner_idle(uint32_t timeout_ms)
{
    const uint32_t deadline = mono_ms() + timeout_ms;
    for (;;) {
        LOCK(); const bool idle = !s_media.owner_busy; UNLOCK();
        if (idle) return true;
        uint32_t slice = wait_slice(deadline);
        if (!slice) return false;
#if defined(NINE_MEDIA_OWNER_HOST)
        WaitForSingleObject(s_stop, slice);
#elif !defined(NINE_MEDIA_HOST)
        xSemaphoreTake(s_stop, pdMS_TO_TICKS(slice));
#endif
    }
}

static bool wait_run_done(uint32_t timeout_ms)
{
    LOCK();
    const uint32_t gen = s_media.generation;
    bool done = (s_media.done_gen == gen && !s_media.owner_busy) ||
                (!s_media.owner_busy && s_media.requested == NINE_NONE);
    UNLOCK();
    if (done) return true;
    const uint32_t deadline = mono_ms() + timeout_ms;
    for (;;) {
        LOCK();
        done = s_media.done_gen == gen ||
               (!s_media.owner_busy && s_media.requested == NINE_NONE);
        UNLOCK();
        if (done) return true;
        uint32_t slice = wait_slice(deadline);
        if (!slice) return false;
#if defined(NINE_MEDIA_OWNER_HOST)
        WaitForSingleObject(s_stop, slice);
#elif !defined(NINE_MEDIA_HOST)
        xSemaphoreTake(s_stop, pdMS_TO_TICKS(slice));
#endif
    }
}

static bool sink_write(const int16_t *pcm, uint32_t samples, uint32_t gen)
{
    if (!current_generation(gen)) return false;
#if defined(NINE_MEDIA_OWNER_HOST) || !defined(NINE_MEDIA_HOST)
    const esp_err_t err = bsp_audio_write(pcm, samples * s_media.channels * sizeof(int16_t));
#else
    (void)pcm; (void)samples; const esp_err_t err = ESP_OK;
#endif
    LOCK();
    const bool live = s_media.initialized && !s_media.closing &&
                      s_media.generation == gen && s_media.requested != NINE_NONE;
    if (err != ESP_OK) {
        if (live) s_media.fail_cause = 2;
        UNLOCK();
        return false;
    }
    if (!live) {
        UNLOCK();
        return false;
    }
    s_media.submitted += samples;
    s_media.started = true;
    s_media.playing = true;
    s_media.started_gen = gen;
    s_media.start_ack_gen = gen;
    s_media.start_ack_ok = true;
    UNLOCK();
    signal_start();
    return true;
}
#endif

enum { RUN_END, RUN_STOP, RUN_FAULT };

#if !defined(NINE_MEDIA_HOST) || defined(NINE_MEDIA_OWNER_HOST)
static int run_ima(uint32_t track, uint32_t gen)
{
    nine_media_track_t info;
    if (!nine_media_track_info(track, &info)) return RUN_FAULT;
    if (bsp_audio_init() != ESP_OK || bsp_audio_set_format(8000, 16, 1) != ESP_OK) return RUN_FAULT;
    bsp_audio_set_volume(65);
    int16_t pcm[NINE_MEDIA_BLOCK_SAMPLES];
    uint32_t submitted = 0;
    for (uint32_t block = 0; submitted < info.valid_samples; ++block) {
        if (stop_requested(gen)) return RUN_STOP;
        const uint8_t *src = s_media.images + info.data_offset + (size_t)block * NINE_MEDIA_BLOCK_BYTES;
        if (!nine_media_decode_block(src, NINE_MEDIA_BLOCK_BYTES, pcm)) return RUN_FAULT;
        uint32_t n = info.valid_samples - submitted;
        if (n > NINE_MEDIA_BLOCK_SAMPLES) n = NINE_MEDIA_BLOCK_SAMPLES;
        if (!sink_write(pcm, n, gen)) return stop_requested(gen) ? RUN_STOP : RUN_FAULT;
        submitted += n;
    }
    return RUN_END;
}

static int run_opus(uint32_t track, uint32_t gen)
{
    nine_media_track_t info;
    if (!nine_media_track_info(track, &info)) return RUN_FAULT;
    if (bsp_audio_init() != ESP_OK ||
        bsp_audio_set_format(48000, 16, (uint8_t)info.channels) != ESP_OK) return RUN_FAULT;
    bsp_audio_set_volume(65);
    int err = 0;
    OpusDecoder *dec = opus_decoder_create(48000, (int)info.channels, &err);
    int16_t *pcm = (int16_t *)malloc((size_t)info.max_frame_samples * info.channels * sizeof(int16_t));
    if (!dec || err != OPUS_OK || !pcm) { if (dec) opus_decoder_destroy(dec); free(pcm); return RUN_FAULT; }
    nine_ogg_reader_t reader;
    const char *ogg_error = NULL;
    if (!nine_ogg_reader_init(&reader, s_media.images + info.data_offset, info.data_size,
                              info.serial, info.pre_skip, info.max_frame_samples, &ogg_error)) {
        opus_decoder_destroy(dec); free(pcm); return RUN_FAULT;
    }
    uint32_t submitted = 0, skip = info.pre_skip;
    for (;;) {
        if (stop_requested(gen)) { opus_decoder_destroy(dec); free(pcm); return RUN_STOP; }
        const uint8_t *packet = NULL; size_t len = 0;
        int rc = nine_ogg_next_packet(&reader, &packet, &len, &ogg_error);
        if (rc == 1) {
            if (info.loop) {
                if (!nine_ogg_reader_init(&reader, s_media.images + info.data_offset, info.data_size,
                                          info.serial, info.pre_skip, info.max_frame_samples, &ogg_error) ||
                    opus_decoder_ctl(dec, OPUS_RESET_STATE) != OPUS_OK) {
                    opus_decoder_destroy(dec); free(pcm); return RUN_FAULT;
                }
                submitted = 0; skip = info.pre_skip;
                LOCK(); if (s_media.generation == gen) { s_media.submitted = 0; ++s_media.loops; } UNLOCK();
                continue;
            }
            break;
        }
        if (rc < 0) { opus_decoder_destroy(dec); free(pcm); return RUN_FAULT; }
        int n = opus_decode(dec, packet, (opus_int32)len, pcm, (int)info.max_frame_samples, 0);
        if (n <= 0) { opus_decoder_destroy(dec); free(pcm); return RUN_FAULT; }
        uint32_t off = 0;
        if (skip) { uint32_t drop = skip < (uint32_t)n ? skip : (uint32_t)n; skip -= drop; off = drop; }
        if (off < (uint32_t)n) {
            uint32_t want = (uint32_t)n - off;
            if (want > info.valid_samples - submitted) want = info.valid_samples - submitted;
            if (want && !sink_write(pcm + (size_t)off * info.channels, want, gen)) {
                opus_decoder_destroy(dec); free(pcm);
                return stop_requested(gen) ? RUN_STOP : RUN_FAULT;
            }
            submitted += want;
        }
        if (submitted >= info.valid_samples) {
            if (info.loop) {
                if (!nine_ogg_reader_init(&reader, s_media.images + info.data_offset, info.data_size,
                                          info.serial, info.pre_skip, info.max_frame_samples, &ogg_error) ||
                    opus_decoder_ctl(dec, OPUS_RESET_STATE) != OPUS_OK) {
                    opus_decoder_destroy(dec); free(pcm); return RUN_FAULT;
                }
                submitted = 0; skip = info.pre_skip;
                LOCK(); if (s_media.generation == gen) { s_media.submitted = 0; ++s_media.loops; } UNLOCK();
            } else break;
        }
    }
    opus_decoder_destroy(dec); free(pcm);
    return RUN_END;
}
#endif

#if defined(NINE_MEDIA_OWNER_HOST) || !defined(NINE_MEDIA_HOST)
#if defined(NINE_MEDIA_OWNER_HOST)
static DWORD WINAPI owner_loop(void *arg)
#else
static void owner_loop(void *arg)
#endif
{
    (void)arg;
    for (;;) {
#if defined(NINE_MEDIA_OWNER_HOST)
        WaitForSingleObject(s_wake, INFINITE);
#else
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
#endif
        // Claim the command and publish owner_busy in one critical section:
        // a stop that sees owner_busy==false is guaranteed to precede any run
        // of that command.
        LOCK();
        const bool closing = s_media.closing;
        const uint32_t gen = s_media.generation;
        const uint32_t track = s_media.requested;
        if (!closing && track != NINE_NONE) {
            s_media.owner_busy = true;
            s_media.run_gen = gen;
        }
        UNLOCK();
        if (closing) break;
        if (track == NINE_NONE) {
            LOCK();
            s_media.run_gen = 0;
            s_media.stop_ack_gen = gen;
            s_media.stop_ack_ok = true;
            UNLOCK();
            signal_stop();
            continue;
        }
        int result = RUN_FAULT;
        nine_media_track_t info;
        if (nine_media_track_info(track, &info)) {
            result = info.kind == NINE_AUDIO_OGG_OPUS ? run_opus(track, gen) : run_ima(track, gen);
        }
        LOCK();
        const bool was_started = s_media.started_gen == gen && s_media.started &&
                                 s_media.start_ack_gen == gen && s_media.start_ack_ok;
        UNLOCK();
        if (!was_started) give_start(gen, false);
        release_owner(gen, result != RUN_FAULT);
    }
#if defined(NINE_MEDIA_OWNER_HOST)
    LOCK(); s_media.owner_exited = true; UNLOCK();
    SetEvent(s_done);
    return 0;
#else
    LOCK(); s_media.owner_exited = true; UNLOCK();
    xSemaphoreGive(s_done);
    vTaskDelete(NULL);
#endif
}
#endif

bool nine_media_init(const uint8_t *script, size_t script_size,
                     const uint8_t *images, size_t image_size)
{
    if (s_media.initialized || !script || !images || script_size < 256 || image_size < 128 ||
        memcmp(script, NINE_SCRIPT_MAGIC, 8) || memcmp(images, NINE_IMAGE_MAGIC, 8) ||
        rd32(images + 12) != image_size ||
        (rd32(images + 8) != NINE_FORMAT_VERSION && rd32(images + 8) != NINE_FORMAT_VERSION_2))
        return false;
    const uint32_t version = rd32(images + 8);
    const uint32_t n = rd32(images + 36), table = rd32(images + 40);
    const uint32_t stride = version >= NINE_FORMAT_VERSION_2 ? 64u : 32u;
    const uint32_t strings = rd32(script + 132), string_size = rd32(script + 136);
    if (n > UINT32_MAX / stride || !in_range(image_size, table, n * stride) ||
        (n && table < 128) || !in_range(script_size, strings, string_size)) return false;
    memset(&s_media, 0, sizeof(s_media));
    s_media.script = script; s_media.script_size = script_size;
    s_media.images = images; s_media.image_size = image_size;
    s_media.table = table; s_media.count = n; s_media.stride = stride;
    s_media.strings = strings; s_media.string_size = string_size; s_media.version = version;
    s_media.current = s_media.requested = NINE_NONE;
    s_media.initialized = true;
    for (uint32_t i = 0; i < n; ++i) {
        nine_media_track_t info;
        const uint8_t *p = images + table + (size_t)i * stride;
        if (!nine_media_track_info(i, &info) ||
            crc32_bytes(images + info.data_offset, info.data_size) != rd32(p + 28)) {
            memset(&s_media, 0, sizeof(s_media)); return false;
        }
        if (info.kind == NINE_AUDIO_OGG_OPUS) {
            nine_ogg_info_t ogg; const char *e = NULL;
            if (!nine_ogg_scan(images + info.data_offset, info.data_size, &ogg, &e) ||
                ogg.channels != info.channels || ogg.input_rate != info.sample_rate ||
                ogg.pre_skip != info.pre_skip || ogg.last_granule != info.container_granule ||
                ogg.max_packet != info.max_packet || ogg.max_frame_samples != info.max_frame_samples ||
                info.valid_samples + info.pre_skip > ogg.packet_samples) {
                memset(&s_media, 0, sizeof(s_media)); return false;
            }
        } else {
            for (uint32_t off = 0; off < info.data_size; off += NINE_MEDIA_BLOCK_BYTES) {
                const uint8_t *block = images + info.data_offset + off;
                if (block[2] > 88 || block[3]) { memset(&s_media, 0, sizeof(s_media)); return false; }
            }
        }
    }
#if defined(NINE_MEDIA_OWNER_HOST)
    InitializeCriticalSection(&s_lock);
    s_start = CreateEvent(NULL, FALSE, FALSE, NULL);
    s_stop = CreateEvent(NULL, FALSE, FALSE, NULL);
    s_done = CreateEvent(NULL, FALSE, FALSE, NULL);
    s_wake = CreateEvent(NULL, FALSE, FALSE, NULL);
    if (!s_start || !s_stop || !s_done || !s_wake) { memset(&s_media, 0, sizeof(s_media)); return false; }
    s_thread = CreateThread(NULL, 0, owner_loop, NULL, 0, NULL);
    if (!s_thread) { memset(&s_media, 0, sizeof(s_media)); return false; }

#elif !defined(NINE_MEDIA_HOST)
    s_start = xSemaphoreCreateBinary(); s_stop = xSemaphoreCreateBinary(); s_done = xSemaphoreCreateBinary();
    if (!s_start || !s_stop || !s_done ||
        // Audio must preempt the input/UI task while it feeds the I2S DMA.
        // At priority 4 it lost the CPU to JPEG/LVGL work at priority 5 and
        // could underrun the 30 ms I2S queue during the movie.
        xTaskCreate(owner_loop, "nine_audio", 16384, NULL, 6, &s_task) != pdPASS) {
        memset(&s_media, 0, sizeof(s_media)); return false;
    }
#endif
    return true;
}

#if !defined(NINE_MEDIA_HOST) || defined(NINE_MEDIA_OWNER_HOST)
static bool stop_internal(uint32_t timeout_ms)
{
    LOCK();
    const bool idle = !s_media.owner_busy && s_media.requested == NINE_NONE &&
                      !s_media.playing && !s_media.started;
    if (idle) {
        if (s_media.fail_cause == 3) s_media.fail_cause = 0;
        UNLOCK();
        return true;
    }
    // Linearization point: invalidate this exact generation. A sink write that
    // has not committed yet is rejected even if it returns later.
    s_media.generation++;
    s_media.requested = NINE_NONE;
    const bool busy = s_media.owner_busy;
    if (!busy) {
        s_media.playing = false;
        s_media.started = false;
        s_media.current = NINE_NONE;
        if (s_media.fail_cause == 3) s_media.fail_cause = 0;
        UNLOCK();
        wake_owner();
        return true;
    }
    UNLOCK();
    wake_owner();
    if (wait_owner_idle(timeout_ms)) {
        LOCK(); if (s_media.fail_cause == 3) s_media.fail_cause = 0; UNLOCK();
        return true;
    }
    LOCK(); if (s_media.fail_cause == 0) s_media.fail_cause = 3; UNLOCK();
    return false;
}
#endif

bool nine_media_play(uint32_t track) { return nine_media_play_op(track); }
bool nine_media_play_op(uint32_t track)
{
    if (!s_media.initialized) return false;
    nine_media_track_t info;
    if (!nine_media_track_info(track, &info)) return false;
#if defined(NINE_MEDIA_HOST) && !defined(NINE_MEDIA_OWNER_HOST)
    LOCK();
    s_media.generation++;
    s_media.requested = s_media.current = track;
    s_media.rate = info.sample_rate; s_media.channels = info.channels;
    s_media.valid_samples = info.valid_samples; s_media.duration = info.duration_ms;
    s_media.submitted = 0; s_media.started = true; s_media.playing = true;
    s_media.fail_cause = 0; s_media.started_gen = s_media.generation;
    UNLOCK();
    return true;
#else
    LOCK();
    const bool live = s_media.owner_busy || s_media.requested != NINE_NONE ||
                      s_media.playing || s_media.started;
    UNLOCK();
    // Never overwrite or rebind a live owner. A failed stop is a visible,
    // retryable failure; the caller may repeat the same action later.
    if (live && !stop_internal(STOP_TIMEOUT_MS)) return false;
    LOCK();
    const uint32_t gen = ++s_media.generation;
    s_media.requested = s_media.current = track;
    s_media.rate = info.sample_rate; s_media.channels = info.channels;
    s_media.valid_samples = info.valid_samples; s_media.duration = info.duration_ms;
    s_media.submitted = 0; s_media.loops = 0;
    s_media.started = false; s_media.playing = false; s_media.fail_cause = 0;
    s_media.started_gen = 0;
    s_media.start_ack_gen = 0; s_media.start_ack_ok = false;
    s_media.stop_ack_gen = 0; s_media.stop_ack_ok = false;
    s_media.done_gen = 0;
    UNLOCK();
    wake_owner();
    if (wait_start(gen, START_TIMEOUT_MS)) return true;
    // START failed or the deadline expired. Cancel this generation so a sink
    // write returning after the deadline cannot publish a late start.
    LOCK();
    if (s_media.generation == gen) {
        s_media.generation++;
        s_media.requested = NINE_NONE;
        s_media.current = NINE_NONE;
        s_media.fail_cause = 1;
    }
    UNLOCK();
    wake_owner();
    return false;
#endif
}

bool nine_media_stop(void)
{
    if (!s_media.initialized) return true;
#if defined(NINE_MEDIA_HOST) && !defined(NINE_MEDIA_OWNER_HOST)
    LOCK(); s_media.playing = false; s_media.started = false; s_media.requested = NINE_NONE; UNLOCK();
    return true;
#else
    return stop_internal(STOP_TIMEOUT_MS);
#endif
}

bool nine_media_wait_stopped(uint32_t timeout_ms)
{
#if defined(NINE_MEDIA_HOST) && !defined(NINE_MEDIA_OWNER_HOST)
    (void)timeout_ms; return !s_media.playing;
#else
    return wait_run_done(timeout_ms);
#endif
}

bool nine_media_deinit(void)
{
    if (!s_media.initialized) return true;
#if defined(NINE_MEDIA_OWNER_HOST)
    LOCK(); bool closing = s_media.closing; UNLOCK();
    if (!closing) {
        if (!stop_internal(STOP_TIMEOUT_MS)) return false;
        LOCK(); s_media.closing = true; UNLOCK();
        wake_owner();
    }
    const uint32_t deadline = mono_ms() + STOP_TIMEOUT_MS;
    for (;;) {
        LOCK(); const bool exited = s_media.owner_exited; UNLOCK();
        if (exited) break;
        uint32_t slice = wait_slice(deadline);
        if (!slice) return false;
        WaitForSingleObject(s_done, slice);
    }
    if (WaitForSingleObject(s_thread, 1000) != WAIT_OBJECT_0) return false;
    CloseHandle(s_start); CloseHandle(s_stop); CloseHandle(s_done); CloseHandle(s_wake); CloseHandle(s_thread);
    s_start = s_stop = s_done = s_wake = s_thread = NULL;
    DeleteCriticalSection(&s_lock);
#elif !defined(NINE_MEDIA_HOST)
    LOCK(); bool closing = s_media.closing; UNLOCK();
    if (!closing) {
        if (!stop_internal(STOP_TIMEOUT_MS)) return false;
        LOCK(); s_media.closing = true; UNLOCK();
        if (s_task) xTaskNotifyGive(s_task);
    }
    if (xSemaphoreTake(s_done, pdMS_TO_TICKS(STOP_TIMEOUT_MS)) != pdTRUE) return false;
    if (s_start) vSemaphoreDelete(s_start);
    if (s_stop) vSemaphoreDelete(s_stop);
    if (s_done) vSemaphoreDelete(s_done);
    s_start = s_stop = s_done = NULL; s_task = NULL;
#endif
    memset(&s_media, 0, sizeof(s_media));
    return true;
}

bool nine_media_is_playing(void) { LOCK(); bool v = s_media.initialized && s_media.playing; UNLOCK(); return v; }
bool nine_media_started(void) { LOCK(); bool v = s_media.initialized && s_media.started; UNLOCK(); return v; }
bool nine_media_failed(void) { LOCK(); bool v = s_media.initialized && s_media.fail_cause != 0; UNLOCK(); return v; }
uint32_t nine_media_current_track(void) { LOCK(); uint32_t v = s_media.initialized ? s_media.current : NINE_NONE; UNLOCK(); return v; }
uint32_t nine_media_submitted_samples(void) { LOCK(); uint32_t v = s_media.submitted; UNLOCK(); return v; }
uint32_t nine_media_completed_loops(void) { LOCK(); uint32_t v = s_media.loops; UNLOCK(); return v; }
uint32_t nine_media_track_count(void) { return s_media.initialized ? s_media.count : 0; }
uint32_t nine_media_position_ms(void)
{
    LOCK(); uint32_t s = s_media.submitted, r = s_media.rate, d = s_media.duration; UNLOCK();
    uint32_t pos = r ? (uint32_t)((uint64_t)s * 1000u / r) : 0;
    return pos > d ? d : pos;
}
void nine_media_tick(void) { }

#ifdef NINE_MEDIA_HOST
void nine_media_test_set_timeouts(uint32_t start_ms, uint32_t stop_ms)
{
    s_start_timeout_ms = start_ms ? start_ms : 1u;
    s_stop_timeout_ms = stop_ms ? stop_ms : 1u;
}
bool nine_media_owner_busy(void)
{
    LOCK(); bool v = s_media.owner_busy; UNLOCK(); return v;
}
void nine_media_test_fail(int fail)
{
    LOCK(); s_media.fail_cause = fail ? 2u : 0u; if (fail) s_media.playing = false; UNLOCK();
}
void nine_media_test_advance(uint32_t ms)
{
    LOCK(); if (!s_media.rate) { UNLOCK(); return; }
    uint64_t add = (uint64_t)ms * s_media.rate / 1000u;
    uint64_t next = (uint64_t)s_media.submitted + add;
    if (next > s_media.valid_samples) next = s_media.valid_samples;
    s_media.submitted = (uint32_t)next;
    if (s_media.submitted >= s_media.valid_samples) s_media.playing = false;
    s_media.fail_cause = 0; UNLOCK();
}
size_t nine_media_test_pump(int16_t pcm[NINE_MEDIA_BLOCK_SAMPLES])
{
    (void)pcm; return 0;
}
#endif
