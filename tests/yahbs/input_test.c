// tests/yahbs/input_test.c —— 有界队列顺序、溢出与 RELEASE 丢失诊断。
#include "yahbs_input.h"

#include <stdio.h>
#include <string.h>

static int g_fail;
#define CHECK(cond, ...) do { if (!(cond)) { \
    fprintf(stderr, "FAIL %s:%d: ", __FILE__, __LINE__); \
    fprintf(stderr, __VA_ARGS__); fprintf(stderr, "\n"); g_fail++; } } while (0)

int main(void)
{
    yahbs_input_reset();
    yahbs_input_ev_t ev;
    for (int i = 0; i < YAHBS_INPUT_CAP; i++) {
        CHECK(yahbs_input_push(2, (uint8_t)(i % 2 ? YAHBS_EV_LONG : YAHBS_EV_PRESS)),
              "push %d", i);
    }
    CHECK(!yahbs_input_push(2, YAHBS_EV_RELEASE), "overflow rejected");
    CHECK(yahbs_input_take_overflow(), "overflow sticky");
    CHECK(!yahbs_input_take_overflow(), "overflow cleared");
    CHECK(yahbs_input_dropped() == 1, "dropped count");
    CHECK(yahbs_input_take_lost_release() == (1u << 2), "lost release mask");
    CHECK(yahbs_input_count() == YAHBS_INPUT_CAP, "count");
    for (int i = 0; i < YAHBS_INPUT_CAP; i++) {
        CHECK(yahbs_input_pop(&ev), "pop %d", i);
        CHECK(ev.btn == 2, "button");
        CHECK(ev.ev == (uint8_t)(i % 2 ? YAHBS_EV_LONG : YAHBS_EV_PRESS),
              "order at %d (got %u)", i, ev.ev);
    }
    CHECK(!yahbs_input_pop(&ev), "empty");

    // Pending release tracking follows PRESS/RELEASE even when queued.
    yahbs_input_reset();
    yahbs_input_push(2, YAHBS_EV_PRESS);
    yahbs_input_push(2, YAHBS_EV_LONG);
    CHECK(yahbs_input_pending_release_mask() == (1u << 2), "pressed mask");
    yahbs_input_push(2, YAHBS_EV_RELEASE);
    CHECK(yahbs_input_pending_release_mask() == 0, "released mask");
    CHECK(yahbs_input_pop(&ev) && ev.ev == YAHBS_EV_PRESS, "press first");
    CHECK(yahbs_input_pop(&ev) && ev.ev == YAHBS_EV_LONG, "long second");
    CHECK(yahbs_input_pop(&ev) && ev.ev == YAHBS_EV_RELEASE, "release last (after long)");

    // A lost RELEASE is reported, not silently consumed.
    yahbs_input_reset();
    yahbs_input_push(0, YAHBS_EV_PRESS);
    for (int i = 1; i < YAHBS_INPUT_CAP; i++) yahbs_input_push(1, YAHBS_EV_PRESS);
    CHECK(!yahbs_input_push(0, YAHBS_EV_RELEASE), "release overflow");
    CHECK(yahbs_input_take_lost_release() == 1u, "lost release reported");

    if (g_fail) return 1;
    printf("OK\n");
    return 0;
}
