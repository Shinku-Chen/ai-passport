// main/gal/gal_music.c —— libopus 解码任务 + I2S 输出。
//
// 生命周期用显式状态机 + 请求代际（generation）握手：
//   IDLE → STARTING → ACTIVE → STOPPING → IDLE
// * STARTING 在 opus_decoder_create 之前发布，所以“创建在途”不会被 stop 看成已空闲；
// * stop 记下新的 generation 并等待 IDLE 且 s_dec==NULL；
// * 任务创建完解码器后若发现 generation/want 已变，立即销毁再回 IDLE（不泄漏）；
// * 只有真正 destroy 之后才发布 IDLE 与 “music-stop (decoder released)” 日志。
#include "gal_music.h"

#include "bsp_audio.h"
#include "gal_metrics.h"
#include "opus.h"

#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "freertos/FreeRTOS.h"

#include <string.h>

#define MUSIC_SR 48000
// 默认输出音量（%）：BSP 静态值为 0，音频 owner 必须显式设置。
#define GAL_MUSIC_DEFAULT_VOLUME 65
#define MUSIC_SAMPLES 960
// 24 KB（不缩）：libopus VARDECL 是 VLA，嵌套深度随解码模式变化；
// 没有目标侧完整调用链上界前不靠孤立 .su 最大值砍栈。
#define MUSIC_STACK 24576
#define MUSIC_PRIO 6
#define STOP_TIMEOUT_MS 300

static const char *TAG = "galmusic";

// ACTIVE = 解码器就绪但尚无有效 sink；PLAYING = 首个有效 PCM 写已成功。
typedef enum { MUS_IDLE = 0, MUS_STARTING, MUS_ACTIVE, MUS_PLAYING, MUS_STOPPING } mus_state_t;

// 共享状态：全部由 s_mux 短临界区保护（不再用 volatile 充当同步）。
// writer/reader：
//   s_want/s_gen：play/stop（调用方任务）写，music_task 认领/取消读；
//   s_state/s_track/s_fault/s_dec：music_task 写，公开 getter 读；
//   s_samples/s_packets/s_last_us：music_task 写，stats 读；
//   s_task/s_run：init 写、任务退出写，stop/getter 读。
// s_pk 在 init 后只读；测试钩子与 sample_limit 只允许在启动播放前设置。
static gal_pack_t *s_pk;
static TaskHandle_t s_task;
static int s_want = GAL_MUSIC_NONE;
static int s_track = GAL_MUSIC_NONE;
static mus_state_t s_state = MUS_IDLE;
static uint32_t s_gen;          // 每次 play/stop 递增
static bool s_run;
static bool s_fault;
static uint32_t s_samples;
static uint32_t s_packets;
static uint32_t s_last_us;
static uint32_t s_destroy_count;
static uint32_t s_create_count;
uint32_t gal_music_test_sample_limit;   // 0 = 不限制（生产恒为 0；启动前设置）

#ifdef GAL_MUSIC_TEST_COMMANDS
uint32_t gal_music_test_play_count;
uint32_t gal_music_test_stop_count;
int gal_music_test_last_play = GAL_MUSIC_NONE;
#endif
static portMUX_TYPE s_mux = portMUX_INITIALIZER_UNLOCKED;

static OpusDecoder *s_dec;
static int16_t s_pcm[MUSIC_SAMPLES];

// 测试钩子：在 decoder 已分配、尚未发布 ACTIVE 之间调用（默认不设置）。
void (*gal_music_alloc_hook)(void);
void (*gal_music_prestart_hook)(void);
void (*gal_music_decode_hook)(void);
void (*gal_music_sink_hook)(void);

static void destroy_decoder(void)
{
    // 先取走指针，真正 free 在临界区外；free 完成后才清空 s_dec 并计数，
    // 所以 stop 的 IDLE+s_dec==NULL ACK 一定晚于释放。只有 music_task 调用。
    portENTER_CRITICAL(&s_mux);
    OpusDecoder *dec = s_dec;
    portEXIT_CRITICAL(&s_mux);
    if (!dec) return;
    opus_decoder_destroy(dec);
    portENTER_CRITICAL(&s_mux);
    if (s_dec == dec) s_dec = NULL;
    s_destroy_count++;
    portEXIT_CRITICAL(&s_mux);
}

