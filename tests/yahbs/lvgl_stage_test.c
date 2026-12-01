// tests/yahbs/lvgl_stage_test.c —— 真 LVGL 9 PARTIAL 绘制/刷新 + 条带舞台合成。
#include "lvgl.h"
#include "yahbs_pack.h"
#include "yahbs_stage.h"

#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint32_t g_fail;
#define CHECK(cond, ...) do { if (!(cond)) { \
    fprintf(stderr, "FAIL %s:%d: ", __FILE__, __LINE__); \
    fprintf(stderr, __VA_ARGS__); fprintf(stderr, "\n"); g_fail++; } } while (0)

static uint8_t g_pack[8 * 1024 * 1024];
static uint16_t g_fb[320 * 240];
static uint16_t g_draw[320 * 20];
static uint32_t g_now_ms = 1000;
static uint16_t g_ref[320 * 180];

int64_t esp_timer_get_time(void) { return (int64_t)g_now_ms * 1000; }

bool bsp_display_visible_span(int32_t y, int32_t width, int32_t height,
                              int32_t radius, int32_t *x1, int32_t *x2)
{
    if (y < 0 || y >= height) return false;
    if (radius > width / 2) radius = width / 2;
    if (radius > height / 2) radius = height / 2;
    if (y >= radius && y < height - radius) { *x1 = 0; *x2 = width - 1; return true; }
    int32_t edge = y < radius ? radius - y : y - (height - 1 - radius);
    int32_t inset = 0;
    while ((inset + 1) * (inset + 1) + edge * edge <= radius * radius) inset++;
    *x1 = radius - inset; *x2 = width - radius + inset - 1;
    if (*x1 < 0) *x1 = 0;
    if (*x2 >= width) *x2 = width - 1;
    return *x1 <= *x2;
}

static void flush_cb(lv_display_t *disp, const lv_area_t *area, uint8_t *px)
{
    lv_draw_buf_t *buf = lv_display_get_buf_active(disp);
    CHECK(buf != NULL, "active draw buf");
    int32_t stride = (int32_t)(buf->header.stride / sizeof(uint16_t));
    if (area->y1 < YAHBS_STAGE_H) {
        int32_t y2 = area->y2 < YAHBS_STAGE_H - 1 ? area->y2 : YAHBS_STAGE_H - 1;
        CHECK(yahbs_stage_render((uint16_t *)px, area->x1, area->y1, area->x2, y2,
                                 stride, g_now_ms), "stage render in flush");
    }
    if (getenv("YAHBS_DBG")) {
        printf("flush %d,%d..%d,%d stride=%d\n", (int)area->x1, (int)area->y1,
               (int)area->x2, (int)area->y2, (int)stride);
    }
    int32_t w = lv_area_get_width(area);
    for (int32_t y = area->y1; y <= area->y2; y++) {
        for (int32_t x = area->x1; x <= area->x2; x++) {
            g_fb[y * 320 + x] = ((uint16_t *)px)[(y - area->y1) * stride + (x - area->x1)];
        }
    }
    (void)w;
    lv_display_flush_ready(disp);
}

static double compare_rect(const char *label, int x1, int y1, int x2, int y2)
{
    double mse = 0;
    int n = 0;
    for (int y = y1; y <= y2; y++) {
        for (int x = x1; x <= x2; x++) {
            uint16_t a = g_fb[y * 320 + x];
            uint16_t b = g_ref[y * 320 + x];
            int ar = (a >> 11) & 0x1F, br = (b >> 11) & 0x1F;
            int ag = (a >> 5) & 0x3F, bg = (b >> 5) & 0x3F;
            int ab = a & 0x1F, bb = b & 0x1F;
            int dr = (ar << 3 | ar >> 2) - (br << 3 | br >> 2);
            int dg = (ag << 2 | ag >> 4) - (bg << 2 | bg >> 4);
            int db = (ab << 3 | ab >> 2) - (bb << 3 | bb >> 2);
            mse += (double)(dr * dr + dg * dg + db * db);
            n += 3;
        }
    }
    double psnr = mse <= 0 ? 99.0 : 10.0 * log10(255.0 * 255.0 / (mse / n));
    printf("%-12s %d,%d..%d,%d psnr=%.2f\n", label, x1, y1, x2, y2, psnr);
    return psnr;
}

