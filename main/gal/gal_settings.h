// main/gal/gal_settings.h —— 阅读设置（NVS，键 galcfg/cfg）。
#pragma once

#include <stdbool.h>
#include <stdint.h>

typedef struct {
    uint8_t font_large;     // 0 = 16px, 1 = 20px
    uint8_t text_speed;     // 0 = 即时, 1 = 逐字(30ms)
    uint8_t auto_speed;     // 0 慢 / 1 标准 / 2 快（上游 autoSpeeds 顺序）
    uint8_t panel_opa;      // 对话框不透明度百分比 45..90（对应 55..10% 透明）
    uint8_t sound;          // 1 = 音乐开
    uint8_t title_theme;    // 0 跟随进度 / 1 三咲市(dawn) / 2 星夜(night)
} gal_settings_t;

void gal_settings_defaults(gal_settings_t *s);
bool gal_settings_load(gal_settings_t *s);
bool gal_settings_save(const gal_settings_t *s);
