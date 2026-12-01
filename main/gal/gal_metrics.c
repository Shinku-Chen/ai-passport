// main/gal/gal_metrics.c —— 见 gal_metrics.h。
#include "gal_metrics.h"

#include "esp_heap_caps.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "lvgl.h"

#include <stdio.h>
#include <string.h>

static TaskHandle_t s_input;
static TaskHandle_t s_music;

// 只有 GUI owner 写；其他任务只读（单字对齐字段，读到的是一致快照）。
static volatile bool s_gui_valid;
static volatile uint32_t s_gui_used, s_gui_free, s_gui_frag, s_gui_lvgl_hw;

static volatile uint32_t s_opus_max_us;
static volatile uint32_t s_opus_decodes;
static volatile uint32_t s_fault_count;
static char s_last_fault[64];

void gal_metrics_init(void *input_task, void *music_task)
{
    s_input = (TaskHandle_t)input_task;
    s_music = (TaskHandle_t)music_task;
}

static uint32_t stack_hw(TaskHandle_t h)
{
    return h ? (uint32_t)uxTaskGetStackHighWaterMark(h) : 0;
}

void gal_metrics_gui_update(void)
{
    lv_mem_monitor_t mon;
    lv_mem_monitor(&mon);
    s_gui_used = (uint32_t)(mon.total_size - mon.free_size);
    s_gui_free = (uint32_t)mon.free_size;
    s_gui_frag = (uint32_t)mon.frag_pct;
    s_gui_lvgl_hw = stack_hw(xTaskGetHandle("taskLVGL"));
    s_gui_valid = true;
}

static void print_common(const char *phase)
{
    const size_t free_now = heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    const size_t min_free = heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    const size_t largest = heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    if (s_gui_valid) {
        ESP_LOGI("galmet",
                 "%s heap=%u min=%u largest=%u lvgl_used=%u lvgl_free=%u lvgl_frag=%u%% "
                 "hw(input)=%u hw(music)=%u hw(lvgl)=%u opus_decodes=%u opus_max_us=%u "
                 "faults=%u",
                 phase, (unsigned)free_now, (unsigned)min_free, (unsigned)largest,
                 (unsigned)s_gui_used, (unsigned)s_gui_free, (unsigned)s_gui_frag,
                 (unsigned)stack_hw(s_input), (unsigned)stack_hw(s_music),
                 (unsigned)s_gui_lvgl_hw, (unsigned)s_opus_decodes, (unsigned)s_opus_max_us,
                 (unsigned)s_fault_count);
    } else {
        // 尚无 GUI 快照：只报不依赖 LVGL 的部分，并注明快照缺失。
        ESP_LOGI("galmet",
                 "%s heap=%u min=%u largest=%u lvgl=snapshot-unavailable "
                 "hw(input)=%u hw(music)=%u opus_decodes=%u opus_max_us=%u faults=%u",
                 phase, (unsigned)free_now, (unsigned)min_free, (unsigned)largest,
                 (unsigned)stack_hw(s_input), (unsigned)stack_hw(s_music),
                 (unsigned)s_opus_decodes, (unsigned)s_opus_max_us, (unsigned)s_fault_count);
    }
}

void gal_metrics_note_phase(const char *phase)
{
    print_common(phase ? phase : "phase");
}

void gal_metrics_note_opus_decode(uint32_t us)
{
    s_opus_decodes++;
    if (us > s_opus_max_us) s_opus_max_us = us;
}

void gal_metrics_note_fault(const char *what)
{
    s_fault_count++;
    snprintf(s_last_fault, sizeof(s_last_fault), "%s", what ? what : "fault");
    ESP_LOGE("galmet", "FAULT %s", s_last_fault);
    print_common("after-fault");
}

uint32_t gal_metrics_fault_count(void)
{
    return s_fault_count;
}

void gal_metrics_dump(const char *tag)
{
    print_common(tag ? tag : "dump");
    if (s_fault_count) {
        ESP_LOGE("galmet", "last fault: %s", s_last_fault);
    }
}
