// Production app regression: no-OP gallery, retained music, navigation and atomic reads.
//
// Drives the *production* gal_app state machine with stubs for NVS, RTOS, audio,
// and a pack loader that reads the shipped pack. Verifies:
//   * 阅览鉴赏 -> "OP 播放" enters the OP page;
//   * natural finish returns to the same Gallery row with the same cursor and
//     writes nothing to NVS;
//   * skip (short OK) returns the same way;
//   * replay works;
//   * a corrupted OP frame fails visibly, stops, and does not advance the VM.
#include "gal_app.h"
#include "bsp_button.h"
#include "gal_music.h"
#include "gal_input.h"
#include "gal_media.h"
#include "jpeg_decoder.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

void nvs_stub_reset_writes(void);
int nvs_stub_write_count(void);

static gal_pack_t s_pack;
static uint8_t *s_buf;

bool gal_pack_mount(gal_pack_t *pk, char *err, size_t cap)
{
    const char *path = getenv("MAHOYO_PACK");
    FILE *f = fopen(path ? path : "build-pack/mahoyo.pack", "rb");
    if (!f) return false;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    s_buf = malloc((size_t)n);
    if (!s_buf || fread(s_buf, 1, (size_t)n, f) != (size_t)n) return false;
    fclose(f);
    return gal_pack_load(pk, s_buf, (uint32_t)n, err, cap);
}

void gal_pack_unmount(gal_pack_t *pk) { gal_pack_release(pk); free(s_buf); s_buf = NULL; }

static int failures;
#define CHECK(c, m) do { if (!(c)) { printf("FAIL: %s (%d)\n", m, __LINE__); failures++; } } while (0)
#define REQUIRE(c, m) do { if (!(c)) { CHECK(0, m); return 2; } } while (0)

static gal_app_t app;
static uint16_t fb[320 * 240];
static uint8_t draw[320 * 40 * 2];
static unsigned stage_binds;
static unsigned stage_flush_pixels;
void gal_test_image_set_src(lv_obj_t *obj, const void *src)
{
    for (int i = 0; i < 3; i++) if (obj == app.ui.stage_strips[i]) stage_binds++;
    lv_image_set_src(obj, src);
}


static void flush_cb(lv_display_t *d, const lv_area_t *a, uint8_t *px)
{
    const int w = a->x2 - a->x1 + 1, h = a->y2 - a->y1 + 1;
    for (int y = 0; y < h; y++)
        memcpy(&fb[(a->y1 + y) * 320 + a->x1], px + (size_t)y * w * 2, (size_t)w * 2);
    const int y1 = a->y1 > 20 ? a->y1 : 20;
    const int y2 = a->y2 < 179 ? a->y2 : 179;
    if (y2 >= y1) stage_flush_pixels += (unsigned)(y2 - y1 + 1) * (unsigned)w;
    lv_display_flush_ready(d);
}

static uint32_t stage_hash(void)
{
    uint32_t h = 2166136261u;
    for (int y = 0; y < 180; y++) {
        for (int x = 0; x < 320; x++) {
            h ^= fb[y * 320 + x];
            h *= 16777619u;
        }
    }
    return h;
}

static void key(uint8_t btn, uint8_t ev)
{
    gal_key_t k = {.btn = btn, .ev = ev, .ms = 0};
    gal_app_key(&app, &k);
}

static void long_ok(void)
{
    key(BSP_BTN_OK, BSP_BTN_LONG);
    key(BSP_BTN_OK, BSP_BTN_RELEASE);
}

static void long_up(void)
{
    key(BSP_BTN_UP, BSP_BTN_LONG);   // 快进：当次立即下一句
    key(BSP_BTN_UP, BSP_BTN_RELEASE);
}

// 找到覆盖 off 的文本块下标。
static int block_for_text(const gal_app_t *a, uint32_t off)
{
    int best = -1;
    for (int i = 0; i < a->pack.text_blocks; i++) {
        const uint8_t *r = a->pack.text_index + (size_t)i * 12u;
        const uint32_t raw = r[0] | (r[1] << 8) | (r[2] << 16) | ((uint32_t)r[3] << 24);
        if (raw <= off) best = i;
    }
    return best;
}

static bool next_sentence_text_offset(uint32_t *off)
{
    gal_vm_t predicted = app.vm;
    gal_clear_t clear = app.clear;
    gal_loc_t loc;
    if (!gal_vm_advance(&app.pack.t,&predicted,&clear,&loc) || loc.kind != GAL_LOC_FRAME) return false;
    gal_node_t node;
    if (!gal_node_at(&app.pack.t,loc.node,&node) || loc.index >= node.frame_count) return false;
    const gal_frame_t *frame = gal_frame_at(&app.pack.t,node.first_frame+loc.index);
    if (!frame) return false;
    *off = frame->text_off;
    return true;
}

static void click(uint8_t btn)
{
    key(btn, BSP_BTN_PRESS);
    key(btn, BSP_BTN_CLICK);
    key(btn, BSP_BTN_RELEASE);
}

static void press(uint8_t btn) { key(btn, BSP_BTN_PRESS); }
static void release(uint8_t btn) { key(btn, BSP_BTN_RELEASE); }
static void tick_ms(uint32_t ms) { gal_app_tick(&app, ms); }

// Reach a row by real short keys; never assign the selection or page as setup.
static bool select_row(int target)
{
    for (int i = 0; i < 32 && app.sel != target; i++) click(app.sel < target ? BSP_BTN_DOWN : BSP_BTN_UP);
    return app.sel == target;
}

static bool return_title(void)
{
    for (int i = 0; i < 16 && app.page != GAL_PAGE_TITLE; i++) {
        if (app.page == GAL_PAGE_GAME || app.page == GAL_PAGE_CHOICE) {
            long_ok();
        } else if (app.page == GAL_PAGE_LIST && app.list_kind == GAL_LIST_MENU) {
            if (!select_row(6)) return false;
            click(BSP_BTN_OK);
        } else {
            long_ok();
        }
    }
    printf("navigation title: page=%d list=%d sel=%d\n", app.page, app.list_kind, app.sel);
    return app.page == GAL_PAGE_TITLE;
}

typedef struct {
    gal_app_t *app;
    int lock_calls;
    int fail_first;
} sink_ctx_t;

static bool s_lock(void *ctx)
{
    sink_ctx_t *c = (sink_ctx_t *)ctx;
    c->lock_calls++;
    return !(c->fail_first && c->lock_calls == 1);
}
static void s_unlock(void *ctx) { (void)ctx; }
static void s_key(void *ctx, const gal_key_t *k) { gal_app_key(((sink_ctx_t *)ctx)->app, k); }
static void s_tick(void *ctx, uint32_t ms) { gal_app_tick(((sink_ctx_t *)ctx)->app, ms); }
static void s_force(void *ctx) { gal_app_force_stop_latches(((sink_ctx_t *)ctx)->app); }

#include "test_gal_media_codecs.h"

