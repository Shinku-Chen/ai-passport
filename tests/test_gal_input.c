// tests/test_gal_input.c -- 按键管线的有界队列回归。
//
// 覆盖：溢出丢最旧的非 release（release 永不因溢出丢失）、FIFO 顺序、
// peek/pop 不改写、丢键计数可见。
#include "gal_input.h"

#include "bsp_button.h"

#include <stdio.h>
#include <string.h>
#include <pthread.h>
#include <unistd.h>
#include <stdint.h>

static int failures;
#define CHECK(c, m) do { if (!(c)) { printf("FAIL: %s (%d)\n", m, __LINE__); failures++; } } while (0)

static gal_key_t mk(uint8_t btn, uint8_t ev, uint32_t ms)
{
    gal_key_t k = {.btn = btn, .ev = ev, .ms = ms};
    return k;
}

// 生产者/消费者并发：take 的复制+移除必须原子，计数不丢不重。
static gal_input_queue_t s_q;
static volatile int s_produced;
static const int kTotal = 20000;

static void *producer(void *arg)
{
    (void)arg;
    for (int i = 0; i < kTotal; i++) {
        gal_key_t k = {.btn = BSP_BTN_OK, .ev = BSP_BTN_CLICK, .ms = (uint32_t)i};
        gal_input_push(&s_q, &k);
    }
    s_produced = 1;
    return NULL;
}

// 临界区抢占语义：consumer 在“已复制未移除”的临界区里停下时，外来 push
// 必须被推迟到临界区退出之后（目标端=关抢占，宿主=pthread 互斥量）。
void (*gal_input_take_hook)(void);
static volatile int s_in_critical;
static volatile int s_release_critical;
static volatile int s_push_done_after_release;
static volatile int s_release_seen;

static void take_hook(void)
{
    s_in_critical = 1;
    while (!s_release_critical) usleep(1000);
}

static void *take_once(void *arg)
{
    (void)arg;
    gal_key_t k;
    gal_input_take(&s_q, &k);
    return NULL;
}

static void *push_during_critical(void *arg)
{
    (void)arg;
    gal_key_t k = {.btn = BSP_BTN_OK, .ev = BSP_BTN_CLICK, .ms = 7777};
    gal_input_push(&s_q, &k);
    s_push_done_after_release = s_release_seen;
    return NULL;
}

static void test_critical_deferral(void)
{
    gal_input_init(&s_q);
    gal_input_take_hook = take_hook;
    s_in_critical = 0;
    s_release_critical = 0;
    s_release_seen = 0;
    gal_key_t seed = {.btn = BSP_BTN_OK, .ev = BSP_BTN_CLICK, .ms = 1};
    gal_input_push(&s_q, &seed);

    pthread_t consumer;
    pthread_create(&consumer, NULL, take_once, NULL);
    for (int i = 0; i < 500 && !s_in_critical; i++) usleep(1000);
    CHECK(s_in_critical == 1, "consumer is inside the critical section");

    pthread_t producer;
    pthread_create(&producer, NULL, push_during_critical, NULL);
    usleep(50000);   // 若锁不阻塞，push 此刻已完成
    CHECK(s_push_done_after_release == 0, "push is deferred while the critical section is held");

    s_release_seen = 1;
    s_release_critical = 1;
    pthread_join(consumer, NULL);
    pthread_join(producer, NULL);
    gal_input_take_hook = NULL;
    CHECK(s_push_done_after_release == 1, "push completes after the critical section exits");
    CHECK(gal_input_count(&s_q) == 1, "deferred key is queued");
}

static void test_concurrent(void)
{
    gal_input_init(&s_q);
    s_produced = 0;
    pthread_t th;
    pthread_create(&th, NULL, producer, NULL);
    int delivered = 0;
    long last = -1;
    int out_of_order = 0;
    while (!s_produced || gal_input_count(&s_q) > 0) {
        gal_key_t k;
        if (!gal_input_take(&s_q, &k)) { usleep(100); continue; }
        if ((long)k.ms <= last) out_of_order++;
        last = (long)k.ms;
        delivered++;
    }
    pthread_join(th, NULL);
    const uint32_t dropped = gal_input_dropped(&s_q);
    CHECK(delivered + (int)dropped == kTotal, "delivered + dropped == pushed");
    CHECK(out_of_order == 0, "no key delivered twice or reordered");
    CHECK(delivered >= GAL_INPUT_DEPTH, "most keys delivered");
}

int main(void)
{
    gal_input_queue_t q;
    gal_input_init(&q);

    // FIFO + peek/pop
    gal_key_t a = mk(BSP_BTN_OK, BSP_BTN_CLICK, 1);
    gal_key_t b = mk(BSP_BTN_DOWN, BSP_BTN_CLICK, 2);
    CHECK(gal_input_push(&q, &a), "push a");
    CHECK(gal_input_push(&q, &b), "push b");
    gal_key_t out;
    CHECK(gal_input_take(&q, &out) && out.ms == 1, "take returns the oldest");
    CHECK(gal_input_take(&q, &out) && out.ms == 2, "take advances FIFO");

    // 溢出：队列满后推入 RELEASE，必须保留 release，丢的是最旧的非 release。
    gal_input_init(&q);
    for (int i = 0; i < GAL_INPUT_DEPTH; i++) {
        gal_key_t k = mk(BSP_BTN_OK, BSP_BTN_CLICK, (uint32_t)(100 + i));
        gal_input_push(&q, &k);
    }
    gal_key_t rel = mk(BSP_BTN_UP, BSP_BTN_RELEASE, 999);
    gal_input_push(&q, &rel);
    CHECK(gal_input_dropped(&q) == 1, "one drop counted");
    CHECK(gal_input_has_release(&q), "release survives overflow");
    int found = 0;
    gal_key_t out_release;
    while (gal_input_take(&q, &out_release)) {
        if (out_release.ms == 999) found = 1;
    }
    CHECK(found, "release is still delivered");

    // 全是 release 时溢出：仍然保留最新的 release（丢最旧）。
    gal_input_init(&q);
    for (int i = 0; i < GAL_INPUT_DEPTH + 3; i++) {
        gal_key_t k = mk(BSP_BTN_OK, BSP_BTN_RELEASE, (uint32_t)i);
        gal_input_push(&q, &k);
    }
    CHECK(gal_input_dropped(&q) == 3, "three drops counted");
    gal_key_t out2;
    CHECK(gal_input_take(&q, &out2) && out2.ms == 3, "oldest releases dropped first");

    test_critical_deferral();
    test_concurrent();

    if (failures) {
        printf("test_gal_input: %d failure(s)\n", failures);
    } else {
        printf("test_gal_input: PASS\n");
    }
    return failures ? 1 : 0;
}
