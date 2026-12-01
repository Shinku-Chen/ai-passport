// main/yahbs_audio.c —— Ogg/Opus 固定点解码，24kHz 单声道混音，三通道并发。
//
// 与 BSP 的字节帧契约：bsp_audio_set_format(24000,16,1)，写入的是 16bit
// 小端单声道样本（2 字节/帧），channel_mask 由 BSP 固定为 slot 0。
// start ACK 在包含该通道样本的块成功写回之后才成立；stop ACK 只表示
// 该通道不再产生样本，不声称 I2S/DAC 已排空。
#include "yahbs_audio.h"

#include "bsp_audio.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "opus.h"
#include "yahbs_pack.h"

#include <stdio.h>
#include <string.h>

static const char *TAG = "yahbs_audio";

#define RATE 24000
#define TICK_MS 10
#define TICK_SAMPLES (RATE / 100)
#define PCM_CAP 1920
#define PKT_CAP 2048
#define MAX_FRAME 960
#define CMD_CAP 8
#define CH_BGM 0
#define CH_AMB 1
#define CH_SE 2
#define CH_COUNT 3

typedef struct {
    const uint8_t *data;
    uint32_t len;
    uint32_t page_pos;
    uint32_t page_end;
    uint16_t seg_i;
    uint16_t nseg;
    uint16_t body_off;
    uint32_t packet_index;
    bool page_valid;
    bool eof;
    uint8_t pkt[PKT_CAP];
    uint32_t pkt_len;
} ogg_t;

typedef struct {
    ogg_t ogg;
    OpusDecoder *dec;
    int16_t pcm[PCM_CAP];
    uint32_t pos, len;
    uint32_t skip_left;
    uint32_t played;
    uint16_t pre_skip;
    uint32_t total;
    uint32_t produced;
    int32_t asset;
    uint32_t gen;
    uint8_t state;
    uint8_t vol;
    bool loop;
    bool ack_started;
    bool ack_stopped;
    bool cancel_requested;
    bool frame_in_flight;
    uint8_t cancel_state;
    uint16_t gain;
    uint16_t fade_ms;
    uint16_t fade_elapsed;
    bool fading_in;
    bool fading_out;
} chan_t;

typedef enum { CMD_PLAY, CMD_STOP, CMD_MASTER } cmd_kind_t;

typedef struct {
    uint8_t kind;
    uint8_t ch;
    uint8_t vol;
    uint16_t fade_ms;
    int32_t asset;
    uint32_t token;
} cmd_t;

static chan_t s_ch[CH_COUNT];
static uint8_t s_master = 70;
static bool s_inited;
static bool s_failed;
static QueueHandle_t s_cmd_q;
static TaskHandle_t s_task;
static uint32_t s_next_token;
static uint32_t s_last_token[CH_COUNT];
#define CANCEL_CAP 16
typedef struct { uint32_t token; uint8_t ch; } cancel_entry_t;
static cancel_entry_t s_cancel[CANCEL_CAP];
static uint8_t s_cancel_head;
static uint8_t s_cancel_count;
static uint32_t s_cancel_upto[CH_COUNT];
static portMUX_TYPE s_lock = portMUX_INITIALIZER_UNLOCKED;
static char s_fault[96];

static uint16_t rd16(const uint8_t *p) { return (uint16_t)(p[0] | (p[1] << 8)); }

static void set_fault(const char *msg)
{
    portENTER_CRITICAL(&s_lock);
    snprintf(s_fault, sizeof(s_fault), "%s", msg);
    s_failed = true;
    portEXIT_CRITICAL(&s_lock);
    ESP_LOGE(TAG, "%s", msg);
}

static bool token_canceled_locked(uint32_t token, uint8_t ch)
{
    if (ch < CH_COUNT && token <= s_cancel_upto[ch]) return true;
    for (uint8_t i = 0; i < s_cancel_count; i++) {
        if (s_cancel[i].token == token && s_cancel[i].ch == ch) return true;
    }
    return false;
}

