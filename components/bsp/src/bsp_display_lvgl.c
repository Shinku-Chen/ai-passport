// components/bsp/src/bsp_display_lvgl.c
// LVGL 接入单独成文件:不用 LVGL 的开发者删掉本文件 + idf_component.yml 里的两条依赖即可。
#include "bsp_display.h"
#include "bsp_display_rounding.h"
#include "bsp_pins.h"
#include "esp_lvgl_port.h"
#include "esp_log.h"
#include "esp_timer.h"
#include <string.h>

static const char *TAG = "bsp_lvgl";

#define BSP_LVGL_DRAW_BUFFER_LINES 40

static lv_display_t *s_disp;
static uint32_t s_hres = BSP_LCD_W;
static uint32_t s_vres = BSP_LCD_H;
static bool s_port_initialized;
static bool s_port_init_failed;

static int s_bbox_x1, s_bbox_y1, s_bbox_x2, s_bbox_y2;
static bool s_bbox_active;
static bool s_bbox_has;

static int64_t s_render_start_us;
static void perf_render_event(lv_event_t *event)
{
    if (lv_event_get_code(event) == LV_EVENT_RENDER_START) {
        s_render_start_us = esp_timer_get_time();
        s_bbox_active = true;
        s_bbox_has = false;
        s_bbox_x1 = 319; s_bbox_y1 = 239; s_bbox_x2 = 0; s_bbox_y2 = 0;
    } else if (lv_event_get_code(event) == LV_EVENT_RENDER_READY) {
        const int64_t dt = esp_timer_get_time() - s_render_start_us;
        if (s_bbox_has) {
            ESP_LOGI(TAG, "render us=%lld bbox=%d,%d..%d,%d blank L=%d R=%d T=%d B=%d",
                     (long long)dt, s_bbox_x1, s_bbox_y1, s_bbox_x2, s_bbox_y2,
                     s_bbox_x1, 319 - s_bbox_x2, s_bbox_y1 - 30, 195 - s_bbox_y2);
        } else if (dt >= 50000) {
            ESP_LOGI(TAG, "render us=%lld bbox=none", (long long)dt);
        }
        s_bbox_active = false;
    }
}

static void rounded_flush_event(lv_event_t *event)
{
    lv_display_t *disp = lv_event_get_target(event);
    const lv_area_t *area = lv_event_get_param(event);
    lv_draw_buf_t *draw_buf = lv_display_get_buf_active(disp);
    if (s_bbox_active && area && draw_buf && draw_buf->data &&
        lv_display_get_color_format(disp) == LV_COLOR_FORMAT_RGB565) {
        const int stride = (int)(draw_buf->header.stride / 2);
        const uint16_t *px = (const uint16_t *)draw_buf->data;
        const int y0 = area->y1 < 30 ? 30 : area->y1;
        const int y1 = area->y2 > 195 ? 195 : area->y2;
        for (int y = y0; y <= y1; ++y) {
            for (int x = area->x1; x <= area->x2; ++x) {
                const uint16_t p = px[(y - area->y1) * stride + (x - area->x1)];
                const int r = ((p >> 11) & 0x1F) * 255 / 31;
                const int g = ((p >> 5) & 0x3F) * 255 / 63;
                const int b = (p & 0x1F) * 255 / 31;
                const int d1 = (r > 7 ? r - 7 : 7 - r) + (g > 20 ? g - 20 : 20 - g) + (b > 38 ? b - 38 : 38 - b);
                const int d2 = (r > 11 ? r - 11 : 11 - r) + (g > 32 ? g - 32 : 32 - g) + (b > 56 ? b - 56 : 56 - b);
                if (d1 > 45 && d2 > 45) {
                    if (x < s_bbox_x1) s_bbox_x1 = x;
                    if (x > s_bbox_x2) s_bbox_x2 = x;
                    if (y < s_bbox_y1) s_bbox_y1 = y;
                    if (y > s_bbox_y2) s_bbox_y2 = y;
                    s_bbox_has = true;
                }
            }
        }
    }
    if (!area || !draw_buf || !draw_buf->data ||
        lv_display_get_color_format(disp) != LV_COLOR_FORMAT_RGB565) {
        return;
    }

    const int32_t width = lv_area_get_width(area);
    if (draw_buf->header.stride < (uint32_t)width * sizeof(uint16_t)) return;

    for (int32_t y = area->y1; y <= area->y2; ++y) {
        uint16_t *row = (uint16_t *)(draw_buf->data +
                                     (y - area->y1) * draw_buf->header.stride);
        int32_t visible_x1;
        int32_t visible_x2;
        if (!bsp_display_rounded_row_span(y, (int32_t)s_hres, (int32_t)s_vres,
                                          BSP_LVGL_SCREEN_RADIUS, &visible_x1,
                                          &visible_x2)) {
            memset(row, 0, (size_t)width * sizeof(uint16_t));
            continue;
        }
        // Only clear pixels outside the visible span. The port swaps RGB565
        // bytes after this event; black is 0 in either byte order.
        const int32_t clear_left_end = visible_x1 > area->x2 ? area->x2 : visible_x1 - 1;
        const int32_t clear_right_start = visible_x2 < area->x1 ? area->x1 : visible_x2 + 1;
        for (int32_t x = area->x1; x <= clear_left_end; ++x) {
            row[x - area->x1] = 0;
        }
        for (int32_t x = clear_right_start; x <= area->x2; ++x) {
            row[x - area->x1] = 0;
        }
    }

}