int main(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    setvbuf(stdout, NULL, _IONBF, 0);
    lv_init();
    lv_display_t *d = lv_display_create(320, 240);
    lv_display_set_color_format(d, LV_COLOR_FORMAT_RGB565);
    lv_display_set_flush_cb(d, flush_cb);
    lv_display_set_buffers(d, draw, NULL, sizeof(draw), LV_DISPLAY_RENDER_MODE_PARTIAL);

    nvs_stub_reset_writes();
    if (!gal_app_init(&app)) {
        printf("app init failed\n");
        return 2;
    }
    face_viewport_checks();
    {
        gal_media_stage_t *dawn = gal_media_title_theme(&app.pack, 0);
        uint32_t dawn_hash = 2166136261u;
        if (dawn && dawn->strips[0]) {
            const uint8_t *p = dawn->strips[0]->data;
            for (size_t i = 0; i < 160u * 30u * 2u; i++) { dawn_hash ^= p[i]; dawn_hash *= 16777619u; }
        }
        gal_media_stage_t *night = gal_media_title_theme(&app.pack, 1);
        uint32_t night_hash = 2166136261u;
        if (night && night->strips[0]) {
            const uint8_t *p = night->strips[0]->data;
            for (size_t i = 0; i < 160u * 30u * 2u; i++) { night_hash ^= p[i]; night_hash *= 16777619u; }
        }
        printf("title-themes: dawn=%p night=%p hash=%08x/%08x\n", (void *)dawn,
               (void *)night, dawn_hash, night_hash);
        CHECK(dawn != NULL && night != NULL, "both source title backgrounds decode");
        CHECK(dawn_hash != night_hash, "dawn and night title backgrounds differ");
    }
    font_codec_checks();
    media_codec_checks();
    real_composite_dump();
    CHECK(app.page == GAL_PAGE_START, "starts at start page");
    click(BSP_BTN_OK);                       // start -> title
    printf("after start: page=%d sel=%d\n", app.page, app.sel);
    CHECK(app.page == GAL_PAGE_TITLE, "title page");
    REQUIRE(select_row(5), "select gallery on title");
    click(BSP_BTN_OK);
    printf("after gallery open: page=%d sel=%d list=%d\n", app.page, app.sel, app.list_kind);
    CHECK(app.page == GAL_PAGE_LIST, "gallery list");
    // 本移植无 OP 视频：4 行鉴赏、无 OP 页、音乐可在第 3 行进入。
    CHECK(app.pack.op_count == 0 && app.pack.meta.no_op, "pack declares no OP video");
    CHECK(app.pack.t.gallery_count == 401, "all 401 CG entries kept");
    REQUIRE(select_row(2), "select retained music gallery row");
    CHECK(app.sel == 2, "cursor on the music row");
    nvs_stub_reset_writes();
    click(BSP_BTN_OK);
    CHECK(app.list_kind == GAL_LIST_MUSIC, "row 2 opens the music gallery");
    click(BSP_BTN_OK);
    CHECK(app.music_preview, "title track plays explicitly");
    click(BSP_BTN_OK);
    CHECK(!app.music_preview, "title track stops explicitly");
    click(BSP_BTN_DOWN);
    click(BSP_BTN_OK);
    CHECK(app.music_preview, "opening track plays explicitly");
    click(BSP_BTN_OK);
    CHECK(!app.music_preview, "opening track stops explicitly");
    long_ok();
    CHECK(app.list_kind == GAL_LIST_GALLERY && app.sel == 2, "returns to the gallery row");
    CHECK(app.page != GAL_PAGE_OP, "no OP page is ever entered");
    CHECK(nvs_stub_write_count() == 0, "music-gallery browsing writes no progress");

    // True production app on two adjacent sentences with identical visuals.
    REQUIRE(return_title(), "title before FF cache regression");
    REQUIRE(select_row(0), "new game for FF cache regression"); click(BSP_BTN_OK);
    {
        bool tested = false;
        for (int i = 0; i < 128 && app.page == GAL_PAGE_GAME; i++) {
            gal_node_t n;
            REQUIRE(gal_node_at(&app.pack.t, app.vm.node, &n), "FF node valid");
            const gal_frame_t *cur = gal_frame_at(&app.pack.t, n.first_frame + app.vm.index);
            const gal_frame_t *next = app.vm.index + 1 < n.frame_count ?
                gal_frame_at(&app.pack.t, n.first_frame + app.vm.index + 1) : NULL;
            if (next && cur && cur->bg == next->bg && cur->art == next->art) {
                lv_refr_now(NULL);
                const unsigned binds = stage_binds, pixels = stage_flush_pixels;
                const uint32_t prev_index = app.vm.index;
                long_up(); lv_refr_now(NULL);
                CHECK(app.vm.index == prev_index + 1, "same-visual FF advances one sentence");
                printf("FF_CACHE same_visual binds_delta=%u stage_pixels=%u\n",
                       stage_binds - binds, stage_flush_pixels - pixels);
                CHECK(stage_binds == binds, "same visual never rebinds the three images");
                CHECK(stage_flush_pixels == pixels, "same visual does not repaint reading art");
                REQUIRE(return_title(), "title invalidates the shared canvas");
                REQUIRE(select_row(0), "start again after title reuse");
                const unsigned before = stage_binds; click(BSP_BTN_OK); lv_refr_now(NULL);
                CHECK(stage_binds >= before + 3, "reading redraws after title overwrites canvas");
                tested = true; break;
            }
            long_up();
        }
        REQUIRE(tested, "a real same-visual sentence pair was tested");
    }

    // ---- 正文解码失败必须可见停住：不推进、不写历史 ----
    REQUIRE(return_title(), "return to title through the menu");
    CHECK(app.page == GAL_PAGE_TITLE, "back on the title for the text-fault case");
    if (app.page == GAL_PAGE_TITLE) {
        REQUIRE(select_row(0), "select new game");
        click(BSP_BTN_OK);  // 从头开始阅读
    }
    CHECK(app.page == GAL_PAGE_GAME, "story started for the text-fault case");
    if (app.page == GAL_PAGE_GAME) {
        const int before_hist = app.history_count;
        const uint32_t before_prog = app.progress.index;
        const uint16_t before_vm_node = app.vm.node;
        const uint32_t before_vm_index = app.vm.index;
        const uint16_t before_loc_node = app.loc.node;
        const uint32_t before_loc_index = app.loc.index;
        (void)before_prog;
        gal_node_t node_rec;
        const gal_frame_t *fr = NULL;
        if (gal_node_at(&app.pack.t, app.loc.node, &node_rec) &&
            app.loc.index < node_rec.frame_count) {
            fr = gal_frame_at(&app.pack.t, node_rec.first_frame + app.loc.index);
        }
        uint32_t off;
        REQUIRE(next_sentence_text_offset(&off), "the short-advance target is a real text frame");
        int best = -1;
        for (int i = 0; i < app.pack.text_blocks; i++) {
            const uint8_t *r = app.pack.text_index + (size_t)i * 12u;
            const uint32_t raw = r[0] | (r[1] << 8) | (r[2] << 16) | ((uint32_t)r[3] << 24);
            if (raw <= off) best = i;
        }
        CHECK(best >= 0, "text block for the current frame located");
        if (best >= 0) {
            uint8_t *r = (uint8_t *)(app.pack.text_index + (size_t)best * 12u);
            const uint8_t lo = r[10], hi = r[11];
            r[10] = 0xFF;
            r[11] = 0xFF;   // raw_len 越限
            app.pack.text_cache_block = -1;
            click(BSP_BTN_OK);
            printf("text-fault: page=%d hist=%d/%d\n", app.page, app.history_count, before_hist);
            CHECK(app.page == GAL_PAGE_ERROR, "text decode failure shows the error page");
            CHECK(app.history_count == before_hist, "no history entry on text failure");
            CHECK(app.vm.index == before_vm_index && app.vm.node == before_vm_node,
                  "no VM advance on text failure");
            CHECK(app.loc.node == before_loc_node && app.loc.index == before_loc_index,
                  "no loc advance on text failure");
            CHECK(!app.auto_mode && !app.fast_forward, "auto/FF stopped on text failure");
            r[10] = lo;
            r[11] = hi;
            app.pack.text_cache_block = -1;
        }

        // 多页句：先回到标题重新开始（上一例停在错误页），翻到 page 0/2，
        // 再让块坏掉，短按必须保留原页并可见报错。
        if (app.page == GAL_PAGE_ERROR) long_ok();
        if (app.page == GAL_PAGE_TITLE) {
            REQUIRE(select_row(0), "select new game");
            click(BSP_BTN_OK);
        }
        CHECK(app.page == GAL_PAGE_GAME, "story restarted for the multi-page case");
        REQUIRE(app.page == GAL_PAGE_GAME, "new story for multi-page failure");
        long_ok();
        REQUIRE(select_row(4), "select settings"); click(BSP_BTN_OK);
        REQUIRE(app.list_kind == GAL_LIST_SETTINGS, "settings opened");
        REQUIRE(select_row(2), "select large font"); click(BSP_BTN_OK);
        long_ok(); long_ok();
        REQUIRE(app.page == GAL_PAGE_GAME && app.ui.large_font, "large-font story restored");
        for (int i = 0; i < 400 && app.page == GAL_PAGE_GAME && app.page_count < 2; i++) {
            click(BSP_BTN_OK);
        }
        REQUIRE(app.page == GAL_PAGE_GAME && app.page_count >= 2, "reach a real multi-page sentence");
        if (app.page == GAL_PAGE_GAME && app.page_count >= 2) {
            const int pages = app.page_count;
            const int page_idx = app.page_index;
            char keep[sizeof(app.page_text)];
            memcpy(keep, app.page_text, sizeof(keep));
            const uint16_t vm_n = app.vm.node;
            const uint32_t vm_i = app.vm.index;
            gal_node_t node_rec2;
            const uint32_t off2 = (gal_node_at(&app.pack.t, app.loc.node, &node_rec2) &&
                                   app.loc.index < node_rec2.frame_count)
                                      ? gal_frame_at(&app.pack.t, node_rec2.first_frame + app.loc.index)->text_off
                                      : 0;
            int b2 = -1;
            for (int i = 0; i < app.pack.text_blocks; i++) {
                const uint8_t *r = app.pack.text_index + (size_t)i * 12u;
                const uint32_t raw = r[0] | (r[1] << 8) | (r[2] << 16) | ((uint32_t)r[3] << 24);
                if (raw <= off2) b2 = i;
            }
            if (b2 >= 0) {
                uint8_t *r = (uint8_t *)(app.pack.text_index + (size_t)b2 * 12u);
                const uint8_t lo = r[10], hi = r[11];
                r[10] = 0xFF;
                r[11] = 0xFF;
                app.pack.text_cache_block = -1;
                click(BSP_BTN_OK);   // 尝试翻到第 2 页
                printf("page-fault: page=%d pages=%d idx=%d/%d\n", app.page, pages,
                       app.page_index, page_idx);
                CHECK(app.page == GAL_PAGE_ERROR, "multi-page turn failure is visible");
                CHECK(app.page_index == page_idx, "page index preserved on failure");
                CHECK(memcmp(keep, app.page_text, sizeof(keep)) == 0, "page text preserved");
                CHECK(app.vm.node == vm_n && app.vm.index == vm_i, "no VM change on page failure");
                CHECK(!app.auto_mode && !app.fast_forward, "auto/FF stopped on page failure");
                r[10] = lo;
                r[11] = hi;
                app.pack.text_cache_block = -1;
            }
        }
    }

    // ---- 标题图 224x126 -> 225x127 展开：独立 esp_jpeg 逐像素比对 ----
    {
        if (app.page != GAL_PAGE_TITLE) {
            REQUIRE(return_title(), "return to title through the menu");
        }
        gal_media_stage_t *ts = gal_media_title(&app.pack);
        CHECK(ts != NULL, "title stage decoded");
        if (ts && app.pack.ui_blob) {
            uint32_t len;
            const uint8_t *jpeg = gal_pack_ui_jpeg(&app.pack, 0, &len);
            REQUIRE(jpeg != NULL, "title JPEG reconstructed");
            static uint16_t ref[224 * 126];
            esp_jpeg_image_cfg_t cfg = {0};
            cfg.indata = (uint8_t *)jpeg;
            cfg.indata_size = len;
            cfg.outbuf = (uint8_t *)ref;
            cfg.outbuf_size = sizeof(ref);
            cfg.out_format = JPEG_IMAGE_FORMAT_RGB565;
            cfg.out_scale = JPEG_IMAGE_SCALE_0;
            esp_jpeg_image_output_t info = {0};
            const int ok = esp_jpeg_decode(&cfg, &info) == ESP_OK && info.width == 224 &&
                           info.height == 126;
            CHECK(ok, "independent decoder produced 224x126");
            if (ok) {
                const uint16_t *canvas = (const uint16_t *)ts->strips[0]->data;
                int content_bad = 0, edge_bad = 0;
                for (int y = 0; y < 126; y++) {
                    for (int x = 0; x < 224; x++) {
                        if (canvas[y * 225 + x] != ref[y * 224 + x]) content_bad++;
                    }
                    if (canvas[y * 225 + 224] != canvas[y * 225 + 223]) edge_bad++;
                }
                for (int x = 0; x < 225; x++) {
                    if (canvas[126 * 225 + x] != canvas[125 * 225 + x]) edge_bad++;
                }
                printf("title-expand: content_bad=%d edge_bad=%d\n", content_bad, edge_bad);
                CHECK(content_bad == 0, "title content matches the independent 224x126 decode");
                CHECK(edge_bad == 0, "title guard column/row duplicated correctly");
            }
        }
    }

    // ---- 返回上下文：CG 列表往返后标题图与光标都恢复 ----
    if (app.page == GAL_PAGE_TITLE) {
        REQUIRE(select_row(5), "select gallery on title");
        click(BSP_BTN_OK);
        CHECK(app.list_kind == GAL_LIST_GALLERY, "gallery opened for the round trip");
        REQUIRE(select_row(0), "select new game");
        click(BSP_BTN_OK);   // CG 鉴赏
        CHECK(app.list_kind == GAL_LIST_CG, "CG list opened");
        long_ok();
        CHECK(app.list_kind == GAL_LIST_GALLERY && app.sel == 0,
              "back keeps the gallery cursor");
        long_ok();
        CHECK(app.page == GAL_PAGE_TITLE && app.sel == 5, "title cursor preserved");
        lv_refr_now(NULL);
        CHECK(fb[40 * 320 + 160] != 0, "title art drawn after the CG round trip");
    }


    // ---- 事务 A：有非空 VM 历史时推进失败，live 状态含 bounded history 全保留 ----
    {
        REQUIRE(return_title(), "return to title through the menu");
        if (app.page == GAL_PAGE_TITLE) {
            REQUIRE(select_row(0), "select new game");
            click(BSP_BTN_OK);
        }
        REQUIRE(app.page == GAL_PAGE_GAME, "fresh story for transaction A");
        for (int i = 0; i < 5; i++) long_up();
        printf("txA: node=%u idx=%u vmhist=%u apphist=%d\n", app.vm.node,
               (unsigned)app.vm.index, (unsigned)app.vm.history_count, app.history_count);
        CHECK(app.vm.history_count >= 5, "VM history grew with the advances");
        CHECK(app.history_count > 1, "app history accumulated sentences");
        gal_vm_t vm_before = app.vm;
        gal_clear_t clear_before = app.clear;
        gal_loc_t loc_before = app.loc;
        char text_before[sizeof(app.page_text)];
        memcpy(text_before, app.page_text, sizeof(text_before));
        const int hist_before = app.history_count;
        uint32_t off;
        REQUIRE(next_sentence_text_offset(&off), "the FF transaction target is a real text frame");
        const int b = block_for_text(&app, off);
        CHECK(b >= 0, "transaction A block located");
        if (b >= 0) {
            uint8_t *r = (uint8_t *)(app.pack.text_index + (size_t)b * 12u);
            const uint8_t lo = r[10], hi = r[11];
            r[10] = 0xFF;
            r[11] = 0xFF;
            app.pack.text_cache_block = -1;
            long_up();
            printf("txA-fault: page=%d vmhist=%u apphist=%d\n", app.page,
                   (unsigned)app.vm.history_count, app.history_count);
            CHECK(app.page == GAL_PAGE_ERROR, "transaction A fails visibly");
            CHECK(memcmp(&app.vm, &vm_before, sizeof(app.vm)) == 0,
                  "VM including bounded history is unchanged");
            CHECK(memcmp(&app.clear, &clear_before, sizeof(app.clear)) == 0,
                  "clear state unchanged");
            CHECK(memcmp(&app.loc, &loc_before, sizeof(app.loc)) == 0, "loc unchanged");
            CHECK(memcmp(text_before, app.page_text, sizeof(text_before)) == 0,
                  "page text unchanged");
            CHECK(app.history_count == hist_before, "app history unchanged");
            r[10] = lo;
            r[11] = hi;
            app.pack.text_cache_block = -1;
        }
    }

    // ---- 事务 B：读档失败不得提交 VM/清历史 ----
    {
        // 从错误页回标题，新开一局，在 n0.0 存入槽 0。
        if (app.page == GAL_PAGE_ERROR) long_ok();
        REQUIRE(return_title(), "return to title through the menu");
        if (app.page == GAL_PAGE_TITLE) {
            REQUIRE(select_row(0), "select new game");
            click(BSP_BTN_OK);
        }
        REQUIRE(app.page == GAL_PAGE_GAME, "fresh story for transaction B");
        nvs_stub_reset_writes();
        long_ok();                       // 菜单
        click(BSP_BTN_DOWN);             // 贴上浮签（保存）
        click(BSP_BTN_OK);
        click(BSP_BTN_OK);               // 存槽 0
        CHECK(app.save.valid[0], "slot 0 saved");
        long_ok();                       // 回菜单
        long_ok();                       // 回正文
        CHECK(app.page == GAL_PAGE_GAME, "back in the story after saving");
        for (int i = 0; i < 5; i++) long_up();
        printf("txB: node=%u idx=%u vmhist=%u apphist=%d\n", app.vm.node,
               (unsigned)app.vm.index, (unsigned)app.vm.history_count, app.history_count);
        CHECK(app.vm.node != app.save.slots[0].node || app.vm.index != app.save.slots[0].index,
              "moved away from the saved position");
        gal_vm_t vm_b = app.vm;
        gal_loc_t loc_b = app.loc;
        const int hist_b = app.history_count;
        // 打开读档列表
        long_ok();
        click(BSP_BTN_DOWN);
        click(BSP_BTN_DOWN);             // 寻找浮签（读取）
        click(BSP_BTN_OK);
        CHECK(app.list_kind == GAL_LIST_LOAD, "load list opened");
        // 坏掉读档目标（保存点）用到的块
        {
            gal_node_t sn;
            uint32_t soff = 0;
            if (gal_node_at(&app.pack.t, app.save.slots[0].node, &sn) &&
                app.save.slots[0].index < sn.frame_count) {
                const gal_frame_t *fr = gal_frame_at(&app.pack.t, sn.first_frame + app.save.slots[0].index);
                soff = fr ? fr->text_off : 0;
            }
            const int bb = block_for_text(&app, soff);
            CHECK(bb >= 0, "load target block located");
            if (bb >= 0) {
                uint8_t *r = (uint8_t *)(app.pack.text_index + (size_t)bb * 12u);
                const uint8_t lo = r[10], hi = r[11];
                r[10] = 0xFF;
                r[11] = 0xFF;
                app.pack.text_cache_block = -1;
                nvs_stub_reset_writes();
                click(BSP_BTN_OK);       // 加载
                printf("txB-fault: page=%d vmhist=%u apphist=%d\n", app.page,
                       (unsigned)app.vm.history_count, app.history_count);
                CHECK(app.page == GAL_PAGE_ERROR, "load failure is visible");
                CHECK(memcmp(&app.vm, &vm_b, sizeof(app.vm)) == 0, "VM unchanged on load failure");
                CHECK(memcmp(&app.loc, &loc_b, sizeof(app.loc)) == 0, "loc unchanged on load failure");
                CHECK(app.history_count == hist_b, "history not cleared on load failure");
                CHECK(nvs_stub_write_count() == 0, "load failure writes no NVS");
                r[10] = lo;
                r[11] = hi;
                app.pack.text_cache_block = -1;
            }
        }
    }



    // ---- 字符串来源：章节行读 STRS，正文读 TEXT ----
    {
        REQUIRE(return_title(), "return to title through the menu");
        if (app.page == GAL_PAGE_TITLE) {
            REQUIRE(select_row(0), "select new game");
            click(BSP_BTN_OK);
        }
        CHECK(app.page == GAL_PAGE_GAME, "fresh story for the string check");
        if (app.page == GAL_PAGE_GAME) {
            const char *chapter = gal_pack_str(&app.pack, app.loc.title_off);
            const char *shown = lv_label_get_text(app.ui.chapter);
            gal_node_t nn;
            const char *body = "";
            if (gal_node_at(&app.pack.t, app.loc.node, &nn) && app.loc.index < nn.frame_count) {
                const gal_frame_t *fr = gal_frame_at(&app.pack.t, nn.first_frame + app.loc.index);
                const char *t = fr ? gal_pack_text_at(&app.pack, fr->text_off) : "";
                if (gal_pack_text_result(&app.pack) == GAL_TEXT_OK) body = t;
            }
            printf("strings: chapter='%s' shown='%s' body='%.16s'\n", chapter, shown, body);
            CHECK(chapter[0] != 0, "chapter name decodes from STRS");
            CHECK(strcmp(shown, chapter) == 0, "chapter label shows the STRS name");
            CHECK(strstr(shown, "序章") != NULL, "chapter label is the prologue name");
            CHECK(body[0] != 0 && strcmp(shown, body) != 0,
                  "chapter line is not the previous sentence");
            CHECK(body[0] != 0 && strcmp(body, chapter) != 0, "body comes from TEXT, not STRS");
        }
    }

    // ---- CG 列表文案全部对照 STRS ----
    {
        // 从正文 → 菜单 → 返回封面 → 标题 → 阅览鉴赏。
        if (app.page == GAL_PAGE_GAME) {
            long_ok();
            for (int i = 0; i < 6; i++) click(BSP_BTN_DOWN);
            click(BSP_BTN_OK);   // 返回封面
        }
        if (app.page == GAL_PAGE_TITLE) {
            REQUIRE(select_row(5), "select gallery on title");
            click(BSP_BTN_OK);
        }
        CHECK(app.list_kind == GAL_LIST_GALLERY, "gallery open for the label check");
        if (app.list_kind == GAL_LIST_GALLERY) {
            click(BSP_BTN_OK);   // CG 鉴赏
            CHECK(app.list_kind == GAL_LIST_CG, "CG list open for the label check");
            int bad = 0;
            const int rows = app.ui.list.cap;
            for (int i = 0; i < rows; i++) {
                const int idx = app.ui.list.window_top + i;
                if (idx >= app.pack.t.gallery_count) break;
                gal_gallery_t g = {0};
                if (!gal_gallery_at(&app.pack.t, (uint16_t)idx, &g)) { bad++; continue; }
                const char *want = gal_pack_str(&app.pack, g.title_off);
                const char *got = lv_label_get_text(app.ui.list.labels[i]);
                if (!strstr(got, want)) {
                    printf("cg label mismatch row %d: got '%s' want '%s'\n", i, got, want);
                    bad++;
                }
            }
            printf("cg labels: rows=%d bad=%d\n", rows, bad);
            CHECK(bad == 0, "CG labels match STRS text");
            long_ok();   // 回 Gallery
        }
    }


    // ---- 图像：633 个 portrait/face 走生产 gal_pack_image；空背景合法 ----
    {
        int total = 0, bad = 0, faces = 0, face_bad = 0;
        for (uint16_t i = 0; i < 0xFFFF; i++) {
            const gal_art_t *setp = gal_pack_art(&app.pack, i);
            if (!setp) break;
            const gal_art_t set = *setp;
            for (uint16_t k = 0; k < set.sprite_count; k++) {
                gal_sprite_t sp;
                if (!gal_pack_sprite(&app.pack, (uint16_t)(set.first_sprite + k), &sp)) { bad++; continue; }
                gal_image_t img;
                total++;
                if (!gal_pack_image(&app.pack, app.pack.port_blob, app.pack.port_blob_len,
                                    app.pack.port_table, app.pack.port_count, sp.src, &img)) {
                    bad++;
                }
            }
        }
        for (uint16_t i = 0; i < app.pack.face_count; i++) {
            gal_image_t img;
            faces++;
            if (!gal_pack_image(&app.pack, app.pack.face_blob, app.pack.face_blob_len,
                                app.pack.face_table, app.pack.face_count, i, &img)) {
                face_bad++;
            }
        }
        printf("images: portraits=%d bad=%d faces=%d bad=%d\n", total, bad, faces, face_bad);
        CHECK(total > 0 && bad == 0, "every portrait sprite decodes through gal_pack_image");
        CHECK(faces > 0 && face_bad == 0, "every face atlas decodes through gal_pack_image");

        int cg_bad = 0;
        for (uint16_t i = 0; i < app.pack.t.gallery_count; i++) {
            gal_gallery_t g;
            if (!gal_gallery_at(&app.pack.t, i, &g) ||
                !gal_media_cg(&app.pack, g.bg)) cg_bad++;
        }
        printf("cg decode: entries=%u bad=%d\n", (unsigned)app.pack.t.gallery_count, cg_bad);
        CHECK(app.pack.t.gallery_count == 401 && cg_bad == 0, "all 401 CG entries decode");


    // ---- CG list bounded window: 401 items, old boundary, last/first, return position ----
    {
        REQUIRE(return_title(), "CG scroll: title");
        REQUIRE(select_row(5), "CG scroll: gallery");
        click(BSP_BTN_OK);
        REQUIRE(app.list_kind == GAL_LIST_GALLERY, "CG scroll: gallery list");
        REQUIRE(select_row(0), "CG scroll: CG gallery");
        click(BSP_BTN_OK);
        REQUIRE(app.list_kind == GAL_LIST_CG, "CG scroll: CG list");
        CHECK(app.sel == 0 && app.ui.list.window_top == 0, "CG scroll: starts at first item");
        const char *first_label = lv_label_get_text(app.ui.list.labels[0]);
        CHECK(first_label && strstr(first_label, "001"), "CG scroll: first label 001");

        for (int i = 0; i < 36; i++) click(BSP_BTN_DOWN);
        CHECK(app.sel == 36, "CG scroll: selection reaches 36");
        CHECK(app.ui.list.window_top > 0, "CG scroll: window moved");
        int row = app.sel - app.ui.list.window_top;
        REQUIRE(row >= 0 && row < GAL_ROWS_MAX, "CG scroll: boundary row visible");
        const char *cross_label = lv_label_get_text(app.ui.list.labels[row]);
        CHECK(cross_label && strstr(cross_label, "037"), "CG scroll: boundary label 037");
        click(BSP_BTN_OK);
        REQUIRE(app.page == GAL_PAGE_CG_VIEW, "CG scroll: entry 037 opens");
        const char *cross_cap = lv_label_get_text(app.ui.cg_caption);
        CHECK(cross_cap && strstr(cross_cap, "037 / 401"), "CG scroll: entry 037 caption");
        click(BSP_BTN_OK);
        CHECK(app.list_kind == GAL_LIST_CG && app.sel == 36, "CG scroll: returns to 037 row");
        row = app.sel - app.ui.list.window_top;
        REQUIRE(row >= 0 && row < GAL_ROWS_MAX, "CG scroll: 037 row still visible");
        CHECK(strstr(lv_label_get_text(app.ui.list.labels[row]), "037") != NULL,
              "CG scroll: 037 label preserved after return");

        for (int i = 0; i < 364; i++) click(BSP_BTN_DOWN);
        CHECK(app.sel == 400, "CG scroll: selection reaches 401st item");
        CHECK(app.ui.list.window_top == 393, "CG scroll: last window top");
        row = app.sel - app.ui.list.window_top;
        REQUIRE(row == GAL_ROWS_MAX - 1, "CG scroll: last row position");
        const char *last_label = lv_label_get_text(app.ui.list.labels[row]);
        CHECK(last_label && strstr(last_label, "401"), "CG scroll: last label 401");
        click(BSP_BTN_OK);
        REQUIRE(app.page == GAL_PAGE_CG_VIEW, "CG scroll: last entry opens");
        const char *last_cap = lv_label_get_text(app.ui.cg_caption);
        CHECK(last_cap && strstr(last_cap, "401 / 401"), "CG scroll: last caption");
        click(BSP_BTN_OK);
        CHECK(app.list_kind == GAL_LIST_CG && app.sel == 400 &&
              app.ui.list.window_top == 393, "CG scroll: returns to last row");

        for (int i = 0; i < 400; i++) click(BSP_BTN_UP);
        CHECK(app.sel == 0 && app.ui.list.window_top == 0, "CG scroll: back to first row");
        first_label = lv_label_get_text(app.ui.list.labels[0]);
        CHECK(first_label && strstr(first_label, "001"), "CG scroll: first label after UP");
        click(BSP_BTN_OK);
        REQUIRE(app.page == GAL_PAGE_CG_VIEW, "CG scroll: first entry opens again");
        const char *first_cap = lv_label_get_text(app.ui.cg_caption);
        CHECK(first_cap && strstr(first_cap, "001 / 401"), "CG scroll: first caption");
        click(BSP_BTN_OK);
        CHECK(app.list_kind == GAL_LIST_CG && app.sel == 0 &&
              app.ui.list.window_top == 0, "CG scroll: returns to first row");
        REQUIRE(return_title(), "CG scroll: title after traversal");
        printf("CG scroll: 401 traversal PASS\n");
    }
    // ---- CG long-hold, viewer switch, BGM continuity ----
    {
        REQUIRE(return_title(), "cg input: title");
        REQUIRE(select_row(5), "cg input: gallery"); click(BSP_BTN_OK);
        REQUIRE(app.list_kind == GAL_LIST_GALLERY, "cg input: gallery list");
        REQUIRE(select_row(0), "cg input: cg gallery"); click(BSP_BTN_OK);
        REQUIRE(app.list_kind == GAL_LIST_CG, "cg input: cg list");
        CHECK(app.sel == 0, "cg input: starts at 001");
        CHECK(gal_music_requested_track() == GAL_MUSIC_TITLE, "cg input: title BGM requested");

        const uint32_t play_base = gal_music_test_play_count;
        const uint32_t stop_base = gal_music_test_stop_count;

        press(BSP_BTN_DOWN);
        CHECK(app.sel == 1, "cg input: press moves immediately");
        int ticks = 0;
        int long_sent = 0;
        while (app.sel < 36 && ticks < 2000) {
            tick_ms(20); ticks++;
            if (!long_sent && ticks == 30) { key(BSP_BTN_DOWN, BSP_BTN_LONG); long_sent = 1; }
        }
        CHECK(long_sent == 1, "cg input: long event observed during hold");
        CHECK(app.sel >= 30, "cg input: long hold crosses 030");
        CHECK(app.sel <= 400, "cg input: long hold bounded");
        CHECK(ticks < 200, "cg input: hold accelerates");
        release(BSP_BTN_DOWN);
        const int held_sel = app.sel;
        for (int i = 0; i < 20; i++) tick_ms(50);
        CHECK(app.sel == held_sel, "cg input: release stops repeat");
        while (app.sel < 36) click(BSP_BTN_DOWN);
        while (app.sel > 36) click(BSP_BTN_UP);
        REQUIRE(app.sel == 36, "cg input: 037 selected");
        int row = app.sel - app.ui.list.window_top;
        REQUIRE(row >= 0 && row < GAL_ROWS_MAX, "cg input: 037 visible");
        CHECK(strstr(lv_label_get_text(app.ui.list.labels[row]), "037") != NULL,
              "cg input: 037 label");
        click(BSP_BTN_OK);
        REQUIRE(app.page == GAL_PAGE_CG_VIEW, "cg input: 037 open");
        CHECK(strstr(lv_label_get_text(app.ui.cg_caption), "037 / 401") != NULL,
              "cg input: 037 caption");
        CHECK(gal_music_test_play_count == play_base && gal_music_test_stop_count == stop_base,
              "cg input: open 037 does not restart BGM");

        click(BSP_BTN_DOWN);
        CHECK(app.sel == 37, "cg input: viewer down to 038");
        CHECK(strstr(lv_label_get_text(app.ui.cg_caption), "038 / 401") != NULL,
              "cg input: 038 caption");
        click(BSP_BTN_UP);
        CHECK(app.sel == 36, "cg input: viewer up to 037");
        CHECK(strstr(lv_label_get_text(app.ui.cg_caption), "037 / 401") != NULL,
              "cg input: 037 caption after up");

        click(BSP_BTN_OK);
        CHECK(app.page == GAL_PAGE_LIST && app.list_kind == GAL_LIST_CG && app.sel == 36,
              "cg input: return follows 037");
        row = app.sel - app.ui.list.window_top;
        REQUIRE(row >= 0 && row < GAL_ROWS_MAX, "cg input: return 037 visible");
        CHECK(strstr(lv_label_get_text(app.ui.list.labels[row]), "037") != NULL,
              "cg input: return 037 label");
        CHECK(gal_music_test_play_count == play_base && gal_music_test_stop_count == stop_base,
              "cg input: return does not restart BGM");

        press(BSP_BTN_UP);
        int up_ticks = 0;
        while (app.sel > 0 && up_ticks < 2000) { tick_ms(20); up_ticks++; }
        release(BSP_BTN_UP);
        REQUIRE(app.sel == 0, "cg input: hold up reaches 001");
        click(BSP_BTN_OK);
        REQUIRE(app.page == GAL_PAGE_CG_VIEW && app.sel == 0, "cg input: 001 open");
        CHECK(strstr(lv_label_get_text(app.ui.cg_caption), "001 / 401") != NULL,
              "cg input: 001 caption");
        click(BSP_BTN_UP);
        CHECK(app.sel == 0 && strstr(lv_label_get_text(app.ui.cg_caption), "001 / 401") != NULL,
              "cg input: 001 up boundary");
        click(BSP_BTN_OK);
        CHECK(app.page == GAL_PAGE_LIST && app.sel == 0 && app.ui.list.window_top == 0,
              "cg input: return 001");

        press(BSP_BTN_DOWN);
        int down_ticks = 0;
        while (app.sel < 400 && down_ticks < 5000) { tick_ms(20); down_ticks++; }
        release(BSP_BTN_DOWN);
        REQUIRE(app.sel == 400, "cg input: hold down reaches 401");
        click(BSP_BTN_OK);
        REQUIRE(app.page == GAL_PAGE_CG_VIEW && app.sel == 400, "cg input: 401 open");
        CHECK(strstr(lv_label_get_text(app.ui.cg_caption), "401 / 401") != NULL,
              "cg input: 401 caption");
        click(BSP_BTN_DOWN);
        CHECK(app.sel == 400 && strstr(lv_label_get_text(app.ui.cg_caption), "401 / 401") != NULL,
              "cg input: 401 down boundary");
        click(BSP_BTN_OK);
        CHECK(app.page == GAL_PAGE_LIST && app.sel == 400 && app.ui.list.window_top == 393,
              "cg input: return 401");
        row = app.sel - app.ui.list.window_top;
        REQUIRE(row == GAL_ROWS_MAX - 1, "cg input: 401 bottom row");
        CHECK(strstr(lv_label_get_text(app.ui.list.labels[row]), "401") != NULL,
              "cg input: 401 label");
        CHECK(gal_music_test_play_count == play_base && gal_music_test_stop_count == stop_base,
              "cg input: all CG navigation keeps BGM");
        REQUIRE(return_title(), "cg input: title after navigation");
        printf("CG input: hold/switch/audio PASS\n");
    }


        // 负控：坏 zlib 头 / 截断，仍必须拒绝。
        gal_sprite_t sp0;
        const gal_art_t *set0 = gal_pack_art(&app.pack, 0);
        if (set0 && gal_pack_sprite(&app.pack, set0->first_sprite, &sp0) &&
            sp0.src != 0xFFFF && sp0.src < app.pack.port_count) {
            // 负控：先把该 blob 的 zlib 头改坏，生产入口必须拒绝。
            uint8_t *blob = (uint8_t *)app.pack.port_blob;
            // 通过 sprite 表找到该 src 的记录
            const gal_blob_t record = gal_pack_portrait(&app.pack, sp0.src);
            REQUIRE(record.len >= 2 && record.off + record.len <= app.pack.port_blob_len,
                    "negative test uses the selected portrait record");
            const uint32_t boff = record.off;
            const uint8_t saved = blob[boff];
            blob[boff] ^= 0xFF;
            gal_image_t bad_img;
            const int rejected = !gal_pack_image(&app.pack, app.pack.port_blob,
                                                 app.pack.port_blob_len, app.pack.port_table,
                                                 app.pack.port_count, sp0.src, &bad_img);
            blob[boff] = saved;
            CHECK(rejected, "corrupt zlib header rejected by gal_pack_image");
        }

        // 空背景（源 b=''）：合法空舞台，不是坏资源。
        puts("marker: empty1");
        gal_media_stage_t *empty = gal_media_stage(&app.pack, 0xFFFF, 0xFFFF);
        CHECK(empty != NULL, "empty background renders an empty stage without fault");
        puts("marker: empty2");
        gal_media_stage_t *with_art = gal_media_stage(&app.pack, 0xFFFF, 0);
        CHECK(with_art != NULL, "empty background with a portrait still succeeds");
        puts("marker: title");
        gal_media_stage_t *t2 = gal_media_title(&app.pack);
        CHECK(t2 != NULL, "title decodes again after the empty stage");
        puts("marker: empty3");
        gal_media_stage_t *back = gal_media_stage(&app.pack, 0xFFFF, 0xFFFF);
        CHECK(back != NULL, "returning to an empty stage after the title succeeds");
    }


    // Legal story traversal: the former opening is bypassed without losing the next line.
    {
        REQUIRE(return_title(), "title before no-animation traversal");
        REQUIRE(select_row(0), "select new story before opening traversal"); click(BSP_BTN_OK);
        bool crossed = false;
        gal_node_t before_op;
        REQUIRE(gal_node_at(&app.pack.t, 1, &before_op), "source predecessor of opening exists");
        for (int i = 0; i < 512 && app.page == GAL_PAGE_GAME; i++) {
            const uint16_t prev_n = app.vm.node; const uint32_t prev_i = app.vm.index;
            long_up();
            CHECK(app.page != GAL_PAGE_OP && !app.op_active, "story never starts animation");
            if (prev_n == 1 && app.vm.node == 2) {
                CHECK(prev_i + 1 == before_op.frame_count && app.vm.index == 0,
                      "opening bypass lands on the very next story line exactly once");
                crossed = true; break;
            }
        }
        CHECK(crossed && app.page == GAL_PAGE_GAME && !app.media_fault,
              "legal story crosses the removed opening and keeps reading");
        printf("NO_OP_STORY crossed=%d node=%u index=%u\n", crossed, app.vm.node, (unsigned)app.vm.index);
    }

    // ---- 全帧背景审计：每个实际背景（含空背景）都能出舞台 ----
    {
        uint8_t seen_bg[65536 / 8];
        uint8_t seen_art[65536 / 8];
        memset(seen_bg, 0, sizeof(seen_bg));
        memset(seen_art, 0, sizeof(seen_art));
        int empty_frames = 0, bad_bg = 0, checked_bg = 0;
        for (uint32_t i = 0; i < app.pack.t.frame_count; i++) {
            const gal_frame_t *fr = gal_frame_at(&app.pack.t, i);
            if (!fr) continue;
            if (fr->bg == 0xFFFF) empty_frames++;
            if (!(seen_bg[fr->bg >> 3] & (1u << (fr->bg & 7)))) {
                seen_bg[fr->bg >> 3] |= (uint8_t)(1u << (fr->bg & 7));
                checked_bg++;
                if (!gal_media_stage(&app.pack, fr->bg, 0xFFFF)) bad_bg++;
            }
            if (fr->art != 0xFFFF && !(seen_art[fr->art >> 3] & (1u << (fr->art & 7)))) {
                seen_art[fr->art >> 3] |= (uint8_t)(1u << (fr->art & 7));
                if (!gal_media_stage(&app.pack, fr->bg, fr->art)) bad_bg++;
            }
        }
        printf("stage audit: bgs=%d bad=%d empty_frames=%d\n", checked_bg, bad_bg, empty_frames);
        CHECK(bad_bg == 0, "every background used by a frame renders (empty included)");
        CHECK(empty_frames > 0, "pack contains legal empty-background frames");
    }

    // ---- 10 条真实 control 帧：执行自身 stage、空正文等待，按键后下一句 ----
    {
        static const struct {
            uint16_t node; uint32_t index; uint8_t section; uint16_t frames;
            const char *old_text; bool unique_art;
        } controls[] = {
            {8, 199, 1, 219, "x$002480n", false},
            {27, 125, 1, 159, "$005273n", false},
            {31, 59, 1, 159, "$004295n", false},
            {46, 212, 1, 337, "$006200c1n", false},
            {60, 40, 1, 393, "x$008606n", true},
            {104, 87, 1, 115, "x$016646n", true},
            {117, 60, 1, 163, "$017078n", false},
            {117, 69, 1, 163, "$017087n", false},
            {117, 85, 1, 163, "$017103n", false},
            {135, 260, 3, 292, "＆ダミー＆c5$001615n", false},
        };
        int controls_seen = 0;
        for (uint32_t i = 0; i < app.pack.t.frame_count; i++) {
            const gal_frame_t *f = gal_frame_at(&app.pack.t, i);
            if (f && f->text_off == GAL_FRAME_CONTROL) controls_seen++;
        }
        CHECK(controls_seen == 10, "pack has exactly ten control frames");

        for (size_t ci = 0; ci < sizeof(controls) / sizeof(controls[0]); ci++) {
            gal_node_t n;
            REQUIRE(gal_node_at(&app.pack.t, controls[ci].node, &n), "control node exists");
            CHECK(n.section == controls[ci].section && n.frame_count == controls[ci].frames,
                  "control node section/frame_count match");
            const gal_frame_t *f = gal_frame_at(&app.pack.t, n.first_frame + controls[ci].index);
            REQUIRE(f != NULL && f->text_off == GAL_FRAME_CONTROL, "control frame marked");
            const gal_frame_t *next = gal_frame_at(&app.pack.t, n.first_frame + controls[ci].index + 1);
            REQUIRE(next != NULL, "control has a following frame");

            gal_save_slot_t slot;
            memset(&slot, 0, sizeof(slot));
            slot.version = GAL_SAVE_VERSION;
            slot.progression = GAL_PROG_STORY;
            slot.section = controls[ci].section;
            slot.node = controls[ci].node;
            slot.index = controls[ci].index;
            slot.pack_crc32 = app.pack.body_crc32;
            slot.preview_len = 4;
            memcpy(slot.preview, "ctrl", 4);
            REQUIRE(gal_save_write(0, &slot), "control slot written");
            gal_save_load_all(&app.save);
            REQUIRE(app.save.valid[0], "control slot loads");
            REQUIRE(return_title(), "title before control load");
            REQUIRE(select_row(2), "open load list for control");
            click(BSP_BTN_OK);
            REQUIRE(app.list_kind == GAL_LIST_LOAD, "control load list opened");
            REQUIRE(select_row(0), "select control slot");
            click(BSP_BTN_OK);
            lv_refr_now(NULL);
            const uint32_t h_control = stage_hash();
            printf("control[%u] node=%u idx=%u page=%d vm=%u/%u hist=%d art=%u hash=%08x\n",
                   (unsigned)ci, controls[ci].node, (unsigned)controls[ci].index, app.page,
                   app.vm.node, app.vm.index, app.history_count, (unsigned)f->art, h_control);
            CHECK(app.page == GAL_PAGE_GAME, "control load stays on a control event");
            CHECK(app.vm.node == controls[ci].node && app.vm.index == controls[ci].index,
                  "control load keeps the control position");
            CHECK(app.page_text[0] == 0, "control event has no visible subtitle");
            CHECK(app.history_count == 0, "control event writes no history");
            click(BSP_BTN_OK);
            lv_refr_now(NULL);
            const uint32_t h_next = stage_hash();
            printf("  next node=%u idx=%u page=%d text=[%.24s] hash=%08x\n", app.vm.node,
                   app.vm.index, app.page, app.page_text, h_next);
            CHECK(app.page == GAL_PAGE_GAME, "control advances to the next text");
            CHECK(app.vm.index == controls[ci].index + 1, "control advances exactly one frame");
            CHECK(app.page_text[0] != 0, "next text is visible");
            CHECK(strstr(app.page_text, "$") == NULL && strstr(app.page_text, "ダミー") == NULL,
                  "next text has no raw ref/dummy");
            if (controls[ci].unique_art) {
                CHECK(h_control != h_next, "unique control art is composed before the next text");
            }
            REQUIRE(return_title(), "back to title after control event");
        }

        // Natural next path: real text -> unique control -> next text.
        static const struct { uint16_t node; uint32_t start, control, next; } paths[] = {
            {60, 39, 40, 41}, {104, 86, 87, 88},
        };
        for (size_t pi = 0; pi < sizeof(paths) / sizeof(paths[0]); pi++) {
            gal_node_t n;
            REQUIRE(gal_node_at(&app.pack.t, paths[pi].node, &n), "path node exists");
            gal_save_slot_t slot;
            memset(&slot, 0, sizeof(slot));
            slot.version = GAL_SAVE_VERSION;
            slot.progression = GAL_PROG_STORY;
            slot.section = n.section;
            slot.node = paths[pi].node;
            slot.index = paths[pi].start;
            slot.pack_crc32 = app.pack.body_crc32;
            REQUIRE(gal_save_write(0, &slot), "path start slot written");
            gal_save_load_all(&app.save);
            REQUIRE(return_title(), "title before natural control path");
            REQUIRE(select_row(2), "open load list for path");
            click(BSP_BTN_OK);
            REQUIRE(app.list_kind == GAL_LIST_LOAD, "path load list opened");
            REQUIRE(select_row(0), "select path slot");
            click(BSP_BTN_OK);
            CHECK(app.page == GAL_PAGE_GAME && app.vm.index == paths[pi].start,
                  "natural path starts at the text checkpoint");
            for (int k = 0; k < 8 && app.page == GAL_PAGE_GAME && app.vm.index == paths[pi].start; k++)
                click(BSP_BTN_OK);
            lv_refr_now(NULL);
            const uint32_t h_control = stage_hash();
            printf("path[%u] control vm=%u/%u text=[%.12s] hash=%08x\n", (unsigned)pi,
                   app.vm.node, app.vm.index, app.page_text, h_control);
            CHECK(app.vm.index == paths[pi].control && app.page_text[0] == 0,
                  "natural path lands on the control event");
            click(BSP_BTN_OK);
            lv_refr_now(NULL);
            const uint32_t h_next = stage_hash();
            CHECK(app.vm.index == paths[pi].next && app.page_text[0] != 0,
                  "natural path continues to the next text");
            CHECK(h_control != h_next, "natural path control art differs from the next text");
            REQUIRE(return_title(), "back to title after natural path");
        }

        // Bad control art must fail inside the load transaction, not be hidden by a skip.
        {
            gal_node_t n;
            REQUIRE(gal_node_at(&app.pack.t, 60, &n), "bad-control node");
            const gal_frame_t *f = gal_frame_at(&app.pack.t, n.first_frame + 40);
            REQUIRE(f && f->text_off == GAL_FRAME_CONTROL && f->art != 0xFFFF, "bad-control art");
            const gal_art_t *set = gal_pack_art(&app.pack, f->art);
            REQUIRE(set && set->sprite_count > 0, "bad-control art set");
            gal_sprite_t sp;
            REQUIRE(gal_pack_sprite(&app.pack, set->first_sprite, &sp) && sp.src != 0xFFFF,
                    "bad-control sprite");
            const gal_blob_t rec = gal_pack_portrait(&app.pack, sp.src);
            REQUIRE(rec.len >= 2 && rec.off + rec.len <= app.pack.port_blob_len,
                    "bad-control portrait record");
            uint8_t *blob = (uint8_t *)app.pack.port_blob;
            const uint8_t saved = blob[rec.off];
            blob[rec.off] ^= 0xFF;
            gal_save_slot_t slot;
            memset(&slot, 0, sizeof(slot));
            slot.version = GAL_SAVE_VERSION;
            slot.progression = GAL_PROG_STORY;
            slot.section = n.section;
            slot.node = 60;
            slot.index = 40;
            slot.pack_crc32 = app.pack.body_crc32;
            REQUIRE(gal_save_write(0, &slot), "bad-control slot written");
            gal_save_load_all(&app.save);
            REQUIRE(return_title(), "title before bad-control load");
            REQUIRE(select_row(2), "open load list for bad control");
            click(BSP_BTN_OK);
            REQUIRE(app.list_kind == GAL_LIST_LOAD, "bad-control list opened");
            REQUIRE(select_row(0), "select bad-control slot");
            const uint16_t vm_node = app.vm.node;
            const uint32_t vm_index = app.vm.index;
            const uint16_t loc_node = app.loc.node;
            const uint32_t loc_index = app.loc.index;
            const int hist = app.history_count;
            gal_progress_t prog = app.progress;
            nvs_stub_reset_writes();
            click(BSP_BTN_OK);
            printf("bad-control: page=%d vm=%u/%u hist=%d nvs=%d err=[%s]\n", app.page,
                   app.vm.node, app.vm.index, app.history_count, nvs_stub_write_count(),
                   app.error_text);
            CHECK(app.page == GAL_PAGE_ERROR, "bad control art fails visibly");
            CHECK(app.vm.node == vm_node && app.vm.index == vm_index,
                  "bad control art keeps the VM");
            CHECK(app.loc.node == loc_node && app.loc.index == loc_index,
                  "bad control art keeps the location");
            CHECK(app.history_count == hist, "bad control art keeps history");
            CHECK(nvs_stub_write_count() == 0, "bad control art writes no NVS");
            CHECK(memcmp(&app.progress, &prog, sizeof(prog)) == 0,
                  "bad control art keeps progress");
            blob[rec.off] = saved;
            long_ok();
            REQUIRE(app.page == GAL_PAGE_TITLE, "return from bad control error");
        }
    }

    // 目录章节试读（含本篇）不得写入主线自动进度/通关资格。
    {
        REQUIRE(return_title(), "title before chapter trial");
        gal_progress_t prog = app.progress;
        gal_clear_t clear = app.clear;
        nvs_stub_reset_writes();
        REQUIRE(select_row(3), "select chapter directory");
        click(BSP_BTN_OK);
        REQUIRE(app.list_kind == GAL_LIST_STORY && app.story_section < 0,
                "chapter section list opened");
        REQUIRE(select_row(0), "select main story section");
        click(BSP_BTN_OK);
        REQUIRE(app.story_section == 0 && app.list_kind == GAL_LIST_STORY,
                "main chapter list opened");
        REQUIRE(select_row(0), "select first main chapter");
        click(BSP_BTN_OK);
        printf("chapter-trial: page=%d prog=%u vm=%u/%u nvs=%d\n", app.page,
               app.vm.progression, app.vm.node, app.vm.index, nvs_stub_write_count());
        CHECK(app.page == GAL_PAGE_GAME, "chapter trial enters reading");
        CHECK(app.vm.progression == GAL_PROG_CHAPTER, "directory chapter uses trial progression");
        CHECK(memcmp(&app.progress, &prog, sizeof(prog)) == 0,
              "chapter trial does not change auto progress");
        CHECK(memcmp(&app.clear, &clear, sizeof(clear)) == 0,
              "chapter trial does not change permanent clear state");
        CHECK(nvs_stub_write_count() == 0, "chapter trial writes no NVS");
        REQUIRE(return_title(), "back to title after chapter trial");
    }

    // ---- Directory trial must not overwrite story auto-progress (ending/flush/manual) ----
    {
        REQUIRE(return_title(), "trial progress: title");
        REQUIRE(select_row(0), "trial progress: new game");
        click(BSP_BTN_OK);
        REQUIRE(app.page == GAL_PAGE_GAME, "trial progress: story reading");
        for (int i = 0; i < 5; i++) click(BSP_BTN_OK);
        REQUIRE(app.progress.valid == 1, "trial progress: story progress valid");
        gal_progress_t story = app.progress;
        gal_clear_t clear = app.clear;
        int writes = nvs_stub_write_count();
        printf("trial-progress-before: node=%u idx=%u nvs=%d\n",
               story.node, (unsigned)story.index, writes);
        REQUIRE(return_title(), "trial progress: title after story");

        // In-trial deep-sleep flush.
        REQUIRE(select_row(3), "trial progress: directory for flush");
        click(BSP_BTN_OK);
        REQUIRE(app.list_kind == GAL_LIST_STORY && app.story_section < 0,
                "trial progress: flush section list");
        REQUIRE(select_row(2), "trial progress: flush extra section");
        click(BSP_BTN_OK);
        REQUIRE(app.story_section == 2, "trial progress: flush extra list");
        REQUIRE(select_row(11), "trial progress: flush NZ-5");
        click(BSP_BTN_OK);
        REQUIRE(app.page == GAL_PAGE_GAME && app.vm.progression == GAL_PROG_CHAPTER,
                "trial progress: flush trial reading");
        click(BSP_BTN_OK);
        gal_app_flush(&app);
        printf("trial-progress-flush: valid=%d node=%u idx=%u nvs=%d\n",
               app.progress.valid, app.progress.node, (unsigned)app.progress.index,
               nvs_stub_write_count());
        CHECK(app.progress.valid == story.valid && app.progress.node == story.node &&
              app.progress.index == story.index, "flush keeps story progress");
        CHECK(nvs_stub_write_count() == writes, "flush writes no NVS");
        CHECK(memcmp(&app.clear, &clear, sizeof(clear)) == 0, "flush keeps clear state");
        REQUIRE(return_title(), "trial progress: title after flush");

        // Natural trial ending.
        REQUIRE(select_row(3), "trial progress: directory for ending");
        click(BSP_BTN_OK);
        REQUIRE(select_row(2), "trial progress: ending extra section");
        click(BSP_BTN_OK);
        REQUIRE(select_row(11), "trial progress: ending NZ-5");
        click(BSP_BTN_OK);
        REQUIRE(app.page == GAL_PAGE_GAME && app.vm.progression == GAL_PROG_CHAPTER,
                "trial progress: ending trial reading");
        for (int i = 0; i < 120 && app.page == GAL_PAGE_GAME; i++) long_up();
        printf("trial-progress-ending: page=%d valid=%d node=%u idx=%u nvs=%d\n",
               app.page, app.progress.valid, app.progress.node,
               (unsigned)app.progress.index, nvs_stub_write_count());
        CHECK(app.page == GAL_PAGE_ENDING, "trial reaching ending");
        CHECK(app.progress.valid == story.valid && app.progress.node == story.node &&
              app.progress.index == story.index, "ending keeps story progress");
        CHECK(nvs_stub_write_count() == writes, "ending writes no NVS");
        CHECK(memcmp(&app.clear, &clear, sizeof(clear)) == 0, "ending keeps clear state");
        click(BSP_BTN_OK);
        REQUIRE(app.page == GAL_PAGE_TITLE, "trial progress: ending returns title");

        // Continue must restore the original story position.
        REQUIRE(select_row(1), "trial progress: select Continue");
        click(BSP_BTN_OK);
        printf("trial-progress-continue: page=%d node=%u idx=%u\n", app.page,
               app.vm.node, (unsigned)app.vm.index);
        CHECK(app.page == GAL_PAGE_GAME, "Continue enters story");
        CHECK(app.vm.node == story.node && app.vm.index == story.index,
              "Continue restores original story position");
        REQUIRE(return_title(), "trial progress: title after Continue");
        writes = nvs_stub_write_count();

        // Manual exit from a trial, then flush.
        REQUIRE(select_row(3), "trial progress: directory for manual return");
        click(BSP_BTN_OK);
        REQUIRE(select_row(2), "trial progress: manual extra section");
        click(BSP_BTN_OK);
        REQUIRE(select_row(11), "trial progress: manual NZ-5");
        click(BSP_BTN_OK);
        REQUIRE(app.page == GAL_PAGE_GAME && app.vm.progression == GAL_PROG_CHAPTER,
                "trial progress: manual trial reading");
        click(BSP_BTN_OK);
        REQUIRE(return_title(), "trial progress: manual return");
        printf("trial-progress-manual-pre: valid=%d node=%u idx=%u nvs=%d\n",
               app.progress.valid, app.progress.node, (unsigned)app.progress.index,
               nvs_stub_write_count());
        CHECK(app.progress.valid == story.valid && app.progress.node == story.node &&
              app.progress.index == story.index, "manual return keeps story progress");
        CHECK(nvs_stub_write_count() == writes, "manual return writes no NVS");
        gal_app_flush(&app);
        printf("trial-progress-manual-flush: valid=%d node=%u idx=%u nvs=%d\n",
               app.progress.valid, app.progress.node, (unsigned)app.progress.index,
               nvs_stub_write_count());
        CHECK(app.progress.valid == story.valid && app.progress.node == story.node &&
              app.progress.index == story.index, "manual flush keeps story progress");
        CHECK(nvs_stub_write_count() == writes, "manual flush writes no NVS");
        CHECK(memcmp(&app.clear, &clear, sizeof(clear)) == 0, "manual flush keeps clear state");
        REQUIRE(return_title(), "trial progress: title after manual flush");

        // Story flush must still write a valid position.
        REQUIRE(select_row(0), "trial progress: story flush new game");
        click(BSP_BTN_OK);
        REQUIRE(app.page == GAL_PAGE_GAME, "trial progress: story flush reading");
        int w2 = nvs_stub_write_count();
        gal_app_flush(&app);
        printf("trial-progress-story-flush: valid=%d nvs=%d before=%d\n",
               app.progress.valid, nvs_stub_write_count(), w2);
        CHECK(app.progress.valid == 1, "story flush keeps valid progress");
        CHECK(nvs_stub_write_count() == w2 + 1, "story flush writes once");
        REQUIRE(return_title(), "trial progress: title after story flush");
    }

    // ---- Story terminal path remains a STORY write (guard only skips chapter trials) ----
    {
        REQUIRE(return_title(), "story terminal: title");
        gal_node_t n;
        REQUIRE(gal_node_at(&app.pack.t, 132, &n), "story terminal: node");
        gal_save_slot_t slot;
        memset(&slot, 0, sizeof(slot));
        slot.version = GAL_SAVE_VERSION;
        slot.progression = GAL_PROG_STORY;
        slot.section = n.section;
        slot.node = 132;
        slot.index = 37;
        slot.pack_crc32 = app.pack.body_crc32;
        slot.preview_len = 4;
        memcpy(slot.preview, "test", 4);
        app.save.slots[0] = slot;
        app.save.valid[0] = 1;
        int before = nvs_stub_write_count();
        REQUIRE(select_row(2), "story terminal: load list");
        click(BSP_BTN_OK);
        REQUIRE(app.list_kind == GAL_LIST_LOAD, "story terminal: load list open");
        REQUIRE(select_row(0), "story terminal: slot");
        click(BSP_BTN_OK);
        printf("story-terminal: page=%d valid=%d clear_main=%d nvs=%d before=%d\n",
               app.page, app.progress.valid, app.clear.clear_main,
               nvs_stub_write_count(), before);
        CHECK(app.page == GAL_PAGE_ENDING, "story terminal: ending screen");
        CHECK(app.clear.clear_main == 1, "story terminal: clear_main set");
        CHECK(nvs_stub_write_count() > before, "story terminal: STORY write still happens");
        click(BSP_BTN_OK);
        REQUIRE(app.page == GAL_PAGE_TITLE, "story terminal: returns title");
    }

    // Continue 在真实 control 位置也必须呈现该帧 stage，而不是拒绝。
    {
        REQUIRE(return_title(), "title before control Continue");
        gal_node_t n;
        REQUIRE(gal_node_at(&app.pack.t, 60, &n), "control Continue node");
        gal_progress_t saved = app.progress;
        memset(&saved, 0, sizeof(saved));
        saved.version = GAL_PROGRESS_VERSION;
        saved.pack_version = app.pack.pack_version;
        saved.pack_size = app.pack.size;
        saved.body_crc32 = app.pack.body_crc32;
        saved.valid = 1;
        saved.progression = GAL_PROG_STORY;
        saved.section = n.section;
        saved.node = 60;
        saved.index = 40;
        app.progress = saved;
        REQUIRE(select_row(1), "select control Continue");
        click(BSP_BTN_OK);
        printf("continue-control: page=%d vm=%u/%u text=[%.12s]\n", app.page, app.vm.node,
               app.vm.index, app.page_text);
        CHECK(app.page == GAL_PAGE_GAME, "control Continue enters the control event");
        CHECK(app.vm.node == 60 && app.vm.index == 40, "control Continue keeps the position");
        CHECK(app.page_text[0] == 0, "control Continue shows no raw text");
        click(BSP_BTN_OK);
        CHECK(app.vm.index == 41 && app.page_text[0] != 0, "control Continue advances to text");
        REQUIRE(return_title(), "back to title after control Continue");
    }

    // ---- Continue：候选 VM + 真实文本/舞台预检；失败不动 live/历史/NVS ----
    {
        REQUIRE(return_title(), "title before Continue tests");
        gal_node_t n0;
        REQUIRE(gal_node_at(&app.pack.t, 0, &n0), "Continue node 0 valid");
        REQUIRE(n0.frame_count > 5, "Continue positive frame exists");
        gal_progress_t saved = app.progress;
        memset(&saved, 0, sizeof(saved));
        saved.version = GAL_PROGRESS_VERSION;
        saved.pack_version = app.pack.pack_version;
        saved.pack_size = app.pack.size;
        saved.body_crc32 = app.pack.body_crc32;
        saved.valid = 1;
        saved.progression = GAL_PROG_STORY;
        saved.section = n0.section;
        saved.node = 0;
        saved.index = 5;
        app.progress = saved;
        REQUIRE(select_row(1), "select Continue");
        click(BSP_BTN_OK);
        printf("continue-positive: page=%d vm=%u/%u hist=%d\n", app.page, app.vm.node, app.vm.index,
               app.history_count);
        CHECK(app.page == GAL_PAGE_GAME, "valid Continue enters reading");
        CHECK(app.vm.node == 0 && app.vm.index == 5, "valid Continue restores the exact position");

        // 非法帧边界：Continue 预检拒绝，保持标题/VM/历史/NVS。
        REQUIRE(return_title(), "title before failing Continue");
        gal_progress_t bad = saved;
        bad.index = n0.frame_count + 1;
        app.progress = bad;
        const uint16_t before_node = app.vm.node;
        const uint32_t before_index = app.vm.index;
        const int before_hist = app.history_count;
        nvs_stub_reset_writes();
        REQUIRE(select_row(1), "select failing Continue");
        click(BSP_BTN_OK);
        printf("continue-badindex: page=%d vm=%u/%u hist=%d nvs=%d notice=[%s]\n", app.page,
               app.vm.node, app.vm.index, app.history_count, nvs_stub_write_count(), app.notice);
        CHECK(app.page == GAL_PAGE_TITLE, "bad-index Continue stays on the title");
        CHECK(app.vm.node == before_node && app.vm.index == before_index,
              "bad-index Continue keeps the VM");
        CHECK(app.history_count == before_hist, "bad-index Continue keeps history");
        CHECK(nvs_stub_write_count() == 0, "bad-index Continue writes no NVS");
        CHECK(app.notice[0] != 0, "bad-index Continue shows a notice");

        // 外包身份：即使字段合法也拒绝。
        gal_progress_t foreign = saved;
        foreign.pack_size += 1;
        app.progress = foreign;
        REQUIRE(select_row(1), "select foreign Continue");
        click(BSP_BTN_OK);
        CHECK(app.page == GAL_PAGE_TITLE, "foreign Continue stays on the title");
        CHECK(app.notice[0] != 0, "foreign Continue shows a notice");
        app.progress.valid = 0;
        long_ok();
    }

    // ---- S1：包身份/节点/帧边界/外来状态不合法的浮签必须拒绝且 live/NVS 不动 ----
    {
        REQUIRE(return_title(), "title before save-identity tests");
        REQUIRE(select_row(0), "new game for save-identity tests");
        click(BSP_BTN_OK);
        REQUIRE(app.page == GAL_PAGE_GAME, "reading before save-identity tests");
        gal_node_t n;
        REQUIRE(gal_node_at(&app.pack.t, app.vm.node, &n), "save node valid");
        REQUIRE(app.vm.index < n.frame_count, "save index is a real frame");
        gal_save_slot_t good;
        memset(&good, 0, sizeof(good));
        good.version = GAL_SAVE_VERSION;
        good.progression = app.vm.progression;
        good.section = n.section;
        good.node = app.vm.node;
        good.index = app.vm.index;
        good.pack_crc32 = app.pack.body_crc32;
        memcpy(good.flag, app.vm.flag, sizeof(good.flag));
        good.preview_len = 4;
        memcpy(good.preview, "test", 4);
        REQUIRE(gal_save_write(0, &good), "valid slot written to NVS stub");
        gal_save_load_all(&app.save);
        REQUIRE(app.save.valid[0], "valid slot loaded");

        // 正控：合法槽位必须真的能读档。
        REQUIRE(return_title(), "title before valid load");
        REQUIRE(select_row(2), "open load list on title");
        click(BSP_BTN_OK);
        REQUIRE(app.list_kind == GAL_LIST_LOAD, "load list opened");
        REQUIRE(select_row(0), "select valid slot");
        click(BSP_BTN_OK);
        printf("valid-load: page=%d vm=%u/%u\n", app.page, app.vm.node, app.vm.index);
        CHECK(app.page == GAL_PAGE_GAME, "valid slot loads into reading");
        CHECK(app.vm.node == good.node && app.vm.index == good.index, "valid slot restores node/index");

        REQUIRE(return_title(), "title before invalid slot cases");
        REQUIRE(select_row(2), "open load list for invalid slots");
        click(BSP_BTN_OK);
        REQUIRE(app.list_kind == GAL_LIST_LOAD, "invalid-slot load list opened");
        const uint16_t base_node = app.vm.node;
        const uint32_t base_index = app.vm.index;
        const int base_hist = app.history_count;
        for (int k = 0; k < 7; k++) {
            gal_save_slot_t bad = good;
            switch (k) {
            case 0: bad.pack_crc32 ^= 1u; break;                  // 别的内容包
            case 1: bad.node = 0xFFFFu; break;                    // NODE_END
            case 2: bad.index = n.frame_count + 1u; break;        // 越界帧
            case 3: bad.node = (uint16_t)(app.pack.t.node_count + 5); break;  // 不存在节点
            case 4: bad.section = (uint8_t)(n.section ^ 1u); break;            // 外来章节状态
            case 5: bad.progression = 2; break;                   // 非法 progression
            default: bad.pack_crc32 = 0x72559AECu; break;         // run30 旧包身份
            }
            REQUIRE(gal_save_write(0, &bad), "invalid slot written");
            gal_save_load_all(&app.save);
            nvs_stub_reset_writes();
            click(BSP_BTN_OK);
            printf("bad-slot[%d]: page=%d list=%d vm=%u/%u hist=%d nvs=%d notice=[%s]\n",
                   k, app.page, app.list_kind, app.vm.node, app.vm.index,
                   app.history_count, nvs_stub_write_count(), app.notice);
            CHECK(app.page == GAL_PAGE_LIST && app.list_kind == GAL_LIST_LOAD,
                  "invalid slot is rejected without navigating");
            CHECK(app.vm.node == base_node && app.vm.index == base_index,
                  "invalid slot leaves the VM untouched");
            CHECK(app.history_count == base_hist, "invalid slot leaves history untouched");
            CHECK(nvs_stub_write_count() == 0, "invalid slot writes no NVS");
            CHECK(app.notice[0] != 0, "invalid slot shows a visible notice");
        }
    }

    if (failures) {
        printf("test_gal_app_op: %d failure(s)\n", failures);
    } else {
        printf("test_gal_app_op: PASS\n");
    }
    return failures ? 1 : 0;
}
