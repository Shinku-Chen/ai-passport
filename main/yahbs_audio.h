// main/yahbs_audio.h —— BGM/环境雨/效果音三通道；start/stop 有 ACK，写失败上报。
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef enum {
    YAHBS_AUDIO_CANCEL_NONE = 0,
    YAHBS_AUDIO_CANCELED_BEFORE_ADMIT = 1,
    YAHBS_AUDIO_ALREADY_ADMITTED = 2,
} yahbs_audio_cancel_state_t;

typedef enum {
    YAHBS_AUDIO_IDLE = 0,
    YAHBS_AUDIO_STARTING,
    YAHBS_AUDIO_PLAYING,
    YAHBS_AUDIO_STOPPING,
    YAHBS_AUDIO_ERROR,
} yahbs_audio_state_t;

enum {
    YAHBS_AUDIO_CH_BGM = 0,
    YAHBS_AUDIO_CH_AMB = 1,
    YAHBS_AUDIO_CH_SE = 2,
};

enum { YAHBS_AUDIO_CMD_PLAY = 1, YAHBS_AUDIO_CMD_STOP = 2 };

typedef struct {
    uint8_t kind;
    uint8_t ch;
    uint8_t volume;
    uint16_t fade_ms;
    int32_t asset;
} yahbs_audio_cmd_t;

typedef struct {
    uint32_t gen;
    int32_t asset;
    uint8_t state;
    bool loop;
    uint32_t played;
    uint8_t volume;
    bool ack_started;   // first block containing this channel was written OK
    bool ack_stopped;   // channel stopped producing; not a DAC-drain claim
    uint8_t cancel_state;   // YAHBS_AUDIO_CANCEL_*
    bool in_flight;         // one block is admitted but not yet written
} yahbs_audio_ch_t;

bool yahbs_audio_init(uint8_t master_volume);
bool yahbs_audio_ready(void);
bool yahbs_audio_can_enqueue(int n);   // capacity check for transactional loads
void yahbs_audio_set_master(uint8_t volume);

// All calls enqueue a command for the audio owner and never block on I2S.
// false = command queue full or audio not initialized (caller must surface it).
bool yahbs_audio_play_bgm(int32_t asset, uint16_t enter_ms, uint8_t volume);
bool yahbs_audio_stop_bgm(uint16_t fade_ms);
bool yahbs_audio_play_amb(int32_t asset, uint8_t volume, uint16_t fade_ms);
bool yahbs_audio_stop_amb(uint16_t fade_ms);
bool yahbs_audio_play_se(int32_t asset, uint8_t volume);
bool yahbs_audio_stop_se(uint16_t fade_ms);

void yahbs_audio_status(yahbs_audio_ch_t *bgm, yahbs_audio_ch_t *amb,
                        yahbs_audio_ch_t *se);
uint32_t yahbs_audio_gen(int ch);

bool yahbs_audio_submit(const yahbs_audio_cmd_t *cmds, int n, uint32_t *tokens);

// 1=acknowledged, 0=pending, -1=failed. PLAY ACKs after the first successful
// sink write containing decoded samples; STOP ACKs when the owner stops
// producing samples (not a claim that the DAC has drained).
int yahbs_audio_req_poll(uint8_t ch, uint32_t token, bool stop,
                         char *err, size_t errlen);

// Invalidate requests without consuming command-queue space. The owner skips
// queued commands carrying these tokens and releases a channel that has already
// applied one. Cancellation is independent of queue capacity.
bool yahbs_audio_cancel(const uint32_t *tokens, const uint8_t *chs, int n);
const char *yahbs_audio_take_fault(void);