static bool music_running(void)
{
    portENTER_CRITICAL(&s_mux);
    const bool running = s_run;
    portEXIT_CRITICAL(&s_mux);
    return running;
}

static bool decode_step_allowed(int track, uint32_t gen)
{
    portENTER_CRITICAL(&s_mux);
    const bool ok = s_run && s_want == track && s_gen == gen && !s_fault;
    portEXIT_CRITICAL(&s_mux);
    return ok;
}

static bool decode_track(int track, OpusDecoder *dec, uint32_t gen)
{
    const gal_audio_t a = gal_pack_audio(s_pk, (uint16_t)track);
    if (a.packets == 0 || a.samples == 0 || a.rate != MUSIC_SR) return false;
    uint32_t data = a.off;
    uint8_t packet_scratch[128];
    uint32_t skip = a.pre_skip;
    uint32_t emitted = 0;
    // 每轮起停一次的有界摘要（不含 LVGL，不逐包打印）。
    const int64_t wall0 = esp_timer_get_time();
    uint64_t opus_total = 0;
    uint32_t opus_max = 0, write_max = 0, gap_max = 0, packets = 0;
    int64_t last_write_end = 0;

    (void)opus_decoder_ctl(dec, OPUS_RESET_STATE);
    while (emitted < a.samples &&
           (gal_music_test_sample_limit == 0 || emitted < gal_music_test_sample_limit) &&
           decode_step_allowed(track, gen)) {
        gal_audio_packet_t packet;
        if (!gal_pack_audio_packet(s_pk, &a, packets, data, packet_scratch, sizeof(packet_scratch), &packet)) {
            ESP_LOGE(TAG, "track %d packet out of range", track);
            return false;
        }
        const int64_t t0 = esp_timer_get_time();
        const int n = opus_decode(dec, packet.data, packet.len, s_pcm, MUSIC_SAMPLES, 0);
        const uint32_t decode_us = (uint32_t)(esp_timer_get_time() - t0);
        portENTER_CRITICAL(&s_mux);
        s_last_us = decode_us;
        portEXIT_CRITICAL(&s_mux);
        gal_metrics_note_opus_decode(decode_us);
        opus_total += decode_us;
        if (decode_us > opus_max) opus_max = decode_us;
        packets++;
        data += packet.stored_len;
        if (gal_music_decode_hook) gal_music_decode_hook();
        if (n < 0) {
            ESP_LOGE(TAG, "track %d decode error %d", track, n);
            return false;
        }
        int start = 0;
        if (skip) {
            start = (int)(skip < (uint32_t)n ? skip : (uint32_t)n);
            skip -= (uint32_t)start;
        }
        int frames = n - start;
        if (frames > 0) {
            if (emitted + (uint32_t)frames > a.samples) frames = (int)(a.samples - emitted);
            if (frames > 0) {
                // 取消 vs 帧准入：decode 已完成，这里在短临界区里做唯一裁决。
                // 取消先到 → 0 贡献；准入先到 → 至多写这一块，写完后不再发旧代。
                portENTER_CRITICAL(&s_mux);
                const bool admitted = s_run && s_want == track && s_gen == gen && !s_fault;
                portEXIT_CRITICAL(&s_mux);
                if (!admitted) return true;
                if (gal_music_sink_hook) gal_music_sink_hook();
                const int64_t w0 = esp_timer_get_time();
                if (last_write_end) {
                    const uint32_t gap = (uint32_t)(w0 - last_write_end);
                    if (gap > gap_max) gap_max = gap;
                }
                const esp_err_t wr = bsp_audio_write(s_pcm + start, (size_t)frames * 2u);
                const uint32_t wu = (uint32_t)(esp_timer_get_time() - w0);
                if (wu > write_max) write_max = wu;
                last_write_end = esp_timer_get_time();
                if (wr != ESP_OK) {
                    ESP_LOGE(TAG, "track %d i2s write failed", track);
                    return false;
                }
                portENTER_CRITICAL(&s_mux);
                const bool current = s_run && s_want == track && s_gen == gen && !s_fault;
                if (current && s_state == MUS_ACTIVE) s_state = MUS_PLAYING;
                s_samples += (uint32_t)frames;
                s_packets++;
                portEXIT_CRITICAL(&s_mux);
                if (!current) return true;   // 已写样本不撤回；旧代不再发 PLAYING/第二块
                emitted += (uint32_t)frames;
            }
        }
        if (packets >= a.packets && emitted < a.samples) {
            ESP_LOGE(TAG, "track %d packets exhausted early", track);
            return false;
        }
    }
    // 每轮一条有界摘要：样本/包数/墙钟/opus 平均与最大/写入最大/供给间隔最大。
    ESP_LOGI(TAG,
             "track %d summary: %u samples, %u packets, wall %u ms, opus avg %u/max %u us, "
             "write_max %u us, gap_max %u us",
             track, (unsigned)emitted, (unsigned)packets,
             (unsigned)((esp_timer_get_time() - wall0) / 1000),
             packets ? (unsigned)(opus_total / packets) : 0u, (unsigned)opus_max,
             (unsigned)write_max, (unsigned)gap_max);
    gal_metrics_note_phase("music-summary");
    return true;
}

