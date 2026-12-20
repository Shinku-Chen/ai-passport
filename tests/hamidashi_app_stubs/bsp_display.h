#pragma once

#include "esp_err.h"
#include <stdbool.h>
#include <stdint.h>

bool bsp_lvgl_redraw_all(uint32_t timeout_ms);
bool bsp_lvgl_request_redraw(void);
esp_err_t bsp_display_raw_claim(void);
esp_err_t bsp_display_raw_submit_nowait(int y, int rows, const void *pixels);
esp_err_t bsp_display_raw_drain(unsigned transfers, uint32_t timeout_ms);
esp_err_t bsp_display_raw_release(void);