int main(int argc, char **argv)
{
    if (argc < 3) { fprintf(stderr, "usage: %s pack ref_dir\n", argv[0]); return 2; }
    FILE *f = fopen(argv[1], "rb");
    if (!f) { perror("pack"); return 2; }
    size_t n = fread(g_pack, 1, sizeof(g_pack), f);
    fclose(f);
    char err[160] = {0};
    CHECK(yahbs_pack_load(g_pack, (uint32_t)n, err, sizeof(err)), "pack: %s", err);
    char refpath[512];
    snprintf(refpath, sizeof(refpath), "%s/single.bin", argv[2]);
    FILE *rf = fopen(refpath, "rb");
    if (!rf) { perror("ref"); return 2; }
    CHECK(fread(g_ref, 2, 320 * 180, rf) == 320 * 180, "ref size");
    fclose(rf);

    lv_init();
    lv_display_t *disp = lv_display_create(320, 240);
    lv_display_set_color_format(disp, LV_COLOR_FORMAT_RGB565);
    lv_display_set_buffers(disp, g_draw, NULL, sizeof(g_draw), LV_DISPLAY_RENDER_MODE_PARTIAL);
    lv_display_set_flush_cb(disp, flush_cb);
    lv_obj_t *scr = lv_obj_create(NULL);
    lv_obj_set_style_bg_color(scr, lv_color_hex(0x000000), 0);
    lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);
    lv_screen_load(scr);
    lv_obj_t *stage_obj = lv_obj_create(scr);
    lv_obj_set_pos(stage_obj, 0, 0);
    lv_obj_set_size(stage_obj, 320, 180);
    lv_obj_set_style_bg_opa(stage_obj, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(stage_obj, 0, 0);
    lv_obj_set_style_pad_all(stage_obj, 0, 0);

    yahbs_stage_init();
    yahbs_stage_t st;
    memset(&st, 0, sizeof(st));
    uint32_t bgid = 0;
    yahbs_pack_find_asset("room_night.webp", &bgid);
    st.bg = (int32_t)bgid;
    st.fig[0] = -1;
    st.fig[2] = -1;
    uint32_t fig = 0;
    yahbs_pack_find_asset("claude/normal.webp", &fig);
    st.fig[1] = (int32_t)fig;
    st.logo = -1;
    st.rain = false;
    st.visible = true;
    CHECK(yahbs_stage_begin(&st, 0, g_now_ms, err, sizeof(err)), "stage: %s", err);

    memset(g_fb, 0, sizeof(g_fb));
    lv_obj_invalidate(stage_obj);
    lv_refr_now(disp);
    double full = compare_rect("full", 0, 0, 319, 179);
    CHECK(full >= 32.0, "full PSNR %.2f", full);
    for (int y = 180; y < 240; y++) {
        for (int x = 0; x < 320; x++) {
            if (g_fb[y * 320 + x] != 0) { CHECK(false, "panel row painted"); y = 240; break; }
        }
    }

    // Partial invalidation: only the requested rect is redrawn.
    for (int i = 0; i < 320 * 240; i++) g_fb[i] = 0xBEEF;
    lv_area_t part = {40, 50, 139, 89};
    lv_obj_invalidate_area(stage_obj, &part);
    lv_refr_now(disp);
    double roi = compare_rect("partial-roi", 40, 50, 139, 89);
    CHECK(roi >= 32.0, "partial ROI PSNR %.2f", roi);
    CHECK(g_fb[20 * 320 + 5] == 0xBEEF, "outside partial area untouched");
    CHECK(g_fb[200 * 320 + 300] == 0xBEEF, "panel untouched by stage");

    // Name tag rectangle is LVGL-owned and must survive the stage flush.
    lv_obj_t *tag = lv_obj_create(scr);
    lv_obj_set_pos(tag, 4, 160);
    lv_obj_set_size(tag, 60, 20);
    lv_obj_set_style_bg_color(tag, lv_color_hex(0xFF0000), 0);
    lv_obj_set_style_bg_opa(tag, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(tag, 0, 0);
    lv_obj_set_style_radius(tag, 0, 0);
    lv_obj_set_style_pad_all(tag, 0, 0);
    yahbs_stage_set_skip_rect(4, 160, 60, 20);
    memset(g_fb, 0, sizeof(g_fb));
    lv_obj_invalidate(stage_obj);
    lv_obj_invalidate(tag);
    lv_refr_now(disp);
    int tag_ok = 1;
    for (int y = 160; y < 180; y++)
        for (int x = 4; x < 64; x++)
            if (g_fb[y * 320 + x] != 0xF800) {
                if (tag_ok) printf("tag bad at %d,%d = %04X\n", x, y, g_fb[y * 320 + x]);
                tag_ok = 0;
            }
    {
        char dp[512];
        snprintf(dp, sizeof(dp), "%s/got_tag_fb.bin", argv[2]);
        FILE *df = fopen(dp, "wb");
        if (df) { fwrite(g_fb, 2, 320 * 240, df); fclose(df); }
    }
    CHECK(tag_ok, "name tag pixels preserved");
    // outside the tag, the stage still matches the reference
    lv_obj_add_flag(tag, LV_OBJ_FLAG_HIDDEN);
    yahbs_stage_set_skip_rect(0, 0, 0, 0);
    memset(g_fb, 0, sizeof(g_fb));
    lv_obj_invalidate(stage_obj);
    lv_refr_now(disp);
    double after = compare_rect("after-tag", 0, 0, 319, 179);
    CHECK(after >= 32.0, "after tag PSNR %.2f", after);

    if (g_fail) {
        fprintf(stderr, "%u failure(s)\n", (unsigned)g_fail);
        return 1;
    }
    printf("OK\n");
    return 0;
}
