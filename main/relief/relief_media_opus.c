// Source-Opus playback candidate. Keeps the pack's Ogg Opus bytes intact and
// decodes them on the ESP32-C3 with Espressif's fixed-point esp_audio_codec.
// The app still owns the media state; the worker is the only I2S writer.
#include "relief_media.h"
#include "relief_crc32.h"
#include "relief_image.h"
#include "relief_format.h"
#include "bsp_audio.h"
#include "esp_audio_simple_dec.h"
#include "impl/esp_ogg_dec.h"
#include "esp_opus_dec.h"
#include "esp_timer.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include <string.h>

static const char *TAG = "relief_opus";
#define RELIEF_OPUS_RATE 48000u
#define RELIEF_OPUS_CH 2u
#define RELIEF_OPUS_TASK_STACK 12288u

typedef struct {
    const uint8_t *script, *images;
    size_t script_size, image_size;
    uint32_t table, count, strings, string_size, op_count;
    uint32_t requested, current, generation;
    uint32_t samples, duration, rate, frame, last_image;
    bool initialized, playing, failed, opening, closing;
    uint32_t stat_frames, stat_end, stat_decode_us, stat_wall_ms;
} opus_media_t;
static opus_media_t s_media;
static TaskHandle_t s_task;
static SemaphoreHandle_t s_done;
static portMUX_TYPE s_mutex = portMUX_INITIALIZER_UNLOCKED;
#define LOCK() taskENTER_CRITICAL(&s_mutex)
#define UNLOCK() taskEXIT_CRITICAL(&s_mutex)

static uint32_t rd32(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}
static bool in_range(size_t size, uint32_t off, uint32_t len)
{
    return off <= size && len <= size - off;
}

bool relief_media_track_info(uint32_t track, relief_media_track_t *out)
{
    if (!s_media.initialized || !out || track >= s_media.count) return false;
    const uint8_t *p = s_media.images + s_media.table + (size_t)track * 32u;
    const uint32_t name = rd32(p + 4);
    if (name >= s_media.string_size ||
        !memchr(s_media.script + s_media.strings + name, 0, s_media.string_size - name)) return false;
    out->name = (const char *)s_media.script + s_media.strings + name;
    out->data_offset = rd32(p + 8);
    out->data_size = rd32(p + 12);
    out->duration_ms = rd32(p + 16);
    out->sample_rate = rd32(p + 20);
    return rd32(p) == 2u && rd32(p + 24) == RELIEF_OPUS_CH &&
           out->sample_rate == RELIEF_OPUS_RATE && out->duration_ms &&
           out->data_size && in_range(s_media.image_size, out->data_offset, out->data_size);
}

static void set_playing(bool on, uint32_t end)
{
    LOCK();
    s_media.playing = on;
    if (!on && s_media.stat_end == 0) s_media.stat_end = end;
    UNLOCK();
}

static bool ensure_decoders(void)
{
    static bool opus_ok, ogg_ok;
    if (!opus_ok) {
        if (esp_opus_dec_register() != ESP_AUDIO_ERR_OK) return false;
        opus_ok = true;
    }
    if (!ogg_ok) {
        if (esp_ogg_dec_register() != ESP_AUDIO_ERR_OK) return false;
        ogg_ok = true;
    }
    return true;
}

