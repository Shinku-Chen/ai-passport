// main/gal/gal_input.h —— 按键管线的有界队列（纯逻辑，宿主可测）。
//
// 真实约束：
//   * 按键回调只能入队，不能阻塞；
//   * 队列满时静默丢键会让 release 永远丢失（粘键），所以溢出时丢最旧的
//     “非 release”事件，并计数；
//   * 取键与 GUI 锁获取的顺序必须“先拿锁再出队”，否则锁失败会丢已经取出的键。
#pragma once

#include "gal_key.h"
#include "bsp_button.h"

#include <stdbool.h>
#include <stdint.h>

#define GAL_INPUT_DEPTH 8
#define GAL_INPUT_PUMP_MAX 16

// 生产者（按键回调，ESP_TIMER_TASK，单核高优先级）与消费者（input 任务）
// 共用的短临界区。目标端必须用 FreeRTOS/portMUX（关抢占/中断），不能用裸
// __atomic 自旋：consumer 持锁时被 timer 任务抢占，producer 会原地忙等而
// owner 永远得不到 CPU。宿主测试用 pthread 互斥量（真正阻塞，不模拟单核）。
#if defined(GAL_INPUT_HOST_THREADS)
#include <pthread.h>
typedef struct {
    pthread_mutex_t m;
} gal_input_lock_t;
#else
#include "freertos/FreeRTOS.h"
typedef portMUX_TYPE gal_input_lock_t;
#endif

typedef struct {
    gal_key_t items[GAL_INPUT_DEPTH];
    int head;
    int count;
    uint32_t dropped;
    uint32_t lock_fail;
    gal_input_lock_t lock;
} gal_input_queue_t;

typedef struct {
    bool (*lock)(void *ctx);
    void (*unlock)(void *ctx);
    void (*key)(void *ctx, const gal_key_t *k);
    void (*tick)(void *ctx, uint32_t elapsed_ms);
    void (*force_stop)(void *ctx);      // 发生丢键时：有界停止快进/清除 latch
    void (*metrics)(void *ctx);         // GUI owner 更新快照
} gal_input_sink_t;

// 生产消费调度：先锁再出队、排空或延后 tick、消费丢键计数。
// 返回 true 表示本轮执行了 tick。
bool gal_input_pump(gal_input_queue_t *q, const gal_input_sink_t *sink, void *ctx,
                    uint32_t elapsed_ms, uint32_t *drops_seen);

void gal_input_init(gal_input_queue_t *q);
// 回调里调用：不阻塞。满了丢最旧的非 release；全是 release 时丢最旧。
bool gal_input_push(gal_input_queue_t *q, const gal_key_t *key);
// 消费端：先拿锁再真正取出（peek 不改变队列）。
bool gal_input_has_release(const gal_input_queue_t *q);
uint32_t gal_input_dropped(const gal_input_queue_t *q);
int gal_input_count(const gal_input_queue_t *q);
// 原子地取出队首（复制 + 移除在同一临界区），锁内不做任何重活。
bool gal_input_take(gal_input_queue_t *q, gal_key_t *out);
#if defined(GAL_INPUT_HOST_THREADS)
extern void (*gal_input_take_hook)(void);
#endif
