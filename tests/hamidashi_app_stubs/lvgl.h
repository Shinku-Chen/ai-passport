#pragma once

#include <stdint.h>

typedef struct _lv_obj_t lv_obj_t;
typedef struct _lv_font_t { uint8_t unused; } lv_font_t;
typedef struct _lv_display_t lv_display_t;

#define LV_FONT_DECLARE(name) extern const lv_font_t name;
