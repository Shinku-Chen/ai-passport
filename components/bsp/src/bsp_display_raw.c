// components/bsp/src/bsp_display_raw.c
// Raw strip ownership on top of the normal LVGL display callback.
#include "bsp_display.h"
#include "bsp_display_raw.h"
#include "bsp_pins.h"

#include "esp_lcd_panel_io.h"
#include "esp_lcd_panel_ops.h"
#include "esp_lvgl_port.h"
#include "esp_log.h"

#include "display/lv_display_private.h"

#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

static const char *TAG = "bsp_raw";

_Static_assert(BSP_LCD_W == 240 && BSP_LCD_H == 320,
               "raw OP strip path assumes the 240x320 panel");

static SemaphoreHandle_t s_flush_done;
static esp_lcd_panel_io_callbacks_t s_lvgl_io_cbs;
static void *s_lvgl_io_ctx;

static SemaphoreHandle_t s_raw_done;
static bool s_raw_active;
static unsigned s_raw_outstanding;
static lv_display_flush_cb_t s_lvgl_flush_cb;
static lv_timer_t *s_refr_timer;
static bool s_refr_was_paused;

static void bsp_flush_guard(lv_display_t *disp, const lv_area_t *area, uint8_t *px_map)
{
    if (s_raw_active) {
        // Raw strip DMA owns the panel. Never let a late LVGL invalidation
        // reach the panel callback; mark the LVGL flush complete instead.
        lv_display_flush_ready(disp);
        return;
    }
    if (s_lvgl_flush_cb) {
        s_lvgl_flush_cb(disp, area, px_map);
    } else {
        lv_display_flush_ready(disp);
    }
}

static bool bsp_lvgl_io_done(esp_lcd_panel_io_handle_t io,
                             esp_lcd_panel_io_event_data_t *edata,
                             void *user_ctx)
{
    (void)io;
    (void)edata;
    lv_display_t *disp = (lv_display_t *)user_ctx;
    lvgl_port_flush_ready(disp);
    BaseType_t wake = pdFALSE;
    if (s_flush_done) {
        xSemaphoreGiveFromISR(s_flush_done, &wake);
    }
    return wake == pdTRUE;
}

static bool bsp_raw_io_done(esp_lcd_panel_io_handle_t io,
                            esp_lcd_panel_io_event_data_t *edata,
                            void *user_ctx)
{
    (void)io;
    (void)edata;
    BaseType_t wake = pdFALSE;
    if (user_ctx) {
        xSemaphoreGiveFromISR((SemaphoreHandle_t)user_ctx, &wake);
    }
    return wake == pdTRUE;
}

esp_err_t bsp_display_raw_init(lv_display_t *disp)
{
    if (!disp || !bsp_display_io()) return ESP_ERR_INVALID_ARG;
    if (s_lvgl_io_cbs.on_color_trans_done) return ESP_OK;
    if (!s_flush_done) {
        s_flush_done = xSemaphoreCreateBinary();
        if (!s_flush_done) return ESP_ERR_NO_MEM;
    }
    const esp_lcd_panel_io_callbacks_t cbs = {
        .on_color_trans_done = bsp_lvgl_io_done,
    };
    const esp_err_t err = esp_lcd_panel_io_register_event_callbacks(
        bsp_display_io(), &cbs, disp);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "LVGL flush callback registration failed: %s",
                 esp_err_to_name(err));
        return err;
    }
    s_lvgl_io_cbs = cbs;
    s_lvgl_io_ctx = disp;
    s_lvgl_flush_cb = disp->flush_cb;
    disp->flush_cb = bsp_flush_guard;
    return ESP_OK;
}

bool bsp_lvgl_wait_idle(uint32_t timeout_ms)
{
    lv_display_t *disp = bsp_lvgl_display_handle();
    if (!disp || !s_flush_done) return false;
    // Drop stale tokens; the volatile flushing flag is authoritative.
    while (xSemaphoreTake(s_flush_done, 0) == pdTRUE) {}
    const TickType_t deadline = xTaskGetTickCount() + pdMS_TO_TICKS(timeout_ms);
    while (disp->flushing) {
        const TickType_t now = xTaskGetTickCount();
        if (now >= deadline) return false;
        if (xSemaphoreTake(s_flush_done, deadline - now) != pdTRUE) return false;
    }
    return true;
}

