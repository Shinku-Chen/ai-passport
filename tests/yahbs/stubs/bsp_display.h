// tests/yahbs/stubs/bsp_display.h —— only the geometry helper used by the stage.
#pragma once
#include <stdbool.h>
#include <stdint.h>
#define BSP_LVGL_SCREEN_RADIUS 30
bool bsp_display_visible_span(int32_t y, int32_t width, int32_t height,
                              int32_t radius, int32_t *x1, int32_t *x2);
