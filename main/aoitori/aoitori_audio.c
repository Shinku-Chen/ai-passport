// main/aoitori/aoitori_audio.c —— 生产 Opus 播放路径。
//
// 生命周期与 stop ACK 参照已验收移植：IDLE → STARTING → ACTIVE → STOPPING。
// stop 只在 decoder 真正 destroy 之后返回成功；创建在途时用 generation 复核，
// 不会泄漏也不会把“还没创建”当成已停止。
#include "aoitori_audio.h"

#include "bsp_audio.h"
#include "opus.h"

#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#ifdef ESP_PLATFORM
#include "esp_heap_caps.h"
#endif

#include <string.h>

static const char *TAG = "aoiaudio";
#define AUDIO_RATE 48000
#define AUDIO_SAMPLES 2880          // 60 ms at 48 kHz
#define AUDIO_STACK 12288           // target SILK VLA chain exceeds 7.8 KiB
#define AUDIO_PRIO 6
#define AUDIO_VOLUME 65
#define STOP_TIMEOUT_MS 400

typedef enum { AUD_IDLE = 0, AUD_STARTING, AUD_ACTIVE, AUD_STOPPING } aud_state_t;
typedef enum { DECODE_DONE, DECODE_CANCELLED, DECODE_FAILED } decode_result_t;

static aoi_pack_t *s_pk;
static TaskHandle_t s_task;
static volatile int s_want = AOI_AUDIO_NONE;
static volatile int s_track = AOI_AUDIO_NONE;
static volatile bool s_loop;
static volatile aud_state_t s_state = AUD_IDLE;
static volatile uint32_t s_gen;
static volatile bool s_run;
static volatile bool s_fault;
static volatile uint32_t s_samples;
static volatile uint32_t s_packets;
static volatile uint32_t s_last_us;

static portMUX_TYPE s_mux = portMUX_INITIALIZER_UNLOCKED;
static OpusDecoder *s_dec;
static int16_t s_pcm[AUDIO_SAMPLES];

#define LOCK() portENTER_CRITICAL(&s_mux)
#define UNLOCK() portEXIT_CRITICAL(&s_mux)

static void destroy_decoder(void)
{
    LOCK();
    OpusDecoder *dec = s_dec;
    UNLOCK();
    if (dec) {
        // In-place decoder borrows the text/alpha arena; no second 17.8 KiB
        // heap allocation and no free() of caller-owned storage.
        aoi_pack_scratch_release(s_pk, AOI_SCRATCH_AUDIO);
        LOCK();
        if (s_dec == dec) s_dec = NULL;
        UNLOCK();
    }
}

static uint16_t packet_len(const aoi_audio_t *a, uint32_t index)
{
    if (index >= a->packets) return 0;
    return (uint16_t)(s_pk->audio_index[a->packet_index + index * 2u] |
                      (s_pk->audio_index[a->packet_index + index * 2u + 1u] << 8));
}

