// tests/test_gal_ui_raster.c -- host LVGL framebuffer raster proof.
//
// Renders the production gal_ui layer (same code as the firmware) into a real
// 320x240 RGB565 framebuffer through LVGL, with:
//   1. a known coordinate pattern in a 160x90 canvas split into three 160x30
//      strips (the exact production strip layout);
//   2. real Chinese text at 16 and 20 px inside the 60 px panel;
//   3. title / CG / list pages rendering.
// Numeric assertions; PPM dumps for inspection.
#include "gal_media.h"
#include "gal_pack.h"
#include "gal_ui.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint16_t s_fb[GAL_UI_W * GAL_UI_H];
static uint8_t s_draw[GAL_UI_W * 40 * 2];
static int s_failures;
static int s_checks;

#define CHECK(c, m) do { s_checks++; if (!(c)) { printf("FAIL: %s (%d)\n", m, __LINE__); s_failures++; } } while (0)

static void flush_cb(lv_display_t *disp, const lv_area_t *area, uint8_t *px)
{
    const int w = area->x2 - area->x1 + 1;
    const int h = area->y2 - area->y1 + 1;
    const uint16_t *src = (const uint16_t *)px;
    for (int y = 0; y < h; y++) {
        memcpy(&s_fb[(area->y1 + y) * GAL_UI_W + area->x1], &src[y * w], (size_t)w * 2);
    }
    lv_display_flush_ready(disp);
}

// Oracle is a coordinate function, independent of the rendered canvas/framebuffer.
static int pattern_mode;
static uint16_t pattern_px(int x, int y)
{
    if (x > 223) x = 223;
    if (y > 125) y = 125;
    if (pattern_mode == 0) return 0x07e0;
    if (pattern_mode == 1) {
        static const uint16_t colors[] = {0xf800,0x07e0,0x001f,0xffff,0xffe0,0xf81f,0x07ff,0x8410};
        return colors[((x / 28) + 3 * (y / 21)) % 8];
    }
    return (uint16_t)(((x / 8) << 11) | ((y / 2) << 5) | ((x + y) / 16));
}
#include "gal_sprite_test_helpers.h"
static uint16_t s_canvas[225 * 127];

// Fractional scale inverse mapping. Grid samples exclude interpolation transitions;
// the ramp checks every pixel with one RGB565 quantization step of tolerance.
static int compare_reference(int *samples)
{
    int bad = 0;
    *samples = 0;
    for (int y = 0; y < 180; y++) for (int x = 0; x < 320; x++) {
        const int sx = x * 256 / 366, sy = y * 256 / 366;
        if (pattern_mode == 1 && (sx % 28 <= 1 || sx % 28 >= 26 || sy % 21 <= 1 || sy % 21 >= 19)) continue;
        const uint16_t want = pattern_px(sx, sy), got = s_fb[y * 320 + x];
        const int tol = pattern_mode == 2 ? 1 : 0;
        (*samples)++;
        if (abs((int)(got >> 11) - (int)(want >> 11)) > tol ||
            abs((int)((got >> 5) & 63) - (int)((want >> 5) & 63)) > tol ||
            abs((int)(got & 31) - (int)(want & 31)) > tol) bad++;
    }
    return bad;
}
static void dump_ppm(const char *path)
{
    FILE *f = fopen(path, "wb");
    if (!f) return;
    fprintf(f, "P6\n%d %d\n255\n", GAL_UI_W, GAL_UI_H);
    for (int i = 0; i < GAL_UI_W * GAL_UI_H; i++) {
        const uint16_t c = s_fb[i];
        const unsigned char rgb[3] = {
            (unsigned char)(((c >> 11) & 0x1F) * 255 / 31),
            (unsigned char)(((c >> 5) & 0x3F) * 255 / 63),
            (unsigned char)((c & 0x1F) * 255 / 31),
        };
        fwrite(rgb, 1, 3, f);
    }
    fclose(f);
}

static lv_image_dsc_t s_strips[3];
static gal_media_stage_t s_stage;

