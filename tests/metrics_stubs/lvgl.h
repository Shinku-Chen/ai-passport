#pragma once
#include <stdint.h>
typedef struct {
    uint32_t total_size, free_size, free_biggest_size;
    uint8_t used_cnt, free_cnt, used_pct, frag_pct;
    uint32_t max_used;
} lv_mem_monitor_t;
void lv_mem_monitor(lv_mem_monitor_t *mon);
/* 记录调用者线程，测试用它证明只有 GUI owner 调过 LVGL。 */
void *lvmon_last_thread(void);
int lvmon_call_count(void);