bool bsp_lvgl_redraw_all(uint32_t timeout_ms)
{
    lv_display_t *disp = bsp_lvgl_display_handle();
    if (!disp) return false;
    if (!bsp_lvgl_lock(0)) return false;
    lv_obj_t *screen = lv_screen_active();
    if (screen) lv_obj_invalidate(screen);
    lv_refr_now(disp);
    bsp_lvgl_unlock();
    return bsp_lvgl_wait_idle(timeout_ms);
}

bool bsp_lvgl_request_redraw(void)
{
    lv_display_t *disp = bsp_lvgl_display_handle();
    if (!disp) return false;
    if (!bsp_lvgl_lock(0)) return false;
    lv_obj_t *screen = lv_screen_active();
    if (screen) lv_obj_invalidate(screen);
    bsp_lvgl_unlock();
    return screen != NULL;
}

static void restore_refr_timer(void)
{
    if (!s_refr_timer) {
        s_refr_was_paused = false;
        return;
    }
    if (s_refr_was_paused) {
        lv_timer_pause(s_refr_timer);
    } else {
        lv_timer_resume(s_refr_timer);
    }
    s_refr_timer = NULL;
    s_refr_was_paused = false;
}

esp_err_t bsp_display_raw_claim(void)
{
    if (!s_lvgl_io_cbs.on_color_trans_done || s_raw_active) {
        return ESP_ERR_INVALID_STATE;
    }
    lv_display_t *disp = bsp_lvgl_display_handle();
    if (!disp || lv_display_get_rotation(disp) != LV_DISPLAY_ROTATION_90) {
        return ESP_ERR_INVALID_STATE;
    }
    if (!bsp_lvgl_wait_idle(500)) return ESP_ERR_TIMEOUT;
    s_refr_timer = lv_display_get_refr_timer(disp);
    s_refr_was_paused = s_refr_timer ? lv_timer_get_paused(s_refr_timer) : true;
    if (s_refr_timer && !s_refr_was_paused) lv_timer_pause(s_refr_timer);
    s_raw_done = xSemaphoreCreateCounting(32, 0);
    if (!s_raw_done) {
        restore_refr_timer();
        return ESP_ERR_NO_MEM;
    }
    const esp_lcd_panel_io_callbacks_t raw_cbs = {
        .on_color_trans_done = bsp_raw_io_done,
    };
    const esp_err_t err = esp_lcd_panel_io_register_event_callbacks(
        bsp_display_io(), &raw_cbs, s_raw_done);
    if (err != ESP_OK) {
        restore_refr_timer();
        vSemaphoreDelete(s_raw_done);
        s_raw_done = NULL;
        return err;
    }
    s_raw_outstanding = 0;
    s_raw_active = true;
    return ESP_OK;
}

esp_err_t bsp_display_raw_submit_nowait(int y, int rows, const void *pixels)
{
    if (!s_raw_active) return ESP_ERR_INVALID_STATE;
    if (!pixels || y < 0 || rows <= 0 || y + rows > BSP_LCD_W) {
        return ESP_ERR_INVALID_ARG;
    }
    const esp_err_t err = esp_lcd_panel_draw_bitmap(
        bsp_display_panel(), 0, y, BSP_LCD_H, y + rows, pixels);
    if (err == ESP_OK) s_raw_outstanding++;
    return err;
}

esp_err_t bsp_display_raw_drain(unsigned transfers, uint32_t timeout_ms)
{
    if (!s_raw_active) return ESP_ERR_INVALID_STATE;
    for (unsigned i = 0; i < transfers; ++i) {
        if (!s_raw_outstanding) break;
        if (xSemaphoreTake(s_raw_done, pdMS_TO_TICKS(timeout_ms)) != pdTRUE) {
            return ESP_ERR_TIMEOUT;
        }
        s_raw_outstanding--;
    }
    return ESP_OK;
}

esp_err_t bsp_display_raw_release(void)
{
    if (!s_raw_active || s_raw_outstanding) return ESP_ERR_INVALID_STATE;
    const esp_err_t err = esp_lcd_panel_io_register_event_callbacks(
        bsp_display_io(), &s_lvgl_io_cbs, s_lvgl_io_ctx);
    if (err != ESP_OK) return err;
    s_raw_active = false;
    restore_refr_timer();
    vSemaphoreDelete(s_raw_done);
    s_raw_done = NULL;
    return ESP_OK;
}

bool bsp_display_raw_active(void)
{
    return s_raw_active;
}