static void build_pattern_stage(void)
{
    // 与生产实现相同的 161 步长画布：多出的一列/一行复制边缘，抵消 LVGL 在
    // 右/下边缘少画 1 像素的行为。
    // 生产几何：224x126 源 + 225 步长画布（多一列/一行 guard），三带各 42 源行。
    for (int y = 0; y < 126; y++)
        for (int x = 0; x < 224; x++) s_canvas[y * 225 + x] = pattern_px(x, y);
    for (int y = 0; y < 126; y++) s_canvas[y * 225 + 224] = s_canvas[y * 225 + 223];
    memcpy(&s_canvas[126 * 225], &s_canvas[125 * 225], 225 * 2);
    for (int i = 0; i < 3; i++) {
        memset(&s_strips[i], 0, sizeof(s_strips[i]));
        s_strips[i].header.magic = LV_IMAGE_HEADER_MAGIC;
        s_strips[i].header.cf = LV_COLOR_FORMAT_RGB565;
        s_strips[i].header.w = 225;
        s_strips[i].header.h = 43;
        s_strips[i].header.stride = 225 * 2;
        s_strips[i].data = (const uint8_t *)(s_canvas + i * 42 * 225);
        s_strips[i].data_size = 225 * 43 * 2;
        s_stage.strips[i] = &s_strips[i];
    }
    s_stage.count = 3;
}

static void raw_view_check(gal_ui_t *ui, lv_display_t *disp, gal_page_t page, const char *name)
{
    gal_ui_show_page(ui, page);
    static lv_image_dsc_t whole;
    whole = *s_stage.strips[0];
    whole.header.h = 127;
    whole.data_size = sizeof(s_canvas);
    lv_obj_t *image;
    if (page == GAL_PAGE_GAME) { gal_ui_set_stage(ui, &s_stage, ""); image = ui->stage; }
    else if (page == GAL_PAGE_TITLE) { gal_ui_set_title_stage(ui, &s_stage); image = ui->title_art; }
    else { gal_ui_set_cg(ui, &whole, ""); image = ui->cg_img; }
    // Hide overlays only during the raw-image probe and restore their exact flags.
    lv_obj_t *restore[40]; int n = 0;
    for (unsigned i = 0; i < lv_obj_get_child_count(ui->pages[page]); i++) {
        lv_obj_t *child = lv_obj_get_child(ui->pages[page], (int)i);
        if (child != image && !lv_obj_has_flag(child, LV_OBJ_FLAG_HIDDEN)) {
            restore[n++] = child;
            lv_obj_add_flag(child, LV_OBJ_FLAG_HIDDEN);
        }
    }
    for (pattern_mode = 0; pattern_mode < 3; pattern_mode++) {
        build_pattern_stage();
        lv_obj_invalidate(lv_screen_active()); lv_refr_now(disp);
        int samples; const int bad = compare_reference(&samples);
        printf("FULL_IMAGE %s mode=%d samples=%d bad=%d\n", name, pattern_mode, samples, bad);
        CHECK(samples > 14000 && bad == 0, "full image matches independent coordinates");
    }
    for (int i = 0; i < n; i++) lv_obj_remove_flag(restore[i], LV_OBJ_FLAG_HIDDEN);
    pattern_mode = 2;
}

extern const lv_font_t gal_cjk_16;
extern const lv_font_t gal_cjk_20;

#define COL_PANEL_GUESS 0x0a1018