static void music_task(void *arg)
{
    (void)arg;
    // 音频外设必须由音频 owner 自己初始化：未初始化时 format 会返回
    // ESP_ERR_INVALID_STATE，不能误判成“硬件不支持 48 kHz”。
    if (bsp_audio_init() != ESP_OK) {
        ESP_LOGE(TAG, "bsp_audio_init failed; music stays disabled");
        portENTER_CRITICAL(&s_mux);
        s_fault = true;
        portEXIT_CRITICAL(&s_mux);
        gal_metrics_note_fault("audio init failed");
    } else {
        // BSP 的静态音量默认是 0，init 不会设置；必须在第一次 format/write 前给默认值，
        // 否则格式打开成功、解码正常，但输出全程静音。
        bsp_audio_set_volume(GAL_MUSIC_DEFAULT_VOLUME);
        ESP_LOGI(TAG, "audio-init ok; default volume %u%%", (unsigned)GAL_MUSIC_DEFAULT_VOLUME);
        gal_metrics_note_phase("audio-init ok");
    }

    while (music_running()) {
        // 测试钩子：停在“尚未认领”的窗口。修复后 stop 在这里返回成功，
        // 随后认领会看到 want 已清空、不会创建解码器。
        if (gal_music_prestart_hook) gal_music_prestart_hook();
        // 认领与 play/stop 的 want/gen 更新用同一个短临界区互斥：
        // stop 要么在认领之前把 want 清掉（本轮不创建），要么在认领之后
        // 改代际（创建完立即销毁）。临界区内不做分配/IO/延时。
        int track;
        uint32_t gen;
        bool idle;
        portENTER_CRITICAL(&s_mux);
        track = s_want;
        gen = s_gen;
        idle = (track == GAL_MUSIC_NONE || s_fault);
        if (!idle) s_state = MUS_STARTING;
        portEXIT_CRITICAL(&s_mux);

        if (idle) {
            bool needs_release;
            portENTER_CRITICAL(&s_mux);
            needs_release = (s_dec != NULL || s_state != MUS_IDLE);
            portEXIT_CRITICAL(&s_mux);
            if (needs_release) {
                destroy_decoder();
                portENTER_CRITICAL(&s_mux);
                s_state = MUS_IDLE;
                s_track = GAL_MUSIC_NONE;
                portEXIT_CRITICAL(&s_mux);
                gal_metrics_note_phase("music-stop (decoder released)");
            }
            vTaskDelay(pdMS_TO_TICKS(20));
            continue;
        }


        int err = 0;
        OpusDecoder *dec = opus_decoder_create(MUSIC_SR, 1, &err);
        if (gal_music_alloc_hook) gal_music_alloc_hook();
        if (err != OPUS_OK || !dec) {
            ESP_LOGE(TAG, "opus decoder create failed %d", err);
            gal_metrics_note_fault("opus decoder create failed");
            portENTER_CRITICAL(&s_mux);
            s_state = MUS_IDLE;
            s_fault = true;
            portEXIT_CRITICAL(&s_mux);
            continue;
        }
        // 创建期间可能已收到 stop/切轨：在短临界区里复核代际，过期就销毁。
        bool stale;
        portENTER_CRITICAL(&s_mux);
        s_dec = dec;
        s_create_count++;
        stale = (s_gen != gen || s_want != track);
        portEXIT_CRITICAL(&s_mux);
        if (stale) {
            destroy_decoder();
            portENTER_CRITICAL(&s_mux);
            s_state = MUS_IDLE;
            portEXIT_CRITICAL(&s_mux);
            continue;
        }
        if (bsp_audio_set_format(MUSIC_SR, 16, 1) != ESP_OK) {
            ESP_LOGE(TAG, "48 kHz mono format rejected");
            gal_metrics_note_fault("audio format rejected");
            destroy_decoder();
            portENTER_CRITICAL(&s_mux);
            s_state = MUS_IDLE;
            s_fault = true;
            portEXIT_CRITICAL(&s_mux);
            continue;
        }
        portENTER_CRITICAL(&s_mux);
        s_state = MUS_ACTIVE;
        s_track = track;
        portEXIT_CRITICAL(&s_mux);
        gal_metrics_note_phase(track == GAL_MUSIC_TITLE ? "music-start title (opus live)"
                                                        : "music-start op (opus live)");
        const bool ok = decode_track(track, dec, gen);
        portENTER_CRITICAL(&s_mux);
        s_state = MUS_STOPPING;
        portEXIT_CRITICAL(&s_mux);
        destroy_decoder();
        // 解码器释放后一次性发布一致的 IDLE 元组：state=IDLE、track=NONE。
        // 循环意图只保留在 want/gen 里，不能靠“跳过清 track”表达。
        portENTER_CRITICAL(&s_mux);
        s_state = MUS_IDLE;
        s_track = GAL_MUSIC_NONE;
        portEXIT_CRITICAL(&s_mux);
        bool loop;
        portENTER_CRITICAL(&s_mux);
        loop = ok && s_gen == gen && s_want == track && !s_fault &&
               track == GAL_MUSIC_TITLE;
        if (!ok) {
            s_fault = true;
            s_want = GAL_MUSIC_NONE;
        } else if (!loop && s_gen == gen) {
            s_want = GAL_MUSIC_NONE;
        }
        portEXIT_CRITICAL(&s_mux);
        if (!ok) gal_metrics_note_fault("decode_track failed");
        if (loop) {
            // 标题曲自然循环：want/gen 未变，下一轮重新认领并创建解码器。
            continue;
        }
        gal_metrics_note_phase("music-stop (decoder released)");
    }
    destroy_decoder();
    portENTER_CRITICAL(&s_mux);
    s_state = MUS_IDLE;
    s_task = NULL;
    portEXIT_CRITICAL(&s_mux);
    vTaskDelete(NULL);
}

