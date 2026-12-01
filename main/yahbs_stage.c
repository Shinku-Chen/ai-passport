// main/yahbs_stage.c —— 320x180 舞台按 20 行条带解码/合成。
//
// 目标板无 PSRAM：任何时刻都不保留整帧 RGB565(115200B)。背景与立绘都以
// 独立条带存放，flush 命中哪一段就只解哪一段；alpha 用 4bit RLE 展开到
// 120x20 的小平面再逐像素混合。
#include "yahbs_stage.h"

#include "bsp_display.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "yahbs_image.h"
#include "yahbs_rain.h"
#include "yahbs_text.h"
#include <string.h>

static const char *TAG = "yahbs_stage";

#define STAGE_W YAHBS_STAGE_W
#define STAGE_H YAHBS_STAGE_H
#define BAND_H YAHBS_STRIP_H
#define FIG_W YAHBS_FIG_W
#define FIG_H YAHBS_FIG_H

static const int16_t k_slot_x[3] = {3, 100, 197};

static yahbs_stage_t s_cur;
static yahbs_stage_t s_from;
static yahbs_stage_t s_to;
static bool s_busy;
static uint32_t s_start_ms;
static uint32_t s_dur_ms;
static uint32_t s_gen;
static char s_fault[64];
static int32_t s_skip_x, s_skip_y, s_skip_w, s_skip_h;

static uint16_t s_band[STAGE_W * BAND_H];
static uint16_t s_old[STAGE_W * BAND_H];
static uint16_t s_fig[FIG_W * BAND_H];
static uint8_t s_alpha[FIG_W * BAND_H];

static inline uint16_t rgb565_lerp(uint16_t a, uint16_t b, uint32_t w)
{
    uint32_t ar = (a >> 11) & 0x1F, ag = (a >> 5) & 0x3F, ab = a & 0x1F;
    uint32_t br = (b >> 11) & 0x1F, bg = (b >> 5) & 0x3F, bb = b & 0x1F;
    uint32_t r = (ar * (255 - w) + br * w) / 255;
    uint32_t g = (ag * (255 - w) + bg * w) / 255;
    uint32_t bl = (ab * (255 - w) + bb * w) / 255;
    return (uint16_t)((r << 11) | (g << 5) | bl);
}

static inline uint16_t blend565(uint16_t dst, uint16_t src, uint32_t a)
{
    if (a >= 255) return src;
    if (a == 0) return dst;
    uint32_t dr = (dst >> 11) & 0x1F, dg = (dst >> 5) & 0x3F, db = dst & 0x1F;
    uint32_t sr = (src >> 11) & 0x1F, sg = (src >> 5) & 0x3F, sb = src & 0x1F;
    uint32_t r = (dr * (255 - a) + sr * a) / 255;
    uint32_t g = (dg * (255 - a) + sg * a) / 255;
    uint32_t b = (db * (255 - a) + sb * a) / 255;
    return (uint16_t)((r << 11) | (g << 5) | b);
}

static void set_fault(const char *name)
{
    snprintf(s_fault, sizeof(s_fault), "%s", name ? name : "stage");
    ESP_LOGE(TAG, "stage decode fault: %s", s_fault);
}

const char *yahbs_stage_take_fault(void)
{
    if (!s_fault[0]) return NULL;
    static char out[sizeof(s_fault)];
    memcpy(out, s_fault, sizeof(out));
    s_fault[0] = 0;
    return out;
}

void yahbs_stage_init(void)
{
    memset(&s_cur, 0, sizeof(s_cur));
    s_cur.bg = -1;
    s_cur.fig[0] = s_cur.fig[1] = s_cur.fig[2] = -1;
    s_cur.logo = -1;
    s_cur.visible = true;
    s_from = s_to = s_cur;
    s_busy = false;
    s_fault[0] = 0;
    s_gen = 1;
    yahbs_rain_init();
}

void yahbs_stage_get(yahbs_stage_t *out) { if (out) *out = s_cur; }
void yahbs_stage_set_visible(bool visible) { s_cur.visible = visible; }

void yahbs_stage_set_skip_rect(int32_t x, int32_t y, int32_t w, int32_t h)
{
    s_skip_x = x; s_skip_y = y; s_skip_w = w; s_skip_h = h;
}
bool yahbs_stage_busy(void) { return s_busy; }
uint32_t yahbs_stage_generation(void) { return s_gen; }

static bool validate_asset(int32_t id, const char *what, char *err, size_t errlen)
{
    if (id < 0) return true;
    yahbs_asset_t a;
    if (!yahbs_pack_asset((uint32_t)id, &a)) {
        snprintf(err, errlen, "%s 资源 #%d 不存在", what, (int)id);
        return false;
    }
    yahbs_image_t img;
    if (!yahbs_image_open(&a, &img) || !yahbs_image_validate_fast(&img)) {
        uint32_t nlen = 0;
        const char *name = yahbs_pack_str(a.name_off, &nlen);
        snprintf(err, errlen, "%s 图像校验失败: %.*s", what, (int)nlen,
                 name ? name : "?");
        return false;
    }
    return true;
}

