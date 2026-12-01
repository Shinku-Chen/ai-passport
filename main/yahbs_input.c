// main/yahbs_input.c —— 有界单 FIFO，顺序保持；丢键/丢 RELEASE 会留下可见故障。
#include "yahbs_input.h"

#include "freertos/FreeRTOS.h"
#include <string.h>

static portMUX_TYPE s_mux = portMUX_INITIALIZER_UNLOCKED;
static yahbs_input_ev_t s_buf[YAHBS_INPUT_CAP];
static uint8_t s_head, s_tail, s_count;
static uint8_t s_pressed;      // buttons currently down (from PRESS/RELEASE)
static uint8_t s_lost_release;
static uint32_t s_dropped;
static uint32_t s_overflow;

void yahbs_input_reset(void)
{
    portENTER_CRITICAL(&s_mux);
    s_head = s_tail = s_count = 0;
    s_pressed = s_lost_release = 0;
    s_dropped = s_overflow = 0;
    portEXIT_CRITICAL(&s_mux);
}

bool yahbs_input_push(uint8_t btn, uint8_t ev)
{
    bool ok = true;
    portENTER_CRITICAL(&s_mux);
    if (s_count >= YAHBS_INPUT_CAP) {
        ok = false;
        s_dropped++;
        s_overflow = 1;
        if (ev == YAHBS_EV_RELEASE && btn < 8) s_lost_release |= (uint8_t)(1u << btn);
    } else {
        s_buf[s_tail] = (yahbs_input_ev_t){.btn = btn, .ev = ev};
        s_tail = (uint8_t)((s_tail + 1) % YAHBS_INPUT_CAP);
        s_count++;
        if (btn < 8) {
            if (ev == YAHBS_EV_PRESS) s_pressed |= (uint8_t)(1u << btn);
            else if (ev == YAHBS_EV_RELEASE) s_pressed &= (uint8_t)~(1u << btn);
        }
    }
    portEXIT_CRITICAL(&s_mux);
    return ok;
}

uint32_t yahbs_input_count(void)
{
    portENTER_CRITICAL(&s_mux);
    uint32_t n = s_count;
    portEXIT_CRITICAL(&s_mux);
    return n;
}

bool yahbs_input_pop(yahbs_input_ev_t *out)
{
    bool ok = false;
    portENTER_CRITICAL(&s_mux);
    if (s_count) {
        if (out) *out = s_buf[s_head];
        s_head = (uint8_t)((s_head + 1) % YAHBS_INPUT_CAP);
        s_count--;
        ok = true;
    }
    portEXIT_CRITICAL(&s_mux);
    return ok;
}

bool yahbs_input_take_overflow(void)
{
    portENTER_CRITICAL(&s_mux);
    bool v = s_overflow != 0;
    s_overflow = 0;
    portEXIT_CRITICAL(&s_mux);
    return v;
}

uint32_t yahbs_input_take_lost_release(void)
{
    portENTER_CRITICAL(&s_mux);
    uint32_t v = s_lost_release;
    s_lost_release = 0;
    portEXIT_CRITICAL(&s_mux);
    return v;
}

uint32_t yahbs_input_dropped(void)
{
    portENTER_CRITICAL(&s_mux);
    uint32_t v = s_dropped;
    portEXIT_CRITICAL(&s_mux);
    return v;
}

uint8_t yahbs_input_pending_release_mask(void)
{
    portENTER_CRITICAL(&s_mux);
    uint8_t v = s_pressed;
    portEXIT_CRITICAL(&s_mux);
    return v;
}