void *gal_music_task_handle(void)
{
    portENTER_CRITICAL(&s_mux);
    void *task = (void *)s_task;
    portEXIT_CRITICAL(&s_mux);
    return task;
}

bool gal_music_decoder_live(void)
{
    portENTER_CRITICAL(&s_mux);
    const bool live = s_dec != NULL;
    portEXIT_CRITICAL(&s_mux);
    return live;
}

uint32_t gal_music_destroy_count(void)
{
    portENTER_CRITICAL(&s_mux);
    const uint32_t n = s_destroy_count;
    portEXIT_CRITICAL(&s_mux);
    return n;
}

uint32_t gal_music_create_count(void)
{
    portENTER_CRITICAL(&s_mux);
    const uint32_t n = s_create_count;
    portEXIT_CRITICAL(&s_mux);
    return n;
}

bool gal_music_fault(void)
{
    portENTER_CRITICAL(&s_mux);
    const bool fault = s_fault;
    portEXIT_CRITICAL(&s_mux);
    return fault;
}

bool gal_music_init(gal_pack_t *pk)
{
    s_pk = pk;   // 此后只读；任务在下面创建
    portENTER_CRITICAL(&s_mux);
    const bool exists = (s_task != NULL);
    portEXIT_CRITICAL(&s_mux);
    if (exists) return true;
    portENTER_CRITICAL(&s_mux);
    s_run = true;
    s_fault = false;
    portEXIT_CRITICAL(&s_mux);
    TaskHandle_t task = NULL;
    if (xTaskCreate(music_task, "gal_music", MUSIC_STACK, NULL, MUSIC_PRIO, &task) != pdPASS) {
        portENTER_CRITICAL(&s_mux);
        s_run = false;
        portEXIT_CRITICAL(&s_mux);
        return false;
    }
    portENTER_CRITICAL(&s_mux);
    s_task = task;
    portEXIT_CRITICAL(&s_mux);
    return true;
}