static void add_cancel_locked(uint32_t token, uint8_t ch)
{
    for (uint8_t i = 0; i < s_cancel_count; i++) {
        if (s_cancel[i].token == token && s_cancel[i].ch == ch) return;
    }
    s_cancel[s_cancel_head] = (cancel_entry_t){.token = token, .ch = ch};
    s_cancel_head = (uint8_t)((s_cancel_head + 1) % CANCEL_CAP);
    if (s_cancel_count < CANCEL_CAP) s_cancel_count++;
}

static void publish_state(chan_t *c, uint8_t state)
{
    portENTER_CRITICAL(&s_lock);
    c->state = state;
    portEXIT_CRITICAL(&s_lock);
}

static void publish_stopped(chan_t *c)
{
    portENTER_CRITICAL(&s_lock);
    c->ack_stopped = true;
    portEXIT_CRITICAL(&s_lock);
}

static void publish_write_error(void)
{
    portENTER_CRITICAL(&s_lock);
    for (int i = 0; i < CH_COUNT; i++) s_ch[i].state = YAHBS_AUDIO_ERROR;
    portEXIT_CRITICAL(&s_lock);
}

const char *yahbs_audio_take_fault(void)
{
    static char out[sizeof(s_fault)];
    portENTER_CRITICAL(&s_lock);
    if (!s_fault[0]) {
        portEXIT_CRITICAL(&s_lock);
        return NULL;
    }
    memcpy(out, s_fault, sizeof(out));
    s_fault[0] = 0;
    portEXIT_CRITICAL(&s_lock);
    return out;
}

static void parser_reset(ogg_t *o, const uint8_t *data, uint32_t len)
{
    memset(o, 0, sizeof(*o));
    o->data = data;
    o->len = len;
}

static bool load_page(ogg_t *o)
{
    if ((uint64_t)o->page_pos + 27u > o->len) {
        o->eof = true;
        return false;
    }
    const uint8_t *p = o->data + o->page_pos;
    if (memcmp(p, "OggS", 4) != 0 || p[4] != 0) {
        return false;
    }
    uint8_t nseg = p[26];
    if ((uint64_t)o->page_pos + 27u + nseg > o->len) return false;
    const uint8_t *seg = p + 27;
    uint32_t payload = 0;
    for (uint8_t i = 0; i < nseg; i++) payload += seg[i];
    if ((uint64_t)o->page_pos + 27u + nseg + payload > o->len) return false;
    o->seg_i = 0;
    o->nseg = nseg;
    o->body_off = 0;
    o->page_end = o->page_pos + 27u + nseg + payload;
    o->page_valid = true;
    return true;
}

// Return the next Opus packet (skipping OpusHead/OpusTags). Validates the head.
static bool next_packet(ogg_t *o, const uint8_t **out, uint32_t *out_len,
                        uint16_t *pre_skip, bool *head_ok)
{
    while (!o->eof) {
        if (!o->page_valid && !load_page(o)) {
            if (!o->eof) return false;
            break;
        }
        if (o->seg_i >= o->nseg) {
            o->page_pos = o->page_end;
            o->page_valid = false;
            continue;
        }
        const uint8_t *seg = o->data + o->page_pos + 27;
        const uint8_t *body = seg + o->nseg;
        uint8_t n = seg[o->seg_i];
        if (o->pkt_len + n > PKT_CAP) return false;
        memcpy(o->pkt + o->pkt_len, body + o->body_off, n);
        o->pkt_len += n;
        o->body_off += n;
        o->seg_i++;
        if (n == 255) continue;
        uint32_t idx = o->packet_index++;
        if (idx == 0) {
            if (o->pkt_len < 19 || memcmp(o->pkt, "OpusHead", 8) != 0 ||
                o->pkt[8] != 1 || o->pkt[9] != 1 || o->pkt[18] != 0) {
                return false;
            }
            *pre_skip = rd16(o->pkt + 10);
            *head_ok = true;
            o->pkt_len = 0;
            continue;
        }
        if (idx == 1) {
            o->pkt_len = 0;
            continue;
        }
        *out = o->pkt;
        *out_len = o->pkt_len;
        o->pkt_len = 0;
        return true;
    }
    return false;
}

