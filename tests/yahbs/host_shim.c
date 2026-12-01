// tests/yahbs/host_shim.c —— pthread FreeRTOS queue/time shim for the audio owner.
#include "FreeRTOS.h"
#include "esp_err.h"
#include <stdio.h>

static int64_t now_us(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (int64_t)ts.tv_sec * 1000000 + ts.tv_nsec / 1000;
}

TickType_t xTaskGetTickCount(void) { return (TickType_t)(now_us() / 1000); }

void vTaskDelayUntil(TickType_t *prev, TickType_t ticks)
{
    int64_t deadline = (int64_t)(*prev + ticks) * 1000;
    *prev += ticks;
    int64_t wait = deadline - now_us();
    if (wait > 0) usleep((useconds_t)(wait));
}

void vTaskDelete(TaskHandle_t task) { (void)task; pthread_exit(NULL); }

struct task_arg { void (*fn)(void *); void *arg; };
static void *task_tramp(void *p)
{
    struct task_arg *a = p;
    a->fn(a->arg);
    free(a);
    return NULL;
}

BaseType_t xTaskCreate(void (*fn)(void *), const char *name, uint32_t stack,
                       void *arg, unsigned prio, TaskHandle_t *out)
{
    (void)name; (void)stack; (void)prio;
    struct task_arg *a = malloc(sizeof(*a));
    a->fn = fn; a->arg = arg;
    pthread_t t;
    if (pthread_create(&t, NULL, task_tramp, a) != 0) {
        free(a);
        return pdFALSE;
    }
    pthread_detach(t);
    if (out) *out = (TaskHandle_t)1;
    return pdPASS;
}

QueueHandle_t xQueueCreate(UBaseType_t len, UBaseType_t item_size)
{
    struct host_queue *q = calloc(1, sizeof(*q));
    q->cap = len;
    q->item = item_size;
    q->buf = calloc(len, item_size);
    pthread_mutex_init(&q->lock, NULL);
    return q;
}

BaseType_t xQueueSend(QueueHandle_t q, const void *item, TickType_t wait)
{
    (void)wait;
    pthread_mutex_lock(&q->lock);
    BaseType_t ok = pdFALSE;
    if (q->count < q->cap) {
        memcpy(q->buf + q->tail * q->item, item, q->item);
        q->tail = (q->tail + 1) % q->cap;
        q->count++;
        ok = pdTRUE;
    }
    pthread_mutex_unlock(&q->lock);
    return ok;
}

BaseType_t xQueueReceive(QueueHandle_t q, void *item, TickType_t wait)
{
    (void)wait;
    pthread_mutex_lock(&q->lock);
    BaseType_t ok = pdFALSE;
    if (q->count) {
        memcpy(item, q->buf + q->head * q->item, q->item);
        q->head = (q->head + 1) % q->cap;
        q->count--;
        ok = pdTRUE;
    }
    pthread_mutex_unlock(&q->lock);
    return ok;
}

UBaseType_t uxQueueSpacesAvailable(QueueHandle_t q)
{
    pthread_mutex_lock(&q->lock);
    UBaseType_t n = q->cap - q->count;
    pthread_mutex_unlock(&q->lock);
    return n;
}

void vQueueDelete(QueueHandle_t q)
{
    if (!q) return;
    pthread_mutex_destroy(&q->lock);
    free(q->buf);
    free(q);
}

const char *esp_err_to_name(esp_err_t err) { (void)err; return "host"; }