void gal_music_play(int track)
{
#ifdef GAL_MUSIC_TEST_COMMANDS
    gal_music_test_play_count++;
    gal_music_test_last_play = track;
#endif
    if (track < 0 || !s_pk || track >= s_pk->audio_count) {
        portENTER_CRITICAL(&s_mux);
        s_want = GAL_MUSIC_NONE;
        s_gen++;
        portEXIT_CRITICAL(&s_mux);
        return;
    }
    portENTER_CRITICAL(&s_mux);
    if (s_fault) {
        portEXIT_CRITICAL(&s_mux);
        return;
    }
    s_want = track;
    s_gen++;
    portEXIT_CRITICAL(&s_mux);
}

bool gal_music_stop(void)
{
#ifdef GAL_MUSIC_TEST_COMMANDS
    gal_music_test_stop_count++;
#endif
    portENTER_CRITICAL(&s_mux);
    s_want = GAL_MUSIC_NONE;
    s_gen++;
    TaskHandle_t task = s_task;
    portEXIT_CRITICAL(&s_mux);
    if (!task) return true;
    for (int i = 0; i < STOP_TIMEOUT_MS / 10; i++) {
        // IDLE 只在 destroy 之后发布；读侧与任务写侧用同一个短临界区。
        bool idle;
        portENTER_CRITICAL(&s_mux);
        idle = (s_state == MUS_IDLE && s_dec == NULL && s_track == GAL_MUSIC_NONE);
        portEXIT_CRITICAL(&s_mux);
        if (idle) return true;
        vTaskDelay(pdMS_TO_TICKS(10));
    }
    portENTER_CRITICAL(&s_mux);
    const bool alive = (s_task != NULL);
    if (alive) s_fault = true;
    portEXIT_CRITICAL(&s_mux);
    if (alive) {
        ESP_LOGW(TAG, "stop timeout, marking fault");
        gal_metrics_note_fault("music stop timeout");
    }
    return !alive;
}

int gal_music_track(void)
{
    portENTER_CRITICAL(&s_mux);
    const int track = s_track;
    portEXIT_CRITICAL(&s_mux);
    return track;
}

bool gal_music_playing(void)
{
    portENTER_CRITICAL(&s_mux);
    const bool playing = s_state == MUS_PLAYING;
    portEXIT_CRITICAL(&s_mux);
    return playing;
}

int gal_music_requested_track(void)
{
    portENTER_CRITICAL(&s_mux);
    const int track = s_want;
    portEXIT_CRITICAL(&s_mux);
    return track;
}

void gal_music_stats(uint32_t *samples, uint32_t *packets, uint32_t *last_us)
{
    portENTER_CRITICAL(&s_mux);
    const uint32_t s = s_samples;
    const uint32_t p = s_packets;
    const uint32_t u = s_last_us;
    portEXIT_CRITICAL(&s_mux);
    if (samples) *samples = s;
    if (packets) *packets = p;
    if (last_us) *last_us = u;
}