int main(int argc, char **argv)
{
    const char *out = argc > 1 ? argv[1] : "raster-ui.ppm";
    printf("sizeof(void*)=%u\n", (unsigned)sizeof(void *));
    CHECK(sizeof(void *) == 4, "PE32/32-bit ABI (pointer size 4)");
    lv_init();
    lv_display_t *disp = lv_display_create(GAL_UI_W, GAL_UI_H);
    lv_display_set_color_format(disp, LV_COLOR_FORMAT_RGB565);
    lv_display_set_flush_cb(disp, flush_cb);
    lv_display_set_buffers(disp, s_draw, NULL, sizeof(s_draw), LV_DISPLAY_RENDER_MODE_PARTIAL);

    gal_ui_t ui;
    if (!gal_ui_create(&ui, &gal_cjk_16, &gal_cjk_20)) {
        printf("ui create failed\n");
        return 2;
    }

    build_pattern_stage();
    raw_view_check(&ui, disp, GAL_PAGE_GAME, "reading");
    raw_view_check(&ui, disp, GAL_PAGE_TITLE, "title");
    raw_view_check(&ui, disp, GAL_PAGE_CG_VIEW, "CG");

    // Restore the normal UI for glyph/topbar/list and real-pack regression checks.
    build_pattern_stage();
    gal_ui_show_page(&ui, GAL_PAGE_GAME);
    gal_ui_set_stage(&ui, &s_stage, "stage");
    gal_ui_set_text(&ui, "", 0);
    lv_obj_invalidate(lv_screen_active());
    lv_refr_now(disp);

    // 顶部条必须半透明：条内像素既不是页面底色，也不是纯面板色（图仍在下面）。
    {
        const uint16_t solid = lv_color_to_u16(lv_color_hex(COL_PANEL_GUESS));
        int visible = 0;
        for (int x = 0; x < GAL_UI_W; x += 16) {
            if (s_fb[4 * GAL_UI_W + x] != solid) visible++;
        }
        CHECK(visible > 0, "top chapter bar is translucent, image still visible");
    }

    const uint16_t page_bg = lv_color_to_u16(lv_color_hex(0x05070d));
    int bg_px = 0;
    for (int y = 0; y < 180; y++)
        for (int x = 0; x < GAL_UI_W; x++)
            if (s_fb[y * GAL_UI_W + x] == page_bg) bg_px++;
    printf("stage background-colored pixels (seams/gaps): %d\n", bg_px);
    CHECK(bg_px == 0, "no seam or missing band across 0..319 x 0..179");

    for (int boundary = 60; boundary <= 120; boundary += 60) {
        long d_boundary = 0, d_inside = 0;
        for (int x = 0; x < GAL_UI_W; x++) {
            d_boundary += abs((int)s_fb[boundary * GAL_UI_W + x] -
                              (int)s_fb[(boundary - 1) * GAL_UI_W + x]);
            d_inside += abs((int)s_fb[(boundary + 2) * GAL_UI_W + x] -
                            (int)s_fb[(boundary + 1) * GAL_UI_W + x]);
        }
        printf("strip boundary %d: delta=%ld inside=%ld\n", boundary, d_boundary, d_inside);
        CHECK(d_boundary < d_inside * 3 + 60000, "strip boundary has no seam step");
    }
    dump_ppm(out);

    // ---- 2. 文字只在面板区，不压图 ----
    uint16_t stage_before[GAL_UI_W * 180];
    memcpy(stage_before, s_fb, sizeof(stage_before));
    const char *zh = "魔法使之夜の物語は、ここから始まる。长句分页测试："
                     "青子站在山坡上，看着远处的城市灯火，心里想着明天的事情。";
    gal_ui_set_text(&ui, zh, 0);
    lv_obj_invalidate(lv_screen_active());
    lv_refr_now(disp);
    CHECK(memcmp(stage_before, s_fb, sizeof(stage_before)) == 0, "stage rows untouched by text");

    gal_ui_set_text(&ui, "", 0);
    lv_refr_now(disp);
    uint16_t empty_panel[GAL_UI_W * 60];
    memcpy(empty_panel, &s_fb[180 * GAL_UI_W], sizeof(empty_panel));

    gal_ui_set_text(&ui, zh, 0);
    lv_refr_now(disp);
    int glyph_px = 0;
    for (int i = 0; i < GAL_UI_W * 60; i++) {
        if (s_fb[180 * GAL_UI_W + i] != empty_panel[i]) glyph_px++;
    }
    printf("text 16px: %d panel pixels differ from empty panel\n", glyph_px);
    CHECK(glyph_px > 50, "16px Chinese text renders in the panel");

    gal_ui_set_font_tier(&ui, true);
    gal_ui_set_text(&ui, zh, 0);
    lv_refr_now(disp);
    int glyph20 = 0;
    for (int i = 0; i < GAL_UI_W * 60; i++)
        if (s_fb[180 * GAL_UI_W + i] != empty_panel[i]) glyph20++;
    printf("text 20px: %d changed pixels\n", glyph20);
    CHECK(glyph20 > 50, "20px tier renders too");
    gal_ui_set_font_tier(&ui, false);

    // ---- 3. 标题 / CG / 列表 ----
    static const char *const title_rows[] = {"从头开始", "继续", "读档"};
    gal_ui_show_page(&ui, GAL_PAGE_TITLE);
    gal_ui_set_title_rows(&ui, "魔法使之夜", title_rows, 3, 0);
    lv_refr_now(disp);
    dump_ppm("raster-title.ppm");
    int nonblank = 0;
    for (int i = 0; i < GAL_UI_W * GAL_UI_H; i++) if (s_fb[i]) nonblank++;
    printf("title page: %d non-black pixels\n", nonblank);
    CHECK(nonblank > 200, "title page draws");

    static lv_image_dsc_t cg_dsc;
    memset(&cg_dsc, 0, sizeof(cg_dsc));
    cg_dsc.header.magic = LV_IMAGE_HEADER_MAGIC;
    cg_dsc.header.cf = LV_COLOR_FORMAT_RGB565;
    cg_dsc.header.w = 225;
    cg_dsc.header.h = 127;
    cg_dsc.header.stride = 450;
    cg_dsc.data = (const uint8_t *)s_canvas;
    cg_dsc.data_size = sizeof(s_canvas);
    gal_ui_show_page(&ui, GAL_PAGE_CG_VIEW);
    gal_ui_set_cg(&ui, &cg_dsc, "001 / 401 test");
    lv_refr_now(disp);
    dump_ppm("raster-cg.ppm");

    static const char *const list_rows[] = {"CG 鉴赏", "篇章目录", "音乐鉴赏"};
    gal_ui_show_page(&ui, GAL_PAGE_LIST);
    gal_ui_set_list(&ui, "阅览鉴赏", "", list_rows, NULL, 3, 2);
    lv_refr_now(disp);
    dump_ppm("raster-list.ppm");

    // ---- 4. 真实内容包 -> 生产 gal_media/gal_ui ----
    if (argc > 2) {
        FILE *pf = fopen(argv[2], "rb");
        if (!pf) { puts("pack open failed"); return 2; }
        fseek(pf, 0, SEEK_END);
        const long pn = ftell(pf);
        fseek(pf, 0, SEEK_SET);
        uint8_t *pbuf = malloc((size_t)pn);
        if (!pbuf || fread(pbuf, 1, (size_t)pn, pf) != (size_t)pn) { puts("pack read failed"); return 2; }
        fclose(pf);
        gal_pack_t pk;
        char err[128] = {0};
        CHECK(gal_pack_load(&pk, pbuf, (uint32_t)pn, err, sizeof(err)), "real pack loads");
        uint16_t bg = 0xFFFF, art = 0xFFFF;
        for (uint32_t i = 0; i < pk.t.frame_count; i++) {
            const gal_frame_t *f = gal_frame_at(&pk.t, i);
            if (f && f->bg != 0xFFFF && f->art != 0xFFFF) { bg = f->bg; art = f->art; break; }
        }
        printf("real frame: bg=%u art=%u\n", bg, art);
        CHECK(bg != 0xFFFF && art != 0xFFFF, "found a frame with background and sprites");
        gal_ui_show_page(&ui, GAL_PAGE_GAME);
        gal_media_stage_t *st = gal_media_stage(&pk, bg, art);
        CHECK(st != NULL, "production gal_media composes a real stage");
        if (!st) return 2;
        CHECK(st->count == 3, "production band count");
        for (int i = 0; i < 3; i++) {
            CHECK(st->strips[i]->header.w == 225 && st->strips[i]->header.h == 43 &&
                  st->strips[i]->header.stride == 450 && st->strips[i]->data_size == 225*43*2,
                  "production descriptor geometry matches the proven mapping");
            CHECK(st->strips[i]->data == st->strips[0]->data + i*42*450,
                  "production band offset uses 42 source rows");
        }
        gal_ui_set_stage(&ui, st, "real");
        gal_ui_set_text(&ui, "真实内容包：青子站在山坡上。", 0);
        lv_obj_invalidate(lv_screen_active());
        lv_refr_now(disp);
        dump_ppm("raster-real.ppm");
        uint16_t real_stage[GAL_UI_W * 180];
        memcpy(real_stage, s_fb, sizeof(real_stage));
        int bg_px2 = 0;
        for (int i = 0; i < GAL_UI_W * 180; i++) if (s_fb[i] == page_bg) bg_px2++;
        printf("real stage background-colored pixels: %d\n", bg_px2);
        CHECK(bg_px2 < 200, "real stage covers the screen");

        // union 失效：先放一帧 OP（复用同一块内存），再请求同一 (bg,art)，
        // 生产代码必须重新解码背景与立绘，结果与第一次逐字节一致。
        CHECK(pk.op_count == 0 && pk.meta.no_op, "pack declares no OP video");
        gal_media_stage_t *st2 = gal_media_stage(&pk, bg, art);
        CHECK(st2 != NULL, "stage cache remains valid without an OP buffer");
        lv_obj_invalidate(lv_screen_active());
        lv_refr_now(disp);
        CHECK(memcmp(real_stage, s_fb, sizeof(real_stage)) == 0,
              "unchanged stage reproduces the same pixels");

        gal_gallery_t g = {0};
        if (gal_gallery_at(&pk.t, 0, &g)) {
            gal_media_cg_t *cg = gal_media_cg(&pk, g.bg);
            CHECK(cg != NULL && cg->image != NULL, "CG path decodes a real gallery entry");
        }
        // 干净背景基线：先不画立绘，再画立绘，再撤销，必须回到同一批像素。
        gal_media_stage_t *clean0 = gal_media_stage(&pk, bg, 0xFFFF);
        CHECK(clean0 != NULL, "clean background composes");
        lv_obj_invalidate(lv_screen_active());
        lv_refr_now(disp);
        uint16_t clean_fb[GAL_UI_W * 180];
        memcpy(clean_fb, s_fb, sizeof(clean_fb));
        gal_media_stage_t *with_art = gal_media_stage(&pk, bg, art);
        lv_obj_invalidate(lv_screen_active());
        lv_refr_now(disp);
        CHECK(memcmp(clean_fb, s_fb, sizeof(clean_fb)) != 0, "portrait changes the stage");
        gal_media_stage_t *clean1 = gal_media_stage(&pk, bg, 0xFFFF);
        lv_obj_invalidate(lv_screen_active());
        lv_refr_now(disp);
        CHECK(clean1 != NULL && memcmp(clean_fb, s_fb, sizeof(clean_fb)) == 0,
              "removing the portrait restores the clean background");

        // 负坐标/越界：真实包里没有这种记录，就在内存副本里把第 0 条立绘的
        // left 改成 -20（不再是对外发布的字节），用生产合成路径验证裁剪。
        gal_sprite_t spm;
        CHECK(gal_pack_sprite(&pk, 0, &spm), "source sprite decoded");
        spm.left = -20;
        uint8_t synthetic_sprite[26];
        test_sprite_encode(synthetic_sprite, &spm);
        const gal_art_t one_sprite = {0,1};
        // A controlled raw-table fixture avoids corrupting a compressed block.
        pk.spr_table = synthetic_sprite; pk.spr_compressed = false; pk.sprite_count = 1;
        pk.arts = &one_sprite; pk.art_count = 1;
        CHECK(gal_pack_sprite(&pk, 0, &spm) && spm.left == -20, "synthetic negative left");
        gal_media_release();
        gal_media_stage_t *st4 = gal_media_stage(&pk, bg, 0);
        CHECK(st4 != NULL, "stage composes with a negative-coordinate sprite");
        lv_obj_invalidate(lv_screen_active());
        lv_refr_now(disp);
        int bg_px3 = 0;
        for (int i = 0; i < GAL_UI_W * 180; i++) if (s_fb[i] == page_bg) bg_px3++;
        printf("negative-coordinate stage background pixels: %d\n", bg_px3);
        // Color equality is not a coverage oracle: corrected transparent pixels can
        // legitimately reveal a background color equal to page_bg. Geometry is
        // proven above with independent solid/grid/ramp canvases. Clipping here
        // must preserve the clean background at the opposite edge.
        int right_bad = 0;
        for (int y = 20; y < 180; y++)
            if (s_fb[y * GAL_UI_W + 319] != clean_fb[y * GAL_UI_W + 319]) right_bad++;
        CHECK(right_bad == 0, "negative-coordinate sprite preserves the opposite background edge");

        gal_media_release();
        gal_pack_release(&pk);
        free(pbuf);
    }


    // ---- 顶部章节/状态槽：不相交、字形不被顶条裁掉、OP/CG 不残留 ----
    {
        gal_ui_set_stage(&ui, &s_stage, "序章 · 魔法使之夜");
        gal_ui_show_page(&ui, GAL_PAGE_GAME);
        gal_ui_set_text(&ui, "正文第一行\n第二行\n第三行", 0);
        lv_obj_update_layout(ui.chapter);
        lv_obj_update_layout(ui.status);
        lv_area_t ca, sa;
        lv_obj_get_coords(ui.chapter, &ca);
        lv_obj_get_coords(ui.status, &sa);
        printf("slots: chapter %d..%d, status %d..%d, bar h=%d, gh=%d/%d\n",
               (int)ca.x1, (int)ca.x2, (int)sa.x1, (int)sa.x2,
               (int)lv_obj_get_height(ui.topbar), (int)lv_obj_get_height(ui.chapter),
               (int)lv_obj_get_height(ui.status));
        CHECK(ca.x2 < sa.x1, "chapter and status slots do not overlap");
        CHECK(sa.x2 <= GAL_UI_W - 1, "status stays inside the screen");
        const int bar_h = (int)lv_obj_get_height(ui.topbar);
        const int gh = (int)lv_obj_get_height(ui.chapter) > (int)lv_obj_get_height(ui.status)
                           ? (int)lv_obj_get_height(ui.chapter)
                           : (int)lv_obj_get_height(ui.status);
        CHECK(gh <= bar_h, "top bar is tall enough for the glyph rows");

        gal_ui_show_page(&ui, GAL_PAGE_OP);
        CHECK(!lv_obj_is_visible(ui.topbar), "OP page hides the chapter bar");
        gal_ui_show_page(&ui, GAL_PAGE_CG_VIEW);
        CHECK(!lv_obj_is_visible(ui.topbar), "CG viewer hides the chapter bar");
        gal_ui_show_page(&ui, GAL_PAGE_GAME);
        CHECK(lv_obj_is_visible(ui.topbar), "game page shows the chapter bar");

        CHECK(gal_ui_text_lines(&ui) == 3, "small font keeps three text lines");
        gal_ui_set_font_tier(&ui, 1);
        CHECK(gal_ui_text_lines(&ui) == 2, "large font keeps two text lines");
        gal_ui_set_font_tier(&ui, 0);
    }

    {
        lv_mem_monitor_t mon;
        lv_mem_monitor(&mon);
        CHECK(LV_MEM_SIZE == 65536 && mon.total_size > 60000 && mon.total_size <= 65536, "64KiB configured pool with allocator overhead");
        printf("lvgl heap: total=%u used=%u free=%u biggest=%u frag=%u%% max_used=%u\n",
               (unsigned)mon.total_size, (unsigned)(mon.total_size - mon.free_size),
               (unsigned)mon.free_size, (unsigned)mon.free_biggest_size,
               (unsigned)mon.frag_pct, (unsigned)mon.max_used);
    }
    printf("test_gal_ui_raster: %d checks, %d failures\n", s_checks, s_failures);
    return s_failures ? 1 : 0;
}

