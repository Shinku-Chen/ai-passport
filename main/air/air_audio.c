// main/air/air_audio.c —— 6 kHz 单声道 IMA ADPCM 流式播放（音频速率由 pack 提供）。
#include "air_audio.h"

#include "bsp_audio.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include <string.h>

static const char *TAG = "air_audio";

#define BLOCK_SAMPLES 2048
#define BLOCK_BYTES 1024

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
static int16_t s_pcm[BLOCK_SAMPLES];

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
    for (;;) {
        audio_snapshot_t req;
        audio_snapshot(&req);
        if (!req.playing) {
            vTaskDelay(pdMS_TO_TICKS(20));
            continue;
        }
        const air_audio_t *track = req.pack ? air_audio(req.pack, req.kind) : NULL;
        if (!req.pack || !track || track->len < 4) {
            audio_finish(req.generation);
            continue;
        }
        (void)bsp_audio_set_format(track->rate, 16, 1);
        bsp_audio_set_volume(req.volume);
        const uint8_t *data = req.pack->imgdata + track->off;
        uint32_t pos = 0;
        bool interrupted = false;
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
            for (int i = 0; i < BLOCK_SAMPLES; ++i) {
                const uint8_t b = nibbles[i >> 1];
                const uint8_t nib = (i & 1) ? (b & 0x0F) : (b >> 4);
                const int step = step_table[index];
                int diff = step >> 3;
                if (nib & 4) diff += step;
                if (nib & 2) diff += step >> 1;
                if (nib & 1) diff += step >> 2;
                predictor += (nib & 8) ? -diff : diff;
                if (predictor > 32767) predictor = 32767;
                if (predictor < -32768) predictor = -32768;
                index += index_table[nib & 7];
                if (index < 0) index = 0;
                if (index > 88) index = 88;
                s_pcm[i] = (int16_t)predictor;
            }
            if (bsp_audio_write(s_pcm, sizeof(s_pcm)) != ESP_OK) {
                ESP_LOGW(TAG, "I2S 写入失败，停止播放");
                audio_finish(req.generation);
                interrupted = true;
                break;
            }
            pos += 4 + BLOCK_BYTES;
        }
        if (interrupted) {
            continue;
        }
        if (audio_block_is_current(req.generation) && req.loop) {
            vTaskDelay(pdMS_TO_TICKS(30));
            continue;
        }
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
    return xTaskCreate(audio_task, "air_audio", 4096, NULL, 4, &s_task) == pdPASS;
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
#endif