static void chan_release(chan_t *c)
{
    if (c->dec) {
        opus_decoder_destroy(c->dec);
        c->dec = NULL;
    }
    c->state = YAHBS_AUDIO_IDLE;
    c->pos = c->len = 0;
    c->gain = 0;
    c->fading_in = c->fading_out = false;
}

static bool chan_open(chan_t *c, int32_t asset, uint8_t vol, bool loop,
                      uint16_t fade_ms, uint32_t token)
{
    chan_release(c);
    yahbs_asset_t a;
    if (!yahbs_pack_asset((uint32_t)asset, &a) ||
        (a.kind != YAHBS_KIND_BGM && a.kind != YAHBS_KIND_SE)) {
        set_fault("音频资源不存在");
        c->state = YAHBS_AUDIO_ERROR;
        return false;
    }
    const uint8_t *data = yahbs_pack_media(&a);
    if (!data || a.data_len < 64) {
        set_fault("音频数据越界");
        c->state = YAHBS_AUDIO_ERROR;
        return false;
    }
    int err = 0;
    c->dec = opus_decoder_create(RATE, 1, &err);
    if (!c->dec || err != OPUS_OK) {
        set_fault("Opus 解码器创建失败");
        c->state = YAHBS_AUDIO_ERROR;
        return false;
    }
    parser_reset(&c->ogg, data, a.data_len);
    c->asset = asset;
    c->gen = token;
    c->total = a.samples;
    c->produced = 0;
    c->played = 0;
    c->pre_skip = a.pre_skip;
    c->skip_left = (uint32_t)a.pre_skip * RATE / 48000u;
    c->vol = vol > 100 ? 100 : vol;
    c->loop = loop;
    c->gain = fade_ms ? 0 : 256;
    c->fade_ms = fade_ms;
    c->fade_elapsed = 0;
    c->fading_in = fade_ms != 0;
    c->fading_out = false;
    c->ack_started = false;
    c->ack_stopped = false;
    c->pos = c->len = 0;
    publish_state(c, YAHBS_AUDIO_STARTING);
    return true;
}

static void chan_stop(chan_t *c, uint16_t fade_ms)
{
    if (c->state == YAHBS_AUDIO_IDLE) {
        publish_stopped(c);
        return;
    }
    if (!fade_ms) {
        chan_release(c);
        publish_stopped(c);
        return;
    }
    c->fade_ms = fade_ms;
    c->fade_elapsed = 0;
    c->fading_in = false;
    c->fading_out = true;
    publish_state(c, YAHBS_AUDIO_STOPPING);
}

static bool chan_fill(chan_t *c)
{
    while (c->len - c->pos < TICK_SAMPLES) {
        if (c->pos > 0) {
            memmove(c->pcm, c->pcm + c->pos, (c->len - c->pos) * sizeof(int16_t));
            c->len -= c->pos;
            c->pos = 0;
        }
        if (c->len + MAX_FRAME > PCM_CAP) return true;
        const uint8_t *pkt = NULL;
        uint32_t pkt_len = 0;
        uint16_t pre_skip = 0;
        bool head_ok = false;
        if (!next_packet(&c->ogg, &pkt, &pkt_len, &pre_skip, &head_ok)) {
            if (c->ogg.eof) {
                if (c->loop) {
                    const uint8_t *data = c->ogg.data;
                    uint32_t len = c->ogg.len;
                    uint32_t gen = c->gen;
                    parser_reset(&c->ogg, data, len);
                    c->gen = gen;
                    c->produced = 0;
                    c->skip_left = (uint32_t)c->pre_skip * RATE / 48000u;
                    if (c->dec) opus_decoder_ctl(c->dec, OPUS_RESET_STATE);
                    continue;
                }
                return true;
            }
            return false;
        }
        if (head_ok) c->pre_skip = pre_skip;
        int n = opus_decode(c->dec, pkt, (opus_int32)pkt_len,
                            c->pcm + c->len, MAX_FRAME, 0);
        if (n < 0) return false;
        int skip = 0;
        if (c->skip_left) {
            skip = n < (int)c->skip_left ? n : (int)c->skip_left;
            c->skip_left -= (uint32_t)skip;
        }
        int out = n - skip;
        if (out > 0) {
            if (skip > 0) {
                memmove(c->pcm + c->len, c->pcm + c->len + skip,
                        (size_t)out * sizeof(int16_t));
            }
            if (c->produced + (uint32_t)out > c->total) {
                out = (int)(c->total - c->produced);
            }
            if (out < 0) out = 0;
            c->len += (uint32_t)out;
            c->produced += (uint32_t)out;
        }
        if (c->produced >= c->total) {
            if (c->loop) {
                const uint8_t *data = c->ogg.data;
                uint32_t len = c->ogg.len;
                uint32_t gen = c->gen;
                parser_reset(&c->ogg, data, len);
                c->gen = gen;
                c->produced = 0;
                c->skip_left = (uint32_t)c->pre_skip * RATE / 48000u;
                if (c->dec) opus_decoder_ctl(c->dec, OPUS_RESET_STATE);
            } else {
                c->ogg.eof = true;
                break;
            }
        }
    }
    return true;
}

