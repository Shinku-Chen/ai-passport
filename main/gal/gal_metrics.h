// main/gal/gal_metrics.h —— 目标侧有界运行期摘要（首个真机刷写前先埋点）。
//
// 线程所有权：LVGL 的 lv_mem_monitor 在 LV_USE_OS=0 时没有锁，只能由持有
// bsp_lvgl_lock 的 GUI owner 调用（gal_metrics_gui_update）。音乐任务/输入任务
// 只记录自己的计数，打印时使用“最近一次 GUI 快照”，绝不跨任务访问 LVGL。
//
// 只在阶段变化时输出一行，不做逐帧打印；失败先留证。
#pragma once

#include <stdbool.h>
#include <stdint.h>

void gal_metrics_init(void *input_task, void *music_task);
void gal_metrics_gui_update(void);            // GUI owner，持 LVGL 锁调用
void gal_metrics_note_phase(const char *phase);   // 任意任务，安全
void gal_metrics_note_opus_decode(uint32_t us);   // 仅 Opus 解码耗时
void gal_metrics_note_fault(const char *what);    // 计数 + 立即留证
uint32_t gal_metrics_fault_count(void);
void gal_metrics_dump(const char *tag);