bool yahbs_stage_validate(const yahbs_stage_t *to, char *err, size_t errlen)
{
    if (!to) {
        if (err && errlen) snprintf(err, errlen, "舞台候选为空");
        return false;
    }
    if (err && errlen) err[0] = 0;
    if (to->bg >= 0 && !validate_asset(to->bg, "背景", err, errlen)) return false;
    for (int i = 0; i < 3; i++) {
        if (to->fig[i] >= 0 && !validate_asset(to->fig[i], "立绔", err, errlen)) {
            return false;
        }
    }
    if (to->logo >= 0) {
        yahbs_asset_t a;
        if (!yahbs_pack_asset((uint32_t)to->logo, &a) ||
            a.kind != YAHBS_KIND_THUMB || a.w > 240 || a.h > 80) {
            if (err && errlen) snprintf(err, errlen, "标题 logo 资源无效");
            return false;
        }
    }
    return true;
}

bool yahbs_stage_same(const yahbs_stage_t *a, const yahbs_stage_t *b)
{
    if (!a || !b) return a == b;
    return a->bg == b->bg && a->fig[0] == b->fig[0] &&
           a->fig[1] == b->fig[1] && a->fig[2] == b->fig[2] &&
           a->logo == b->logo && a->rain == b->rain &&
           a->visible == b->visible;
}

bool yahbs_stage_commit(const yahbs_stage_t *to, uint32_t duration_ms,
                        uint32_t now_ms, char *err, size_t errlen)
{
    if (!yahbs_stage_validate(to, err, errlen)) return false;
    bool was_rain = s_cur.rain;
    if (s_busy) {
        s_cur = s_to;
        s_busy = false;
    }
    s_from = s_cur;
    s_to = *to;
    s_to.visible = true;
    s_cur = s_to;
    s_gen++;
    if (s_cur.rain != was_rain) {
        uint32_t rain_now = now_ms ? now_ms
                                   : (uint32_t)(esp_timer_get_time() / 1000);
        yahbs_rain_set_active(s_cur.rain, rain_now);
    }
    if (duration_ms == 0) {
        s_busy = false;
        return true;
    }
    s_start_ms = now_ms;
    s_dur_ms = duration_ms;
    s_busy = true;
    return true;
}

bool yahbs_stage_begin(const yahbs_stage_t *to, uint32_t duration_ms,
                       uint32_t now_ms, char *err, size_t errlen)
{
    return yahbs_stage_commit(to, duration_ms, now_ms, err, errlen);
}

bool yahbs_stage_apply(const yahbs_stage_t *to, char *err, size_t errlen)
{
    return yahbs_stage_commit(to, 0, 0, err, errlen);
}

void yahbs_stage_tick(uint32_t now_ms)
{
    if (!s_busy) return;
    if ((uint32_t)(now_ms - s_start_ms) >= s_dur_ms) {
        s_busy = false;
        s_cur = s_to;
    }
}

static uint32_t tween_weight(uint32_t now_ms)
{
    if (!s_busy) return 255;
    uint32_t el = now_ms - s_start_ms;
    if (el >= s_dur_ms) return 255;
    return (el * 255u) / s_dur_ms;
}

static bool compose_bg_band(uint32_t strip, uint32_t w)
{
    memset(s_band, 0, sizeof(uint16_t) * STAGE_W * BAND_H);
    bool have_to = s_to.bg >= 0;
    if (!have_to) return true;
    yahbs_asset_t a;
    if (!yahbs_pack_asset((uint32_t)s_to.bg, &a)) return false;
    yahbs_image_t img;
    if (!yahbs_image_open(&a, &img)) return false;
    if (!yahbs_image_decode_color(&img, strip, s_band, STAGE_W, NULL)) {
        set_fault("背景条带");
        return false;
    }
    if (w < 255 && s_from.bg >= 0 && s_from.bg != s_to.bg) {
        if (!yahbs_pack_asset((uint32_t)s_from.bg, &a)) return false;
        if (!yahbs_image_open(&a, &img)) return false;
        if (!yahbs_image_decode_color(&img, strip, s_old, STAGE_W, NULL)) {
            set_fault("上一背景条带");
            return false;
        }
        for (int i = 0; i < STAGE_W * BAND_H; i++) {
            s_band[i] = rgb565_lerp(s_old[i], s_band[i], w);
        }
    }
    return true;
}