static lv_display_t *lvgl_init_common(bool swap_xy, uint32_t hres, uint32_t vres) {
    if (s_disp) return s_disp;
    if (!bsp_display_panel()) {
        ESP_LOGE(TAG, "请先成功调用 bsp_display_init()");
        return NULL;
    }

    if (!s_port_initialized) {
        // Port 2.9.0 has no public completion handshake for asynchronous deinit.
        // Never overwrite a possibly live context after a partial port failure.
        if (s_port_init_failed) {
            ESP_LOGE(TAG, "LVGL port 初始化未完成，需重启后重试");
            return NULL;
        }
        lvgl_port_cfg_t pc = ESP_LVGL_PORT_INIT_CONFIG();
        // The LVGL JPEG decoder (lv_tjpgd decoder_info) needs about 3.3 KiB
        // of stack; the 7168 B default overflowed while building the CG gallery.
        pc.task_stack = 12288;
        if (lvgl_port_init(&pc) != ESP_OK) {
            s_port_init_failed = true;
            ESP_LOGE(TAG, "lvgl_port_init 失败，需重启后重试");
            return NULL;
        }
        s_port_initialized = true;
    }

    const lvgl_port_display_cfg_t dc = {
        .panel_handle = bsp_display_panel(),
        .io_handle    = bsp_display_io(),
        // ⚠ C3 无 PSRAM,DMA 只能用内部 RAM。40 行单缓冲约 19.2KB，
        // 可减少窗口命令和队列提交次数；仍保留单缓冲，避免双缓冲挤压音频/Wi-Fi。
        .buffer_size   = (uint32_t)BSP_LCD_W * BSP_LVGL_DRAW_BUFFER_LINES,
        .double_buffer = false,
        .hres = hres, .vres = vres,
        // 旋转/镜像必须在这里配:esp_lvgl_port 注册显示时会重新下发 MADCTL,
        // 覆盖 bsp_display.c 里 esp_lcd_panel_mirror() 的设置。
        .rotation = { .swap_xy = swap_xy, .mirror_x = false, .mirror_y = swap_xy },
        // swap_bytes:LVGL 输出小端 RGB565,ST7789 走 SPI 要大端 → 需交换高低字节。
        .flags = { .buff_dma = true, .swap_bytes = true },
    };
    // The port mutex is recursive. Keep registration and the mask callback in
    // one critical section, before the new display can produce its first flush.
    if (!lvgl_port_lock(0)) {
        ESP_LOGE(TAG, "LVGL 初始化加锁失败");
        return NULL;
    }
    lv_display_t *disp = lvgl_port_add_disp(&dc);
    bool mask_registered = false;
    if (disp) {
        // LVGL 9.5 returns void here; check the list while still holding the lock.
        const uint32_t count = lv_display_get_event_count(disp);
        lv_display_add_event_cb(disp, rounded_flush_event, LV_EVENT_FLUSH_START, NULL);
        mask_registered = lv_display_get_event_count(disp) == count + 1;
    }
    if (!mask_registered) {
        ESP_LOGE(TAG, "LVGL display 或圆角回调注册失败");
        if (disp) lvgl_port_remove_disp(disp);
        lvgl_port_unlock();
        // Retain the initialized port for retry. Deinit is asynchronous and can
        // race the next init (or even run before the task sets running=true).
        return NULL;
    }

    lv_display_add_event_cb(disp, perf_render_event, LV_EVENT_RENDER_START, NULL);
    lv_display_add_event_cb(disp, perf_render_event, LV_EVENT_RENDER_READY, NULL);

    // Mask the final RGB565 flush instead of using root-screen clip_corner.
    // Full-screen rounded clipping creates an ARGB layer that does not fit the
    // 24 KB LVGL pool reliably on this no-PSRAM target.
    s_disp = disp;
    s_hres = hres;
    s_vres = vres;
    lvgl_port_unlock();

    ESP_LOGI(TAG, "LVGL 就绪，全局圆角=%d，外部填充=黑色", BSP_LVGL_SCREEN_RADIUS);
    return s_disp;
}

lv_display_t *bsp_lvgl_init(void) {
    return lvgl_init_common(false, BSP_LCD_W, BSP_LCD_H);
}

lv_display_t *bsp_lvgl_init_landscape(void) {
    return lvgl_init_common(true, BSP_LCD_H, BSP_LCD_W);
}

bool bsp_lvgl_lock(int timeout_ms) {
    if (!s_disp) return false;
    return lvgl_port_lock(timeout_ms);
}
void bsp_lvgl_unlock(void) {
    if (s_disp) lvgl_port_unlock();
}
