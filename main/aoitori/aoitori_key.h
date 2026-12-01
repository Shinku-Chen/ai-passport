// main/gal/gal_key.h —— 按键事件（供输入管线与应用层共用，不依赖 LVGL）。
#pragma once

#include <stdint.h>

typedef struct {
    uint8_t btn;      // bsp_btn_t
    uint8_t ev;       // bsp_btn_ev_t
    uint32_t ms;      // 事件采样时间（esp_timer 毫秒，单调）
} aoi_key_t;