static bool compose_figure(int slot, int32_t id, uint32_t strip, uint32_t alpha_weight)
{
    if (id < 0 || alpha_weight == 0) return true;
    yahbs_asset_t a;
    if (!yahbs_pack_asset((uint32_t)id, &a)) return false;
    yahbs_image_t img;
    if (!yahbs_image_open(&a, &img) || !img.alpha) return false;
    uint16_t rows = 0;
    if (!yahbs_image_decode_color(&img, strip, s_fig, FIG_W, &rows)) {
        set_fault("立绘颜色条带");
        return false;
    }
    if (!yahbs_image_decode_alpha(&img, strip, s_alpha, FIG_W, &rows)) {
        set_fault("立绘 alpha 条带");
        return false;
    }
    int x0 = k_slot_x[slot];
    if (x0 + FIG_W > STAGE_W) return false;
    for (int y = 0; y < rows; y++) {
        for (int x = 0; x < FIG_W; x++) {
            uint32_t a = (uint32_t)s_alpha[y * FIG_W + x] * 17u;
            a = a * alpha_weight / 255u;
            if (a == 0) continue;
            uint16_t *dst = &s_band[(size_t)y * STAGE_W + x0 + x];
            *dst = blend565(*dst, s_fig[y * FIG_W + x], a);
        }
    }
    return true;
}

static bool compose_figures(uint32_t strip, uint32_t w)
{
    for (int i = 0; i < 3; i++) {
        int32_t to_id = s_to.fig[i];
        int32_t from_id = s_from.fig[i];
        if (!s_busy || to_id == from_id) {
            if (!compose_figure(i, to_id, strip, 255)) return false;
        } else {
            if (from_id >= 0 && !compose_figure(i, from_id, strip, 255 - w)) return false;
            if (to_id >= 0 && !compose_figure(i, to_id, strip, w)) return false;
        }
    }
    return true;
}

bool yahbs_stage_render(uint16_t *dst, int32_t x1, int32_t y1, int32_t x2,
                        int32_t y2, int32_t stride, uint32_t now_ms)
{
    if (!dst || !s_cur.visible || y2 < 0 || y1 >= STAGE_H) return true;
    yahbs_rain_tick(now_ms);
    if (y1 < 0) y1 = 0;
    if (y2 >= STAGE_H) y2 = STAGE_H - 1;
    if (x1 < 0) x1 = 0;
    if (x2 >= STAGE_W) x2 = STAGE_W - 1;
    uint32_t w = tween_weight(now_ms);
    uint32_t first_strip = (uint32_t)y1 / BAND_H;
    uint32_t last_strip = (uint32_t)y2 / BAND_H;
    for (uint32_t strip = first_strip; strip <= last_strip; strip++) {
        if (!compose_bg_band(strip, w)) {
            memset(s_band, 0, sizeof(s_band));
            return false;
        }
        if (s_cur.rain) {
            yahbs_rain_render_layer(s_band, (int32_t)(strip * BAND_H), BAND_H,
                                    YAHBS_RAIN_LAYER_BG);
        }
        if (!compose_figures(strip, w)) {
            memset(s_band, 0, sizeof(s_band));
            return false;
        }
        if (s_cur.rain) {
            yahbs_rain_render_layer(s_band, (int32_t)(strip * BAND_H), BAND_H,
                                    YAHBS_RAIN_LAYER_FG);
        }
        int band_y0 = (int)(strip * BAND_H);
        for (int32_t y = y1; y <= y2; y++) {
            if (y < band_y0 || y >= band_y0 + BAND_H) continue;
            int32_t vx1 = x1, vx2 = x2;
            int32_t sx1, sx2;
            if (!bsp_display_visible_span(y, YAHBS_SCREEN_W, YAHBS_SCREEN_H,
                                          BSP_LVGL_SCREEN_RADIUS, &sx1, &sx2)) {
                continue;
            }
            if (vx1 < sx1) vx1 = sx1;
            if (vx2 > sx2) vx2 = sx2;
            if (vx1 > vx2) continue;
            uint16_t *row = dst + (size_t)(y - y1) * stride + (vx1 - x1);
            const uint16_t *src = &s_band[(size_t)(y - band_y0) * STAGE_W + vx1];
            size_t count = (size_t)(vx2 - vx1 + 1);
            if (s_skip_w > 0 && y >= s_skip_y && y < s_skip_y + s_skip_h) {
                int32_t sx1 = s_skip_x, sx2 = s_skip_x + s_skip_w - 1;
                if (sx2 >= vx1 && sx1 <= vx2) {
                    size_t left = (size_t)((sx1 > vx1 ? sx1 : vx1) - vx1);
                    size_t right = (size_t)(vx2 - (sx2 < vx2 ? sx2 : vx2));
                    if (left) memcpy(row, src, left * sizeof(uint16_t));
                    if (right) {
                        memcpy(row + count - right, src + count - right,
                               right * sizeof(uint16_t));
                    }
                    continue;
                }
            }
            memcpy(row, src, count * sizeof(uint16_t));
        }
    }
    return true;
}

void yahbs_stage_animate(uint32_t now_ms)
{
    yahbs_stage_tick(now_ms);
}
