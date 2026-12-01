#include "freertos/task.h"
#include "lvgl.h"
#include <pthread.h>
#include <stdio.h>

unsigned uxTaskGetStackHighWaterMark(TaskHandle_t h) { (void)h; return 111; }
TaskHandle_t xTaskGetHandle(const char *name) { (void)name; return (TaskHandle_t)1; }

static void *s_thread;
static int s_calls;
void lv_mem_monitor(lv_mem_monitor_t *mon)
{
    s_thread = (void *)pthread_self();
    s_calls++;
    mon->total_size = 65536;
    mon->free_size = 40000;
    mon->frag_pct = 2;
}
void *lvmon_last_thread(void) { return s_thread; }
int lvmon_call_count(void) { return s_calls; }
