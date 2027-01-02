#pragma once

#include "bsp_display.h"

struct _lv_display_t;

// Internal BSP handshake: called by bsp_lvgl_init() after the display exists.
esp_err_t bsp_display_raw_init(struct _lv_display_t *disp);

// Internal accessor used by the raw module to inspect LVGL flush state.
struct _lv_display_t *bsp_lvgl_display_handle(void);