static decode_result_t decode_once(const aoi_audio_t *a, OpusDecoder *dec,
                                   uint32_t gen, int track)
{
    uint32_t data = a->data_off;
    uint32_t emitted = 0;
    uint32_t skip = a->pre_skip;
    uint32_t packets = 0;
    int64_t wall0 = esp_timer_get_time();
    uint64_t total_us = 0;
    uint32_t max_us = 0;

    if (opus_decoder_ctl(dec, OPUS_RESET_STATE) != OPUS_OK) return DECODE_FAILED;
    for (uint32_t i = 0; i < a->packets && emitted < a->samples; ++i) {
        LOCK();
        const bool cancelled = s_gen != gen || s_want != track || !s_run || s_fault;
        UNLOCK();
        if (cancelled) return DECODE_CANCELLED;
        const uint16_t len = packet_len(a, i);
        if (!len || data + len > s_pk->sec_size[AOI_SEC_AUDIO_PACKETS]) {
            ESP_LOGE(TAG, "packet %u out of range", (unsigned)i);
            return DECODE_FAILED;
        }
        const int64_t t0 = esp_timer_get_time();
        const int n = opus_decode(dec, s_pk->audio_packets + data, len, s_pcm,
                                  AUDIO_SAMPLES, 0);
        const uint32_t us = (uint32_t)(esp_timer_get_time() - t0);
        LOCK(); s_last_us = us; UNLOCK();
        total_us += us;
        if (us > max_us) max_us = us;
        packets++;
        data += len;
        if (n < 0) {
            ESP_LOGE(TAG, "opus_decode %d", n);
            return DECODE_FAILED;
        }
        int start = 0;
        if (skip) {
            start = (int)(skip < (uint32_t)n ? skip : (uint32_t)n);
            skip -= (uint32_t)start;
        }
        int frames = n - start;
        if (frames > 0) {
            if (emitted + (uint32_t)frames > a->samples)
                frames = (int)(a->samples - emitted);
            if (frames > 0) {
                // Cancellation and frame admission share one short critical
                // section. A cancel that wins here contributes no sink block;
                // an admission that wins may complete at most this block.
                LOCK();
                const bool admitted = s_run && !s_fault && s_gen == gen &&
                                      s_want == track;
                UNLOCK();
                if (!admitted) return DECODE_CANCELLED;
                const esp_err_t werr = bsp_audio_write(
                    s_pcm + start, (size_t)frames * sizeof(s_pcm[0]));
                if (werr != ESP_OK) {
                    ESP_LOGE(TAG, "i2s write failed");
                    return DECODE_FAILED;
                }
                // The first successful sink write is the START ACK, but only
                // if this generation is still the current request. A late
                // write after stop/switch must not install or count a track.
                LOCK();
                const bool current = s_run && !s_fault && s_gen == gen &&
                                     s_want == track;
                if (current) {
                    if (s_state == AUD_STARTING) {
                        s_state = AUD_ACTIVE;
                        s_track = track;
                    }
                    s_samples += (uint32_t)frames;
                    s_packets++;
                }
                UNLOCK();
                if (!current) return DECODE_CANCELLED;
                emitted += (uint32_t)frames;
            }
        }
    }
    ESP_LOGI(TAG, "track %d summary: %u/%u samples, %u packets, wall %u ms, "
                  "opus avg %u/max %u us",
             track, (unsigned)emitted, (unsigned)a->samples, (unsigned)packets,
             (unsigned)((esp_timer_get_time() - wall0) / 1000),
             packets ? (unsigned)(total_us / packets) : 0u, (unsigned)max_us);
    return emitted >= a->samples ? DECODE_DONE : DECODE_FAILED;
}

