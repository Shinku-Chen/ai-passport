// main/gal/gal_input.c —— 按键队列 + 生产消费调度。
//
// 同步策略：结构操作（复制+移除、溢出选择、计数）都在同一个**真正的**临界区里：
// 目标端 portMUX（关抢占/中断，单核安全）；宿主测试用 pthread 互斥量（会阻塞，
// 不是自旋）。GUI/按键处理/tick/解码一律在临界区之外。
#include "gal_input.h"

#include "bsp_button.h"

#include <string.h>

#if defined(GAL_INPUT_HOST_THREADS)
static void lock_init(gal_input_lock_t *l) { pthread_mutex_init(&l->m, NULL); }
static void lock_take(gal_input_lock_t *l) { pthread_mutex_lock(&l->m); }
static void lock_give(gal_input_lock_t *l) { pthread_mutex_unlock(&l->m); }
#else
// portMUX 全零即“未锁定”；init 里 memset 已清零，无需额外初始化。
static void lock_init(gal_input_lock_t *l) { (void)l; }
static void lock_take(gal_input_lock_t *l) { portENTER_CRITICAL(l); }
static void lock_give(gal_input_lock_t *l) { portEXIT_CRITICAL(l); }
#endif

void gal_input_init(gal_input_queue_t *q)
{
    memset(q, 0, sizeof(*q));
    lock_init(&q->lock);
}

bool gal_input_push(gal_input_queue_t *q, const gal_key_t *key)
{
    if (!q || !key) return false;
    lock_take(&q->lock);
    if (q->count == GAL_INPUT_DEPTH) {
        int victim = -1;
        for (int i = 0; i < q->count; i++) {
            const int idx = (q->head + i) % GAL_INPUT_DEPTH;
            if (q->items[idx].ev != BSP_BTN_RELEASE) {
                victim = idx;
                break;
            }
        }
        if (victim < 0) victim = q->head;
        for (int i = 0; i < q->count; i++) {
            const int idx = (q->head + i) % GAL_INPUT_DEPTH;
            if (idx == victim) {
                for (int j = i; j < q->count - 1; j++) {
                    const int a = (q->head + j) % GAL_INPUT_DEPTH;
                    const int b = (q->head + j + 1) % GAL_INPUT_DEPTH;
                    q->items[a] = q->items[b];
                }
                q->count--;
                break;
            }
        }
        q->dropped++;
    }
    const int tail = (q->head + q->count) % GAL_INPUT_DEPTH;
    q->items[tail] = *key;
    q->count++;
    lock_give(&q->lock);
    return true;
}

int gal_input_count(const gal_input_queue_t *q)
{
    if (!q) return 0;
    gal_input_queue_t *m = (gal_input_queue_t *)q;
    lock_take(&m->lock);
    const int c = m->count;
    lock_give(&m->lock);
    return c;
}

bool gal_input_take(gal_input_queue_t *q, gal_key_t *out)
{
    if (!q || !out) return false;
    lock_take(&q->lock);
    if (q->count == 0) {
        lock_give(&q->lock);
        return false;
    }
    *out = q->items[q->head];
#if defined(GAL_INPUT_HOST_THREADS)
    // 宿主测试钩子：停在“已复制、未移除”的临界区里，验证外来 push 会被推迟到
    // 临界区退出之后（目标端由 portENTER_CRITICAL 关抢占实现同一语义）。
    if (gal_input_take_hook) gal_input_take_hook();
#endif
    q->head = (q->head + 1) % GAL_INPUT_DEPTH;
    q->count--;
    lock_give(&q->lock);
    return true;
}

bool gal_input_has_release(const gal_input_queue_t *q)
{
    if (!q) return false;
    gal_input_queue_t *m = (gal_input_queue_t *)q;
    lock_take(&m->lock);
    bool found = false;
    for (int i = 0; i < m->count; i++) {
        const int idx = (m->head + i) % GAL_INPUT_DEPTH;
        if (m->items[idx].ev == BSP_BTN_RELEASE) {
            found = true;
            break;
        }
    }
    lock_give(&m->lock);
    return found;
}

uint32_t gal_input_dropped(const gal_input_queue_t *q)
{
    if (!q) return 0;
    gal_input_queue_t *m = (gal_input_queue_t *)q;
    lock_take(&m->lock);
    const uint32_t d = m->dropped;
    lock_give(&m->lock);
    return d;
}

bool gal_input_pump(gal_input_queue_t *q, const gal_input_sink_t *sink, void *ctx,
                    uint32_t elapsed_ms, uint32_t *drops_seen)
{
    if (!q || !sink) return false;

    // 消费溢出计数（带锁读）：丢过事件说明按键状态可能停在“按住”，做有界清理。
    if (drops_seen) {
        const uint32_t d = gal_input_dropped(q);
        if (d != *drops_seen) {
            *drops_seen = d;
            if (sink->force_stop) sink->force_stop(ctx);
        }
    }

    // 先拿 GUI 锁再出队：拿不到锁就把事件留在队列里，下一轮重试。
    if (!sink->lock || !sink->lock(ctx)) {
        /* 计数也受队列锁保护 */
        lock_take(&q->lock);
        q->lock_fail++;
        lock_give(&q->lock);
        return false;
    }

    for (int n = 0; n < GAL_INPUT_PUMP_MAX; n++) {
        gal_key_t k;
        if (!gal_input_take(q, &k)) break;   // 复制+移除在同一临界区
        if (sink->key) sink->key(ctx, &k);
    }

    // 排空后仍有事件（超过 MAX 或刚到达）：本轮不 tick，
    // 保证已排队的 RELEASE 一定先于快进 tick 被处理。
    const bool pending = gal_input_count(q) > 0;
    if (!pending && sink->tick) {
        sink->tick(ctx, elapsed_ms);
    }
    if (sink->metrics) sink->metrics(ctx);
    if (sink->unlock) sink->unlock(ctx);
    return !pending;
}
