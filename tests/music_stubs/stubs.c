// tests/music_stubs/stubs.c —— 受控 RTOS/BSP 边界：真实线程、可注入故障。
#include "bsp_audio.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#ifndef HOST_NO_THREADS
#include <pthread.h>
#endif
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifndef _WIN32
#include <time.h>
#endif
#include <unistd.h>

// ---- 时钟 ----
#ifdef _WIN32
#include <windows.h>
int64_t esp_timer_get_time(void)
{
    return (int64_t)GetTickCount64() * 1000;
}
#else
int64_t esp_timer_get_time(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (int64_t)ts.tv_sec * 1000000 + ts.tv_nsec / 1000;
}
#endif

// ---- 任务：每个 xTaskCreate 起一个 pthread ----
typedef struct {
    void (*fn)(void *);
    void *arg;
} task_start_t;

#ifndef HOST_NO_THREADS
static void *task_tramp(void *p)
{
    task_start_t s = *(task_start_t *)p;
    free(p);
    s.fn(s.arg);
    return NULL;
}

#endif

BaseType_t xTaskCreate(void (*fn)(void *), const char *name, uint32_t stack, void *arg,
                       unsigned prio, TaskHandle_t *out)
{
#ifdef HOST_NO_THREADS
    (void)fn; (void)name; (void)stack; (void)arg; (void)prio;
    if (out) *out = (TaskHandle_t)1;
    return pdPASS;
#else
    (void)name; (void)stack; (void)prio;
    task_start_t *s = malloc(sizeof(*s));
    s->fn = fn;
    s->arg = arg;
    pthread_t th;
    if (pthread_create(&th, NULL, task_tramp, s) != 0) {
        free(s);
        return 0;
    }
    pthread_detach(th);
    if (out) *out = (TaskHandle_t)1;
    return pdPASS;
#endif
}

void vTaskDelay(TickType_t ticks)
{
    usleep((useconds_t)ticks * 1000u);
}

void vTaskDelete(TaskHandle_t t)
{
    (void)t;
}

// ---- BSP 音频边界 ----
static uint8_t s_emit[128 * 1024 * 1024];   // 全部输出 PCM（16-bit，按场景 reset）
static size_t s_emit_len;
static uint32_t s_format_hz;
static uint8_t s_format_ch;
static int s_fail_format;
static int s_fail_init;
static int s_init_calls;
static int s_init_done;
static int s_format_before_init;
static int s_volume;              // 与真实 BSP 一致：默认 0
static int s_volume_calls;
static int s_fail_write_after;             // >=0：写到第 N 次后失败
static int s_block_ms;                     // bsp_audio_write 阻塞毫秒数

void stub_audio_reset(void)
{
    // 只清输出；采样格式是任务启动时一次性的，不随每次播放重置。
    s_emit_len = 0;
    s_fail_write_after = -1;
}

void stub_audio_fail_format(int on) { s_fail_format = on; }
void stub_audio_fail_write_after(int n) { s_fail_write_after = n; }
void stub_audio_block_ms(int ms) { s_block_ms = ms; }
const uint8_t *stub_audio_data(size_t *len) { *len = s_emit_len; return s_emit; }
uint32_t stub_audio_hz(void) { return s_format_hz; }
uint8_t stub_audio_ch(void) { return s_format_ch; }

esp_err_t bsp_audio_init(void)
{
    s_init_calls++;
    if (s_fail_init) return ESP_FAIL;
    s_init_done = 1;
    return ESP_OK;
}

int stub_audio_init_calls(void) { return s_init_calls; }
void bsp_audio_set_volume(uint8_t percent)
{
    s_volume_calls++;
    s_volume = percent > 100 ? 100 : percent;
}
int stub_audio_volume(void) { return s_volume; }
int stub_audio_volume_calls(void) { return s_volume_calls; }
int stub_audio_format_before_init(void) { return s_format_before_init; }
void stub_audio_fail_init(int on) { s_fail_init = on; s_init_done = 0; }

esp_err_t bsp_audio_set_format(uint32_t hz, uint8_t bits, uint8_t ch)
{
    if (!s_init_done && !s_fail_init) {
        // 与真实 BSP 一致：未初始化时 format 必须失败，不能无条件接受。
        s_format_before_init++;
        return ESP_ERR_INVALID_STATE;
    }
    if (s_fail_format) {
        return ESP_FAIL;
    }
    s_format_hz = hz;
    s_format_ch = ch;
    (void)bits;
    return ESP_OK;
}

esp_err_t bsp_audio_write(const void *pcm, size_t bytes)
{
    if (s_block_ms > 0) usleep((useconds_t)s_block_ms * 1000u);
    if (s_fail_write_after == 0) {
        return ESP_FAIL;
    }
    if (s_fail_write_after > 0) {
        s_fail_write_after--;
    }
    if (s_emit_len + bytes > sizeof(s_emit)) {
        return ESP_FAIL;
    }
    memcpy(s_emit + s_emit_len, pcm, bytes);
    s_emit_len += bytes;
    return ESP_OK;
}