static void audio_task(void *arg)
{
    (void)arg;
    if (bsp_audio_init() != ESP_OK) {
        ESP_LOGE(TAG, "bsp_audio_init failed");
        LOCK(); s_fault = true; s_state = AUD_IDLE; s_track = AOI_AUDIO_NONE; UNLOCK();
        LOCK(); s_task = NULL; UNLOCK();
        vTaskDelete(NULL);
        return;
    }
    // Non-zero volume before the first format/write: BSP static volume is 0.
    bsp_audio_set_volume(AUDIO_VOLUME);

    for (;;) {
        LOCK();
        const bool run_now = s_run;
        UNLOCK();
        if (!run_now) break;
        int track;
        uint32_t gen;
        bool loop;
        LOCK();
        track = s_want;
        gen = s_gen;
        loop = s_loop;
        const bool idle = (track == AOI_AUDIO_NONE || s_fault);
        if (!idle) {
            s_state = AUD_STARTING;
            s_track = track;
        }
        UNLOCK();
        if (idle) {
            if (s_dec || s_state != AUD_IDLE) {
                destroy_decoder();
                LOCK();
                if (s_want == AOI_AUDIO_NONE || s_fault) {
                    s_state = AUD_IDLE;
                    s_track = AOI_AUDIO_NONE;
                }
                UNLOCK();
            }
            vTaskDelay(pdMS_TO_TICKS(20));
            continue;
        }
        LOCK();
        const bool wanted = s_run && !s_fault && s_gen == gen && s_want == track;
        if (!wanted && s_want == AOI_AUDIO_NONE) {
            s_state = AUD_IDLE;
            s_track = AOI_AUDIO_NONE;
        }
        UNLOCK();
        if (!wanted) continue;

        const int need = opus_decoder_get_size(1);
        if (need <= 0 || (size_t)need > sizeof(s_pk->cache)) {
            LOCK();
            if (s_gen == gen && s_want == track) {
                s_fault = true; s_want = AOI_AUDIO_NONE;
                s_state = AUD_IDLE; s_track = AOI_AUDIO_NONE;
            }
            UNLOCK();
            continue;
        }
        OpusDecoder *dec = aoi_pack_scratch_acquire(s_pk, AOI_SCRATCH_AUDIO,
                                                    (size_t)need);
        if (!dec) {
            // A bounded reader lease can be in flight. Keep the request
            // pending (want stays set) but release the track/state so stop
            // can acknowledge cancellation before any decoder exists.
            LOCK();
            if (s_gen == gen && s_want == track) {
                s_state = AUD_IDLE;
                s_track = AOI_AUDIO_NONE;
            }
            UNLOCK();
            vTaskDelay(pdMS_TO_TICKS(5));
            continue;
        }
        const int err = opus_decoder_init(dec, AUDIO_RATE, 1);
        if (err != OPUS_OK) {
            aoi_pack_scratch_release(s_pk, AOI_SCRATCH_AUDIO);
            ESP_LOGE(TAG, "opus_decoder_init %d", err);
            LOCK();
            if (s_gen == gen && s_want == track) {
                s_fault = true; s_want = AOI_AUDIO_NONE;
                s_state = AUD_IDLE; s_track = AOI_AUDIO_NONE;
            }
            UNLOCK();
            continue;
        }
        LOCK();
        const bool current = s_run && !s_fault && s_gen == gen && s_want == track;
        if (current) s_dec = dec;
        if (!current && s_want == AOI_AUDIO_NONE) {
            s_state = AUD_IDLE;
            s_track = AOI_AUDIO_NONE;
        }
        UNLOCK();
        if (!current) {
            if (s_dec == dec) destroy_decoder();
            else aoi_pack_scratch_release(s_pk, AOI_SCRATCH_AUDIO);
            continue;
        }
        if (bsp_audio_set_format(AUDIO_RATE, 16, 1) != ESP_OK) {
            ESP_LOGE(TAG, "48 kHz mono format rejected");
            destroy_decoder();
            LOCK();
            if (s_gen == gen && s_want == track) {
                s_fault = true; s_want = AOI_AUDIO_NONE;
                s_state = AUD_IDLE; s_track = AOI_AUDIO_NONE;
            }
            UNLOCK();
            continue;
        }
        // Decoder + format succeeded, but STARTING remains until the first
        // successful sink write. _playing is false through this window.
        LOCK();
        if (s_gen == gen && s_want == track && !s_fault) {
            s_state = AUD_STARTING;
            s_track = track;
        }
        UNLOCK();
#ifdef ESP_PLATFORM
        ESP_LOGI(TAG, "start track=%d decoder=%d arena=%u heap=%u largest=%u stack=%u",
                 track, need, (unsigned)sizeof(s_pk->cache),
                 (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
                 (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL),
                 (unsigned)uxTaskGetStackHighWaterMark(NULL));
#endif

        decode_result_t result = DECODE_DONE;
        do {
            const aoi_audio_t *a = aoi_pack_audio(s_pk, (uint16_t)track);
            if (!a) { result = DECODE_FAILED; break; }
            result = decode_once(a, dec, gen, track);
            if (result != DECODE_DONE) break;
            LOCK();
            const bool again = loop && !s_fault && s_gen == gen &&
                               s_want == track && s_run;
            UNLOCK();
            if (!again) break;
            LOCK();
            const bool run_more = s_run;
            UNLOCK();
            if (!run_more) break;
        } while (1);

        LOCK();
        const bool started = (s_state == AUD_ACTIVE);
        UNLOCK();
        if (result == DECODE_DONE && !started) result = DECODE_FAILED;

        LOCK();
        const bool clean = (s_gen == gen || s_want == AOI_AUDIO_NONE);
        if (clean) s_state = AUD_STOPPING;
        UNLOCK();
        destroy_decoder();
        LOCK();
        if (s_gen == gen || s_want == AOI_AUDIO_NONE) {
            const bool current_req = (s_gen == gen && s_want == track && !s_fault);
            s_state = AUD_IDLE;
            s_track = AOI_AUDIO_NONE;
            if (result == DECODE_FAILED && current_req) {
                s_fault = true;
                s_want = AOI_AUDIO_NONE;
            } else if (result == DECODE_DONE && s_gen == gen) {
                s_want = AOI_AUDIO_NONE;
            }
        }
        UNLOCK();
#ifdef ESP_PLATFORM
        ESP_LOGI(TAG, "idle result=%d released=1 heap=%u min=%u largest=%u stack=%u",
                 (int)result, (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
                 (unsigned)heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL),
                 (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL),
                 (unsigned)uxTaskGetStackHighWaterMark(NULL));
#endif
    }
    destroy_decoder();
    LOCK(); s_state = AUD_IDLE; s_track = AOI_AUDIO_NONE; UNLOCK();
    LOCK(); s_task = NULL; UNLOCK();
    vTaskDelete(NULL);
}

bool aoi_audio_init(aoi_pack_t *pk)
{
    if (!pk || !pk->valid) return false;
    LOCK();
    const bool busy = (s_task != NULL);
    if (!busy) {
        s_pk = pk;
        s_run = true;
        s_fault = false;
        s_want = AOI_AUDIO_NONE;
        s_track = AOI_AUDIO_NONE;
        s_state = AUD_IDLE;
        s_samples = 0;
        s_packets = 0;
        s_gen = 0;
    }
    UNLOCK();
    if (busy) return false;
    if (xTaskCreate(audio_task, "aoi_audio", AUDIO_STACK, NULL, AUDIO_PRIO, &s_task) != pdPASS) {
        LOCK(); s_task = NULL; s_run = false; UNLOCK();
        return false;
    }
    return true;
}

bool aoi_audio_play(int track, bool loop)
{
    if (track < 0 || !s_pk || (uint32_t)track >= s_pk->meta->audio_count) return false;
    LOCK();
    if (!s_task || s_fault) { UNLOCK(); return false; }
    const bool same = (s_want == track && s_state == AUD_ACTIVE &&
                       s_track == track && s_loop == loop);
    if (!same) {
        s_want = track;
        s_loop = loop;
        s_gen++;
        s_state = AUD_STARTING;
        s_track = track;
        s_samples = 0;
        s_packets = 0;
    }
    UNLOCK();
    return true;
}

bool aoi_audio_stop(void)
{
    LOCK();
    const bool have_task = (s_task != NULL);
    UNLOCK();
    if (!have_task) return true;
    LOCK();
    s_want = AOI_AUDIO_NONE;
    s_loop = false;
    if (s_state != AUD_IDLE) s_state = AUD_STOPPING;
    UNLOCK();
    for (unsigned i = 0; i < STOP_TIMEOUT_MS / 10; ++i) {
        LOCK();
        const bool done = (s_state == AUD_IDLE && s_dec == NULL &&
                           s_track == AOI_AUDIO_NONE);
        UNLOCK();
        if (done) return true;
        vTaskDelay(pdMS_TO_TICKS(10));
    }
    LOCK();
    s_fault = true;
    s_want = AOI_AUDIO_NONE;
    s_gen++;
    UNLOCK();
    return false;
}

void aoi_audio_clear_fault(void)
{
    LOCK();
    if (s_state == AUD_IDLE && s_want == AOI_AUDIO_NONE) s_fault = false;
    UNLOCK();
}

bool aoi_audio_shutdown(void)
{
    LOCK();
    const bool have_task = (s_task != NULL);
    UNLOCK();
    if (!have_task) return true;
    const bool stopped = aoi_audio_stop();
    LOCK(); s_run = false; UNLOCK();
    // The worker notices s_run on its next claim/loop check.
    for (unsigned i = 0; i < 50; ++i) {
        LOCK();
        const bool still = (s_task != NULL);
        UNLOCK();
        if (!still) break;
        vTaskDelay(pdMS_TO_TICKS(10));
    }
    LOCK();
    const bool gone = (s_task == NULL);
    UNLOCK();
    return stopped && gone;
}

int aoi_audio_track(void)
{
    LOCK();
    const int track = s_track;
    UNLOCK();
    return track;
}
bool aoi_audio_fault(void)
{
    LOCK();
    const bool fault = s_fault;
    UNLOCK();
    return fault;
}
bool aoi_audio_pending(void)
{
    LOCK();
    const bool pending = (s_want != AOI_AUDIO_NONE && s_state != AUD_ACTIVE &&
                          !s_fault);
    UNLOCK();
    return pending;
}
bool aoi_audio_playing(void)
{
    LOCK();
    const bool playing = (s_state == AUD_ACTIVE);
    UNLOCK();
    return playing;
}
uint32_t aoi_audio_samples(void)
{
    LOCK();
    const uint32_t samples = s_samples;
    UNLOCK();
    return samples;
}
uint32_t aoi_audio_packets(void)
{
    LOCK();
    const uint32_t packets = s_packets;
    UNLOCK();
    return packets;
}
uint32_t aoi_audio_last_decode_us(void)
{
    LOCK();
    const uint32_t us = s_last_us;
    UNLOCK();
    return us;
}