static void chan_tick_fade(chan_t *c)
{
    if (c->fading_in) {
        c->fade_elapsed += TICK_MS;
        if (c->fade_elapsed >= c->fade_ms || c->fade_ms == 0) {
            c->gain = 256;
            c->fading_in = false;
        } else {
            c->gain = (uint16_t)((uint32_t)c->fade_elapsed * 256u / c->fade_ms);
        }
    } else if (c->fading_out) {
        c->fade_elapsed += TICK_MS;
        if (c->fade_elapsed >= c->fade_ms || c->fade_ms == 0) {
            c->gain = 0;
            c->fading_out = false;
            chan_release(c);
            publish_stopped(c);
        } else {
            c->gain = (uint16_t)(256u - (uint32_t)c->fade_elapsed * 256u / c->fade_ms);
        }
    }
}

static void apply_cmd(const cmd_t *cmd)
{
    if (cmd->kind == CMD_MASTER) {
        s_master = cmd->vol > 100 ? 100 : cmd->vol;
        return;
    }
    chan_t *c = &s_ch[cmd->ch];
    portENTER_CRITICAL(&s_lock);
    if (token_canceled_locked(cmd->token, cmd->ch)) {
        portEXIT_CRITICAL(&s_lock);
        return;
    }
    // Publish the new generation and clear all old-generation ACKs together,
    // before a potentially blocking decoder creation. A new token can never be
    // paired with the previous track's start ACK.
    c->gen = cmd->token;
    c->ack_started = false;
    c->ack_stopped = false;
    c->cancel_requested = false;
    c->frame_in_flight = false;
    c->cancel_state = YAHBS_AUDIO_CANCEL_NONE;
    if (cmd->kind == CMD_PLAY) c->state = YAHBS_AUDIO_IDLE;
    portEXIT_CRITICAL(&s_lock);

    if (cmd->kind == CMD_PLAY) {
        chan_open(c, cmd->asset, cmd->vol, cmd->ch != CH_SE, cmd->fade_ms,
                  cmd->token);
    } else {
        chan_stop(c, cmd->fade_ms);
    }
}

