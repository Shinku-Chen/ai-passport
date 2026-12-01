// 宿主测试用：目标侧指标接口的空实现（固件里是 gal_metrics.c）。
#include "gal_metrics.h"
#include <stdio.h>

void gal_metrics_init(void *a, void *b) { (void)a; (void)b; }
void gal_metrics_note_phase(const char *p) { (void)p; }
void gal_metrics_note_opus_decode(uint32_t us) { (void)us; }
void gal_metrics_gui_update(void) {}

void gal_metrics_note_fault(const char *w) { printf("host metrics fault: %s\n", w ? w : ""); }
void gal_metrics_dump(const char *t) { (void)t; }
uint32_t gal_metrics_fault_count(void) { return 0; }

