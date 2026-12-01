// main/yahbs_font.h —— 13/16/20px 中文字体与 LVGL 像素宽度回调。
#pragma once

#include "lvgl.h"
#include "yahbs_text.h"

extern const lv_font_t yahbs_cjk_13;
extern const lv_font_t yahbs_cjk_16;
extern const lv_font_t yahbs_cjk_20;

const lv_font_t *yahbs_font(uint8_t px);
void yahbs_font_metrics(uint8_t px, yahbs_metrics_t *m);