static void audio_task(void *arg)
{
    (void)arg;
    static int16_t mix[TICK_SAMPLES];
    TickType_t last = xTaskGetTickCount();
    for (;;) {
        cmd_t cmd;
        int processed = 0;
        while (processed < 8 && xQueueReceive(s_cmd_q, &cmd, 0) == pdTRUE) {
            apply_cmd(&cmd);
            processed++;
        }
        for (int i = 0; i < CH_COUNT; i++) chan_tick_fade(&s_ch[i]);

        for (int i = 0; i < CH_COUNT; i++) {
            chan_t *c = &s_ch[i];
            portENTER_CRITICAL(&s_lock);
            bool canceled = c->cancel_requested;
            c->cancel_requested = false;
            portEXIT_CRITICAL(&s_lock);
            if (canceled) {
                chan_release(c);
                c->asset = -1;
            }
        }

        uint32_t pos_before[CH_COUNT];
        bool active[CH_COUNT];
        for (int i = 0; i < CH_COUNT; i++) {
            chan_t *c = &s_ch[i];
            active[i] = c->state == YAHBS_AUDIO_STARTING ||
                        c->state == YAHBS_AUDIO_PLAYING ||
                        c->state == YAHBS_AUDIO_STOPPING;
            pos_before[i] = c->pos;
            if (active[i] && c->gain > 0 && !chan_fill(c)) {
                char msg[96];
                snprintf(msg, sizeof(msg), "音频解码失败(asset=%d)", (int)c->asset);
                set_fault(msg);
                publish_state(c, YAHBS_AUDIO_ERROR);
                active[i] = false;
            }
        }
        // Atomic admission for this 10 ms block. Cancellation and admission
        // use the same s_lock: either cancel_requested wins before admission
        // (CANCELED_BEFORE_ADMIT, no PCM/write), or frame_in_flight wins and
        // the current block is allowed to reach the sink (ALREADY_ADMITTED).
        for (int i = 0; i < CH_COUNT; i++) {
            if (!active[i]) continue;
            chan_t *c = &s_ch[i];
            bool canceled;
            portENTER_CRITICAL(&s_lock);
            canceled = c->cancel_requested;
            if (canceled) {
                if (c->cancel_state == YAHBS_AUDIO_CANCEL_NONE) {
                    c->cancel_state = YAHBS_AUDIO_CANCELED_BEFORE_ADMIT;
                }
                c->cancel_requested = false;
            } else {
                c->frame_in_flight = true;
            }
            portEXIT_CRITICAL(&s_lock);
            if (canceled) {
                chan_release(c);
                c->asset = -1;
                active[i] = false;
            }
        }
        memset(mix, 0, sizeof(mix));
        for (int i = 0; i < CH_COUNT; i++) {
            chan_t *c = &s_ch[i];
            if (!active[i]) continue;
            for (int k = 0; k < TICK_SAMPLES; k++) {
                int32_t v = 0;
                if (c->pos + (uint32_t)k < c->len) {
                    v = c->pcm[c->pos + k];
                }
                v = v * c->gain / 256;
                v = v * c->vol * s_master / 10000;
                int32_t acc = mix[k] + v;
                if (acc > 32767) acc = 32767;
                if (acc < -32768) acc = -32768;
                mix[k] = (int16_t)acc;
            }
        }
        esp_err_t err = bsp_audio_write(mix, sizeof(mix));
        if (err != ESP_OK) {
            set_fault("I2S 写入失败");
            for (int i = 0; i < CH_COUNT; i++) {
                s_ch[i].state = YAHBS_AUDIO_ERROR;
            }
            vTaskDelete(NULL);
        }

        // Only after the write succeeded do the consumed samples count as played.
        for (int i = 0; i < CH_COUNT; i++) {
            chan_t *c = &s_ch[i];
            if (!active[i]) continue;
            uint32_t take = TICK_SAMPLES;
            if (c->pos + take > c->len) take = c->len - c->pos;
            c->pos += take;
            c->played += take;
            bool canceled = false;
            portENTER_CRITICAL(&s_lock);
            c->frame_in_flight = false;
            canceled = c->cancel_requested ||
                       c->cancel_state == YAHBS_AUDIO_ALREADY_ADMITTED;
            if (!canceled && c->state == YAHBS_AUDIO_STARTING &&
                c->gain > 0 && take > 0) {
                c->state = YAHBS_AUDIO_PLAYING;
                c->ack_started = true;
            }
            if (canceled) c->cancel_requested = false;
            portEXIT_CRITICAL(&s_lock);
            if (canceled) {
                chan_release(c);
                c->asset = -1;
                continue;
            }
            if (c->state == YAHBS_AUDIO_PLAYING && c->ogg.eof &&
                c->pos >= c->len) {
                if (c->loop) {
                    c->ogg.eof = false;
                } else {
                    chan_release(c);
                    publish_stopped(c);
                }
            }
            (void)pos_before[i];
        }
        vTaskDelayUntil(&last, pdMS_TO_TICKS(TICK_MS));
    }
}