static void audio_worker(void *arg)
{
    (void)arg;
    for (;;) {
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        LOCK();
        const bool closing = s_media.closing;
        const uint32_t track = s_media.requested;
        const uint32_t generation = s_media.generation;
        const bool opening = s_media.opening;
        UNLOCK();
        if (closing) break;
        relief_media_track_t info;
        if (track == RELIEF_NONE || !relief_media_track_info(track, &info)) {
            set_playing(false, 3);
            if (closing) break;
            continue;
        }
        if (!ensure_decoders()) {
            LOCK(); s_media.failed = true; UNLOCK();
            set_playing(false, 3);
            continue;
        }
        esp_audio_simple_dec_cfg_t cfg = {
            .dec_type = ESP_AUDIO_SIMPLE_DEC_TYPE_OGG,
            .dec_cfg = NULL,
            .cfg_size = 0,
            .use_frame_dec = false,
        };
        esp_audio_simple_dec_handle_t dec = NULL;
        esp_err_t aerr = bsp_audio_set_format(RELIEF_OPUS_RATE, 16, RELIEF_OPUS_CH);
        if (aerr != ESP_OK || esp_audio_simple_dec_open(&cfg, &dec) != ESP_AUDIO_ERR_OK || !dec) {
            set_playing(false, 3);
            continue;
        }
        bsp_audio_set_volume(80);
        uint8_t *in = heap_caps_malloc(512, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
        size_t out_cap = 8192;
        uint8_t *out = heap_caps_malloc(out_cap, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
        if (!in || !out) {
            heap_caps_free(in); heap_caps_free(out);
            esp_audio_simple_dec_close(dec);
            set_playing(false, 3);
            continue;
        }
        size_t pos = 0;
        uint32_t decoded_bytes = 0;
        uint32_t frames = 0;
        uint64_t decode_us = 0;
        const int64_t start_us = esp_timer_get_time();
        bool stopped = false;
        while (pos < info.data_size) {
            LOCK();
            const bool abort = s_media.closing || s_media.generation != generation ||
                               s_media.requested != track;
            UNLOCK();
            if (abort) { stopped = true; break; }
            size_t n = info.data_size - pos;
            if (n > 512) n = 512;
            memcpy(in, s_media.images + info.data_offset + pos, n);
            pos += n;
            esp_audio_simple_dec_raw_t raw = { .buffer = in, .len = (uint32_t)n,
                                               .eos = pos >= info.data_size };
            while (raw.len) {
                esp_audio_simple_dec_out_t frame = { .buffer = out, .len = (uint32_t)out_cap };
                const int64_t t0 = esp_timer_get_time();
                esp_audio_err_t derr = esp_audio_simple_dec_process(dec, &raw, &frame);
                decode_us += (uint64_t)(esp_timer_get_time() - t0);
                if (derr == ESP_AUDIO_ERR_BUFF_NOT_ENOUGH) {
                    uint8_t *nb = heap_caps_realloc(out, frame.needed_size,
                                                    MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
                    if (!nb) { derr = ESP_AUDIO_ERR_MEM_LACK; }
                    else { out = nb; out_cap = frame.needed_size; frame.buffer = out;
                           frame.len = (uint32_t)out_cap; continue; }
                }
                if (derr != ESP_AUDIO_ERR_OK) { LOCK(); s_media.failed = true; UNLOCK(); stopped = true; break; }
                if (frame.decoded_size && frames == 0) {
                    // The OGG parser derives these from OpusHead; a mismatch
                    // would play at the wrong speed, so treat it as a pack error.
                    esp_audio_simple_dec_info_t info;
                    memset(&info, 0, sizeof(info));
                    if (esp_audio_simple_dec_get_info(dec, &info) == ESP_AUDIO_ERR_OK &&
                        (info.sample_rate != RELIEF_OPUS_RATE ||
                         info.bits_per_sample != 16u || info.channel != RELIEF_OPUS_CH)) {
                        LOCK(); s_media.failed = true; UNLOCK(); stopped = true; break;
                    }
                }
                if (frame.decoded_size) {
                    // The audio owner is this worker; the write is the ACK point.
                    if (bsp_audio_write(out, frame.decoded_size) != ESP_OK) {
                        LOCK(); s_media.failed = true; UNLOCK();
                        stopped = true;
                        break;
                    }
                    decoded_bytes += frame.decoded_size;
                    ++frames;
                    LOCK();
                    s_media.samples = decoded_bytes / (RELIEF_OPUS_CH * 2u);
                    s_media.stat_frames = frames;
                    s_media.stat_decode_us = (uint32_t)(decode_us > UINT32_MAX ? UINT32_MAX : decode_us);
                    UNLOCK();
                }
                if (raw.consumed == 0) {
                    if (frame.decoded_size == 0) break;  // parser needs more input
                    continue;                            // more PCM buffered
                }
                if (raw.consumed > raw.len) {
                    LOCK(); s_media.failed = true; UNLOCK();
                    stopped = true;
                    break;
                }
                raw.len -= raw.consumed;
                raw.buffer += raw.consumed;
            }
            if (stopped) break;
        }
        const int64_t wall_us = esp_timer_get_time() - start_us;
        LOCK();
        s_media.stat_wall_ms = (uint32_t)(wall_us / 1000);
        UNLOCK();
        ESP_LOGI(TAG, "audio %s src=%u decoded=%u frames=%u pts=%ums wall=%ums heap=%u largest=%u stack=%u",
                 info.name, (unsigned)info.data_size, (unsigned)decoded_bytes,
                 (unsigned)frames, (unsigned)relief_media_position_ms(),
                 (unsigned)(wall_us / 1000), (unsigned)esp_get_free_heap_size(),
                 (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT),
                 (unsigned)uxTaskGetStackHighWaterMark(NULL));
        heap_caps_free(in); heap_caps_free(out);
        esp_audio_simple_dec_close(dec);
        if (stopped) set_playing(false, 2); else set_playing(false, 1);
        if (opening) {
            LOCK(); s_media.opening = false; UNLOCK();
        }
        LOCK(); const bool done = s_media.closing; UNLOCK();
        if (done) break;
    }
    LOCK(); s_media.closing = true; UNLOCK();
    xSemaphoreGive(s_done);
    vTaskDelete(NULL);
}

bool relief_media_init(const uint8_t *script, size_t script_size,
                       const uint8_t *images, size_t image_size)
{
    if (!script || !images || script_size < 256 || image_size < 128 ||
        memcmp(images, RELIEF_IMAGE_MAGIC, 8) || rd32(images + 8) != RELIEF_FORMAT_VERSION ||
        rd32(images + 12) != image_size) return false;
    memset(&s_media, 0, sizeof(s_media));
    s_media.script = script; s_media.script_size = script_size;
    s_media.images = images; s_media.image_size = image_size;
    s_media.table = rd32(images + 40);
    s_media.count = rd32(images + 36);
    s_media.op_count = rd32(images + 28);
    s_media.strings = rd32(script + 132);
    s_media.string_size = rd32(script + 136);
    if (s_media.count > 16 || s_media.table > image_size ||
        s_media.strings > script_size || s_media.string_size > script_size - s_media.strings ||
        !in_range(image_size, s_media.table, s_media.count * 32u)) return false;
    s_media.requested = RELIEF_NONE;
    s_media.initialized = true;
    s_done = xSemaphoreCreateBinary();
    if (!s_done || xTaskCreate(audio_worker, "relief_opus", RELIEF_OPUS_TASK_STACK, NULL, 6, &s_task) != pdPASS) {
        if (s_done) vSemaphoreDelete(s_done);
        s_done = NULL;
        memset(&s_media, 0, sizeof(s_media));
        return false;
    }
    return true;
}

static bool play(uint32_t track, bool opening)
{
    relief_media_track_t info;
    if (!relief_media_track_info(track, &info)) return false;
    LOCK();
    if (s_media.closing) { UNLOCK(); return false; }
    ++s_media.generation;
    s_media.requested = track;
    s_media.current = track;
    s_media.samples = 0;
    s_media.duration = info.duration_ms;
    s_media.rate = info.sample_rate;
    s_media.failed = false;
    s_media.playing = true;
    s_media.opening = opening;
    s_media.frame = 0;
    s_media.last_image = RELIEF_NONE;
    s_media.stat_frames = 0;
    s_media.stat_end = 0;
    s_media.stat_decode_us = 0;
    s_media.stat_wall_ms = 0;
    UNLOCK();
    xTaskNotifyGive(s_task);
    return true;
}
bool relief_media_play(uint32_t track) { return play(track, false); }
bool relief_media_play_op(uint32_t track) { return play(track, true); }

void relief_media_stop(void)
{
    if (!s_media.initialized) return;
    LOCK();
    ++s_media.generation;
    s_media.requested = RELIEF_NONE;
    s_media.playing = s_media.opening = false;
    if (s_media.stat_end == 0) s_media.stat_end = 2;
    UNLOCK();
    if (s_task) xTaskNotifyGive(s_task);
}

bool relief_media_deinit(void)
{
    if (!s_media.initialized) return true;
    relief_media_stop();
    LOCK(); s_media.closing = true; UNLOCK();
    xTaskNotifyGive(s_task);
    if (xSemaphoreTake(s_done, pdMS_TO_TICKS(2500)) != pdTRUE) return false;
    s_task = NULL;
    vSemaphoreDelete(s_done); s_done = NULL;
    memset(&s_media, 0, sizeof(s_media));
    return true;
}
bool relief_media_is_playing(void)
{
    LOCK(); bool v = s_media.initialized && s_media.playing; UNLOCK(); return v;
}
uint32_t relief_media_current_track(void)
{
    LOCK(); uint32_t v = s_media.initialized ? s_media.current : RELIEF_NONE; UNLOCK(); return v;
}
bool relief_media_failed(void)
{
    LOCK(); bool v = s_media.failed; UNLOCK(); return v;
}
uint32_t relief_media_track_count(void) { return s_media.initialized ? s_media.count : 0; }
uint32_t relief_media_position_ms(void)
{
    LOCK();
    uint32_t pos = s_media.rate ? (uint32_t)((uint64_t)s_media.samples * 1000u / s_media.rate) : 0;
    if (pos > s_media.duration) pos = s_media.duration;
    UNLOCK(); return pos;
}
void relief_media_tick(void)
{
    LOCK(); bool opening = s_media.opening; UNLOCK();
    if (!opening) return;
    uint32_t pos = relief_media_position_ms(), count = relief_image_op_count();
    uint32_t image = RELIEF_NONE;
    while (s_media.frame < count) {
        uint32_t id, timestamp, duration;
        if (!relief_image_op_frame(s_media.frame, &id, &timestamp, &duration)) break;
        if (timestamp > pos) break;
        image = id;
        ++s_media.frame;
    }
    if (image != RELIEF_NONE && image != s_media.last_image) {
        if (relief_image_show_asset(image)) s_media.last_image = image;
        else { LOCK(); s_media.failed = true; UNLOCK(); }
    }
    if (!relief_media_is_playing()) { LOCK(); s_media.opening = false; if (s_media.stat_end == 0) s_media.stat_end = 1; UNLOCK(); }
}
bool relief_media_stats(relief_media_stats_t *out)
{
    if (!out) return false;
    LOCK();
    memset(out, 0, sizeof(*out));
    out->samples = s_media.samples;
    out->frames = s_media.stat_frames;
    out->wall_ms = s_media.stat_wall_ms;
    out->end_reason = s_media.stat_end;
    UNLOCK();
    return true;
}
