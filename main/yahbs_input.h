// main/yahbs_input.h —— 回调只入队；出队必须已持有 GUI 锁。
#pragma once

#include <stdbool.h>
#include <stdint.h>

#define YAHBS_INPUT_CAP 32

enum {
    YAHBS_EV_PRESS = 0,
    YAHBS_EV_CLICK = 1,
    YAHBS_EV_DOUBLE = 2,
    YAHBS_EV_LONG = 3,
    YAHBS_EV_RELEASE = 4,
};

typedef struct {
    uint8_t btn;
    uint8_t ev;
} yahbs_input_ev_t;

void yahbs_input_reset(void);
bool yahbs_input_push(uint8_t btn, uint8_t ev);   // callback context, never blocks
uint32_t yahbs_input_count(void);
bool yahbs_input_pop(yahbs_input_ev_t *out);      // caller holds the GUI lock
bool yahbs_input_take_overflow(void);             // sticky until taken
uint32_t yahbs_input_take_lost_release(void);     // button mask
uint32_t yahbs_input_dropped(void);
uint8_t yahbs_input_pending_release_mask(void);