bool yahbs_audio_init(uint8_t master_volume)
{
    if (s_inited) return true;
    s_master = master_volume > 100 ? 100 : master_volume;
    esp_err_t e = bsp_audio_init();
    if (e == ESP_OK) e = bsp_audio_set_format(RATE, 16, 1);
    if (e != ESP_OK) {
        set_fault("codec 初始化失败");
        return false;
    }
    // The BSP starts at 0% codec volume; mastering is done in the mixer.
    bsp_audio_set_volume(100);
    s_cmd_q = xQueueCreate(CMD_CAP, sizeof(cmd_t));
    if (!s_cmd_q) {
        set_fault("音频命令队列创建失败");
        return false;
    }
    if (xTaskCreate(audio_task, "yahbs_audio", 16384, NULL, 5, &s_task) != pdPASS) {
        set_fault("音频任务创建失败");
        vQueueDelete(s_cmd_q);
        s_cmd_q = NULL;
        return false;
    }
    s_inited = true;
    return true;
}

bool yahbs_audio_ready(void) { return s_inited && !s_failed; }

bool yahbs_audio_can_enqueue(int n)
{
    if (!s_cmd_q || n < 0) return false;
    return (int)uxQueueSpacesAvailable(s_cmd_q) >= n;
}

void yahbs_audio_set_master(uint8_t volume)
{
    if (!s_cmd_q) return;
    cmd_t c = {.kind = CMD_MASTER, .vol = volume > 100 ? 100 : volume};
    (void)xQueueSend(s_cmd_q, &c, 0);
}

bool yahbs_audio_submit(const yahbs_audio_cmd_t *cmds, int n, uint32_t *tokens)
{
    if (!s_cmd_q || !cmds || n <= 0 || n > 4) return false;
    portENTER_CRITICAL(&s_lock);
    if ((int)uxQueueSpacesAvailable(s_cmd_q) < n) {
        portEXIT_CRITICAL(&s_lock);
        return false;
    }
    for (int i = 0; i < n; i++) {
        uint8_t k = cmds[i].kind == YAHBS_AUDIO_CMD_PLAY ? CMD_PLAY : CMD_STOP;
        cmd_t c = {.kind = k, .ch = cmds[i].ch,
                   .asset = cmds[i].asset, .vol = cmds[i].volume,
                   .fade_ms = cmds[i].fade_ms};
        uint32_t token = ++s_next_token;
        if (!token) token = ++s_next_token;
        c.token = token;
        s_last_token[cmds[i].ch] = token;
        if (xQueueSend(s_cmd_q, &c, 0) != pdTRUE) {
            portEXIT_CRITICAL(&s_lock);
            return false;
        }
        if (tokens) tokens[i] = token;
    }
    portEXIT_CRITICAL(&s_lock);
    return true;
}

static bool enqueue(uint8_t kind, uint8_t ch, int32_t asset, uint8_t vol,
                    uint16_t fade_ms, uint32_t *token)
{
    yahbs_audio_cmd_t c = {.kind = kind == CMD_PLAY ? YAHBS_AUDIO_CMD_PLAY
                                                     : YAHBS_AUDIO_CMD_STOP,
                           .ch = ch, .asset = asset,
                           .volume = vol, .fade_ms = fade_ms};
    return yahbs_audio_submit(&c, 1, token);
}

bool yahbs_audio_play_bgm(int32_t asset, uint16_t enter_ms, uint8_t volume)
{
    return enqueue(CMD_PLAY, CH_BGM, asset, volume, enter_ms, NULL);
}
bool yahbs_audio_stop_bgm(uint16_t fade_ms)
{
    return enqueue(CMD_STOP, CH_BGM, -1, 0, fade_ms, NULL);
}
bool yahbs_audio_play_amb(int32_t asset, uint8_t volume, uint16_t fade_ms)
{
    return enqueue(CMD_PLAY, CH_AMB, asset, volume, fade_ms, NULL);
}
bool yahbs_audio_stop_amb(uint16_t fade_ms)
{
    return enqueue(CMD_STOP, CH_AMB, -1, 0, fade_ms, NULL);
}
bool yahbs_audio_play_se(int32_t asset, uint8_t volume)
{
    return enqueue(CMD_PLAY, CH_SE, asset, volume, 0, NULL);
}
bool yahbs_audio_stop_se(uint16_t fade_ms)
{
    return enqueue(CMD_STOP, CH_SE, -1, 0, fade_ms, NULL);
}

void yahbs_audio_status(yahbs_audio_ch_t *bgm, yahbs_audio_ch_t *amb,
                        yahbs_audio_ch_t *se)
{
    yahbs_audio_ch_t *out[CH_COUNT] = {bgm, amb, se};
    portENTER_CRITICAL(&s_lock);
    for (int i = 0; i < CH_COUNT; i++) {
        if (!out[i]) continue;
        out[i]->gen = s_ch[i].gen;
        out[i]->asset = s_ch[i].asset;
        out[i]->state = s_ch[i].state;
        out[i]->loop = s_ch[i].loop;
        out[i]->played = s_ch[i].played;
        out[i]->volume = s_ch[i].vol;
        out[i]->ack_started = s_ch[i].ack_started;
        out[i]->ack_stopped = s_ch[i].ack_stopped;
        out[i]->cancel_state = s_ch[i].cancel_state;
        out[i]->in_flight = s_ch[i].frame_in_flight;
    }
    portEXIT_CRITICAL(&s_lock);
}

bool yahbs_audio_cancel(const uint32_t *tokens, const uint8_t *chs, int n)
{
    if (!tokens || !chs || n <= 0) return false;
    portENTER_CRITICAL(&s_lock);
    for (int i = 0; i < n; i++) {
        if (chs[i] >= CH_COUNT) continue;
        add_cancel_locked(tokens[i], chs[i]);
        if (s_cancel_upto[chs[i]] < tokens[i]) s_cancel_upto[chs[i]] = tokens[i];
        if (s_ch[chs[i]].gen == tokens[i]) {
            chan_t *c = &s_ch[chs[i]];
            c->cancel_requested = true;
            if (c->frame_in_flight || c->ack_started) {
                c->cancel_state = YAHBS_AUDIO_ALREADY_ADMITTED;
            } else if (c->cancel_state == YAHBS_AUDIO_CANCEL_NONE) {
                c->cancel_state = YAHBS_AUDIO_CANCELED_BEFORE_ADMIT;
            }
        }
    }
    portEXIT_CRITICAL(&s_lock);
    return true;
}

uint32_t yahbs_audio_gen(int ch)
{
    if (ch < 0 || ch >= CH_COUNT) return 0;
    portENTER_CRITICAL(&s_lock);
    uint32_t g = s_last_token[ch];
    portEXIT_CRITICAL(&s_lock);
    return g;
}

int yahbs_audio_req_poll(uint8_t ch, uint32_t token, bool stop,
                         char *err, size_t errlen)
{
    if (ch >= CH_COUNT || token == 0) {
        if (err && errlen) snprintf(err, errlen, "invalid audio token");
        return -1;
    }
    portENTER_CRITICAL(&s_lock);
    bool failed = s_failed;
    bool canceled = token_canceled_locked(token, ch);
    uint32_t last = s_last_token[ch];
    uint32_t applied = s_ch[ch].gen;
    uint8_t state = s_ch[ch].state;
    bool started = s_ch[ch].ack_started;
    bool stopped = s_ch[ch].ack_stopped;
    char fault[sizeof(s_fault)];
    memcpy(fault, s_fault, sizeof(fault));
    portEXIT_CRITICAL(&s_lock);
    if (failed) {
        if (err && errlen) snprintf(err, errlen, "%s", fault[0] ? fault : "audio owner failed");
        return -1;
    }
    if (canceled) {
        if (err && errlen) snprintf(err, errlen, "audio request canceled");
        return -1;
    }
    if (last != token) {
        if (err && errlen) snprintf(err, errlen, "audio request superseded");
        return -1;
    }
    if (applied != token) return 0;
    if (state == YAHBS_AUDIO_ERROR) {
        if (err && errlen) snprintf(err, errlen, "%s", fault[0] ? fault : "audio request failed");
        return -1;
    }
    if (stop) return stopped ? 1 : 0;
    return started ? 1 : 0;
}
