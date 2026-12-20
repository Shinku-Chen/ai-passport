// tests/test_hamidashi_route_app.c -- Host test of real air_app.c route gating.
// Compile once per HAMIDASHI_PKG (1..4) with the matching production pack and
// tests/hamidashi_app_stubs on the include path.
#include "air_app.h"
#include "air_audio.h"
#include "air_image.h"
#include "air_op_dma.h"
#include "air_route_policy.h"
#include "air_store.h"
#include "bsp_battery.h"
#include "bsp_button.h"
#include "bsp_display.h"
#include "lvgl.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

const lv_font_t air_cjk_16;

static air_app_t *g_app;
static int g_fails;

static air_progress_t g_saved_progress;
static int g_progress_saves;
static bool g_has_saved_progress;

static char g_title_progress[64];
static int g_title_count;
static char g_title_text[8][64];
static bool g_title_disabled[8];

static char g_rows_text[8][96];
static char g_rows_meta[8][96];
static char g_rows_preview[8][96];
static bool g_rows_disabled[8];
static int g_rows_count;

static char g_ending_title[96];
static char g_ending_body[256];
static char g_error_text[128];
static char g_notice_text[96];

static void copy_text(char *dst, size_t cap, const char *src)
{
    if (!dst || cap == 0) return;
    if (!src) { dst[0] = 0; return; }
    size_t n = strlen(src);
    if (n >= cap) n = cap - 1;
    memcpy(dst, src, n);
    dst[n] = 0;
}

static void copy_rows(const air_ui_row_t *rows, int count)
{
    g_rows_count = count;
    for (int i = 0; i < 8; ++i) {
        g_rows_text[i][0] = 0;
        g_rows_meta[i][0] = 0;
        g_rows_preview[i][0] = 0;
        g_rows_disabled[i] = false;
    }
    if (!rows) return;
    if (count > 8) count = 8;
    for (int i = 0; i < count; ++i) {
        copy_text(g_rows_text[i], sizeof(g_rows_text[i]), rows[i].text);
        copy_text(g_rows_meta[i], sizeof(g_rows_meta[i]), rows[i].meta);
        copy_text(g_rows_preview[i], sizeof(g_rows_preview[i]), rows[i].preview);
        g_rows_disabled[i] = rows[i].disabled;
    }
}

static void reset_capture(void)
{
    memset(&g_saved_progress, 0, sizeof(g_saved_progress));
    g_progress_saves = 0;
    g_has_saved_progress = false;
    g_title_progress[0] = 0;
    g_title_count = 0;
    memset(g_title_text, 0, sizeof(g_title_text));
    memset(g_title_disabled, 0, sizeof(g_title_disabled));
    memset(g_rows_text, 0, sizeof(g_rows_text));
    memset(g_rows_meta, 0, sizeof(g_rows_meta));
    memset(g_rows_preview, 0, sizeof(g_rows_preview));
    memset(g_rows_disabled, 0, sizeof(g_rows_disabled));
    g_rows_count = 0;
    g_ending_title[0] = 0;
    g_ending_body[0] = 0;
    g_error_text[0] = 0;
    g_notice_text[0] = 0;
}

/* ---- air_ui stubs ---- */

bool air_ui_create(air_ui_t *ui, uint16_t *pixels, const lv_font_t *font)
{
    (void)font;
    if (!ui) return false;
    memset(ui, 0, sizeof(*ui));
    ui->canvas.pixels = pixels;
    ui->canvas.canvas_h = AIR_CANVAS_H;
    return true;
}

void air_ui_show_page(air_ui_t *ui, air_page_t page) { (void)ui; (void)page; }
void air_ui_set_chapter(air_ui_t *ui, const char *text) { (void)ui; (void)text; }
void air_ui_set_battery(air_ui_t *ui, int percent) { (void)ui; (void)percent; }
void air_ui_set_auto(air_ui_t *ui, bool auto_mode, bool fast_forward) { (void)ui; (void)auto_mode; (void)fast_forward; }
void air_ui_set_panel_opacity(air_ui_t *ui, int level) { (void)ui; (void)level; }
void air_ui_set_font_scale(air_ui_t *ui, bool large) { (void)ui; (void)large; }
void air_ui_set_game(air_ui_t *ui, const char *speaker, const char *text, int page, int pages)
{
    (void)ui; (void)speaker; (void)text; (void)page; (void)pages;
}
void air_ui_set_text(air_ui_t *ui, const char *text) { (void)ui; (void)text; }
void air_ui_set_speaker(air_ui_t *ui, const char *speaker) { (void)ui; (void)speaker; }
void air_ui_set_page(air_ui_t *ui, int page, int pages) { (void)ui; (void)page; (void)pages; }

void air_ui_set_rows(air_ui_t *ui, air_list_style_t style, const char *title,
                     const char *subtitle, const char *footer, const air_ui_row_t *rows,
                     int count, int selected)
{
    (void)ui; (void)style; (void)title; (void)subtitle; (void)footer; (void)selected;
    copy_rows(rows, count);
}

void air_ui_set_window(air_ui_t *ui, air_list_style_t style, const char *title,
                       const char *subtitle, const char *footer, const air_ui_row_t *rows,
                       int visible, int first, int total, int selected)
{
    (void)ui; (void)style; (void)title; (void)subtitle; (void)footer;
    (void)first; (void)total; (void)selected;
    copy_rows(rows, visible);
}

void air_ui_set_choice_rows(air_ui_t *ui, const air_ui_row_t *rows, int count, int selected)
{
    (void)ui; (void)selected;
    copy_rows(rows, count);
}

void air_ui_set_title_rows(air_ui_t *ui, const air_ui_row_t *rows, int count,
                           int selected, const char *progress)
{
    (void)ui; (void)selected;
    copy_text(g_title_progress, sizeof(g_title_progress), progress);
    g_title_count = count;
    for (int i = 0; i < 8; ++i) {
        g_title_text[i][0] = 0;
        g_title_disabled[i] = false;
    }
    if (rows) {
        if (count > 8) count = 8;
        for (int i = 0; i < count; ++i) {
            copy_text(g_title_text[i], sizeof(g_title_text[i]), rows[i].text);
            g_title_disabled[i] = rows[i].disabled;
        }
    }
}

void air_ui_set_cg(air_ui_t *ui, const char *caption, const char *hint) { (void)ui; (void)caption; (void)hint; }
void air_ui_set_panel_hidden(air_ui_t *ui, bool hidden) { (void)ui; (void)hidden; }
void air_ui_op_begin(air_ui_t *ui) { (void)ui; }
void air_ui_op_end(air_ui_t *ui) { (void)ui; }

void air_ui_set_ending(air_ui_t *ui, const char *title, const char *body)
{
    (void)ui;
    copy_text(g_ending_title, sizeof(g_ending_title), title);
    copy_text(g_ending_body, sizeof(g_ending_body), body);
}

void air_ui_set_error(air_ui_t *ui, const char *text)
{
    (void)ui;
    copy_text(g_error_text, sizeof(g_error_text), text);
}

void air_ui_set_notice(air_ui_t *ui, const char *text)
{
    (void)ui;
    copy_text(g_notice_text, sizeof(g_notice_text), text);
}

void air_ui_hide_notice(air_ui_t *ui) { (void)ui; g_notice_text[0] = 0; }
void air_ui_set_help(air_ui_t *ui, const char *text) { (void)ui; (void)text; }
void air_ui_scroll(air_ui_t *ui, int dy) { (void)ui; (void)dy; }
int air_ui_row_count(const air_ui_t *ui) { (void)ui; return g_rows_count; }
int air_ui_row_selected(const air_ui_t *ui) { (void)ui; return 0; }

/* ---- air_store stubs (prog all zero on init) ---- */

bool air_store_init(air_store_t *store)
{
    if (!store) return false;
    memset(store, 0, sizeof(*store));
    store->available = true;
    store->settings.text_speed = 1;
    store->settings.auto_speed = 1;
    store->settings.volume = 70;
    store->settings.panel_opacity = 2;
    store->settings.large_font = 0;
    store->progress.magic = 0x484D5052u;
    store->progress.version = 1u;
    store->progress.clear_mask = 0;
    store->progress.unlocked_mask = 0;
    store->progress.selected_route = 0;
    store->progress.handoff = 0;
    return true;
}

void air_store_default_settings(air_settings_t *settings)
{
    if (!settings) return;
    memset(settings, 0, sizeof(*settings));
    settings->text_speed = 1;
    settings->auto_speed = 1;
    settings->volume = 70;
    settings->panel_opacity = 2;
}

void air_store_default_progress(air_progress_t *progress)
{
    if (!progress) return;
    memset(progress, 0, sizeof(*progress));
    progress->magic = 0x484D5052u;
    progress->version = 1u;
}

bool air_store_save_settings(air_store_t *store) { (void)store; return true; }

bool air_store_save_progress(air_store_t *store)
{
    if (!store) return false;
    g_saved_progress = store->progress;
    g_progress_saves++;
    g_has_saved_progress = true;
    return true;
}

bool air_store_write_slot(air_store_t *store, int slot, const air_save_t *save)
{
    (void)store; (void)slot; (void)save; return true;
}
bool air_store_read_slot(air_store_t *store, int slot, air_save_t *save)
{
    (void)store; (void)slot; (void)save; return false;
}
bool air_store_write_auto(air_store_t *store, const air_save_t *save)
{
    (void)store; (void)save; return true;
}
bool air_store_read_auto(air_store_t *store, air_save_t *save)
{
    (void)store; (void)save; return false;
}
bool air_store_slot_exists(air_store_t *store, int slot) { (void)store; (void)slot; return false; }
bool air_store_auto_exists(air_store_t *store) { (void)store; return false; }
void air_store_clear_slot(air_store_t *store, int slot) { (void)store; (void)slot; }
const char *air_store_pkg_prefix(void) { return "test"; }

/* ---- audio / image / bsp / system stubs ---- */

bool air_audio_init(void) { return true; }
void air_audio_play(const air_pack_t *pack, uint8_t kind, bool loop, uint8_t volume)
{
    (void)pack; (void)kind; (void)loop; (void)volume;
}
void air_audio_stop(void) {}
bool air_audio_playing(void) { return false; }
void air_audio_set_volume(uint8_t volume) { (void)volume; }

void air_image_clear(air_canvas_t *img) { (void)img; }
bool air_image_scene(air_canvas_t *img, const air_pack_t *pack, uint16_t picture)
{
    (void)img; (void)pack; (void)picture; return true;
}
bool air_image_stage(air_canvas_t *img, const air_pack_t *pack, uint16_t image_index)
{
    (void)img; (void)pack; (void)image_index; return true;
}
bool air_image_cg(air_canvas_t *img, const air_pack_t *pack, uint16_t image_index)
{
    (void)img; (void)pack; (void)image_index; return true;
}
bool air_image_op(air_canvas_t *img, const air_pack_t *pack, uint16_t image_index)
{
    (void)img; (void)pack; (void)image_index; return true;
}

int bsp_battery_soc(void) { return 100; }
bool bsp_lvgl_redraw_all(uint32_t timeout_ms) { (void)timeout_ms; return true; }
bool bsp_lvgl_request_redraw(void) { return true; }
esp_err_t bsp_display_raw_claim(void) { return ESP_OK; }
esp_err_t bsp_display_raw_submit_nowait(int y, int rows, const void *pixels)
{
    (void)y; (void)rows; (void)pixels; return ESP_OK;
}
esp_err_t bsp_display_raw_drain(unsigned transfers, uint32_t timeout_ms)
{
    (void)transfers; (void)timeout_ms; return ESP_OK;
}
esp_err_t bsp_display_raw_release(void) { return ESP_OK; }
unsigned uxTaskGetStackHighWaterMark(void *task) { (void)task; return 4096; }

void esp_restart(void)
{
    fprintf(stderr, "FAIL: unexpected esp_restart (E4 restart path)\n");
    exit(97);
}

/* ---- test helpers ---- */

#define CHECK(cond, ...) do { \
    if (!(cond)) { \
        fprintf(stderr, "FAIL: "); \
        fprintf(stderr, __VA_ARGS__); \
        fprintf(stderr, "\n"); \
        g_fails++; \
    } \
} while (0)

static void click(uint8_t btn)
{
    air_key_t key;
    key.btn = btn;
    key.ev = BSP_BTN_CLICK;
    air_app_key(g_app, &key);
}

static unsigned char *load_file(const char *path, size_t *size)
{
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (n <= 0) { fclose(f); return NULL; }
    unsigned char *buf = (unsigned char *)malloc((size_t)n);
    if (!buf) { fclose(f); return NULL; }
    if (fread(buf, 1, (size_t)n, f) != (size_t)n) { free(buf); fclose(f); return NULL; }
    fclose(f);
    *size = (size_t)n;
    return buf;
}

static int boot_app(const unsigned char *blob, size_t size)
{
    reset_capture();
    if (!air_app_init(g_app, blob, (uint32_t)size)) {
        fprintf(stderr, "FAIL: air_app_init\n");
        return 1;
    }
    return 0;
}

static uint16_t first_installed_route_chapter(const air_pack_t *pack, uint8_t route)
{
    const air_route_t *r = air_route(pack, route);
    if (!r) return AIR_NONE16;
    for (uint16_t c = 0; c < r->count; ++c) {
        const air_chapter_t *ch = air_chapter(pack, (uint16_t)(r->first_chapter + c));
        if (ch && ch->node != AIR_NONE16 && (ch->flags & 1u)) return ch->node;
    }
    return AIR_NONE16;
}

static int run_pkg(const unsigned char *blob, size_t size)
{
    const uint8_t pkg = (uint8_t)HAMIDASHI_PKG;
    if (pkg == 0) {
        fprintf(stderr, "This host test is for route packages 1..4\n");
        return 2;
    }

    // 1) Title with prog all zero: own route is playable, shared bit still zero.
    if (boot_app(blob, size)) return 1;
    const air_pack_t *pack = air_app_pack(g_app);
    const air_route_t *own = pack ? air_route(pack, pkg) : NULL;
    if (!own || own->entry_node == AIR_NONE16) {
        fprintf(stderr, "FAIL: route %u entry missing\n", (unsigned)pkg);
        return 1;
    }
    const uint16_t entry = own->entry_node;
    CHECK(g_title_count == 6, "title row count %d", g_title_count);
    CHECK(strcmp(g_title_text[0], "新的故事") == 0, "title row 0");
    CHECK(strstr(g_title_progress, "可游玩") != NULL, "title progress wants 可游玩: %s", g_title_progress);
    CHECK(strstr(g_title_progress, "未解锁") == NULL, "title progress must not be 未解锁: %s", g_title_progress);
    CHECK(!air_app_route_unlocked(g_app, pkg), "shared unlocked flag should still be zero");
    CHECK(air_route_policy_playable(pkg, pkg, true, 0, 0), "policy own route playable at zero prog");

    // 2) New Story from prog all zero starts at this package's entry node.
    click(BSP_BTN_OK);
    CHECK(g_app->page == AIR_APP_GAME, "new story page=%d", (int)g_app->page);
    CHECK(g_app->engine_valid && g_app->engine.node == entry,
          "new story node=%u expected=%u", (unsigned)g_app->engine.node, (unsigned)entry);
    CHECK(g_app->game_mode == AIR_GAME_NORMAL, "new story mode=%d", (int)g_app->game_mode);
    CHECK(g_has_saved_progress && g_saved_progress.selected_route == pkg,
          "selected_route=%u expected=%u", (unsigned)g_saved_progress.selected_route, (unsigned)pkg);
    CHECK(g_saved_progress.unlocked_mask == 0, "unlocked_mask changed to 0x%04x",
          (unsigned)g_saved_progress.unlocked_mask);
    printf("route-app pkg=%u: new-story zero-prog PASS entry=%u\n", (unsigned)pkg, (unsigned)entry);

    // 3) Continue with no autosave and prog all zero is not rejected.
    if (boot_app(blob, size)) return 1;
    click(BSP_BTN_DOWN);
    click(BSP_BTN_OK);
    CHECK(g_app->page == AIR_APP_GAME, "continue page=%d notice=%s", (int)g_app->page, g_notice_text);
    CHECK(g_app->engine_valid && g_app->engine.node == entry,
          "continue node=%u expected=%u", (unsigned)g_app->engine.node, (unsigned)entry);
    printf("route-app pkg=%u: continue zero-prog PASS\n", (unsigned)pkg);

    // 4) Chapter select with prog all zero: own route playable, others need package.
    if (boot_app(blob, size)) return 1;
    click(BSP_BTN_DOWN);
    click(BSP_BTN_DOWN);
    click(BSP_BTN_OK);
    CHECK(g_app->page == AIR_APP_DIRECTORY, "directory page=%d", (int)g_app->page);
    {
        const int local = (int)pkg - g_app->list_top;
        CHECK(local >= 0 && local < 3, "own route row local=%d top=%d", local, g_app->list_top);
        if (local >= 0 && local < 3) {
            CHECK(strcmp(g_rows_meta[local], "本包") == 0, "directory own meta=%s", g_rows_meta[local]);
            CHECK(strcmp(g_rows_preview[local], "可游玩") == 0,
                  "directory own preview=%s", g_rows_preview[local]);
            CHECK(!g_rows_disabled[local], "directory own row disabled");
        }
        // Move to route 0 (common), which is not installed in a route package.
        for (int i = 0; i < (int)pkg; ++i) click(BSP_BTN_UP);
        CHECK(g_app->directory_sel == 0, "directory_sel=%d", g_app->directory_sel);
        {
            const int l0 = 0 - g_app->list_top;
            if (l0 >= 0 && l0 < 3) {
                CHECK(strcmp(g_rows_meta[l0], "需切换路线包") == 0,
                      "directory other meta=%s", g_rows_meta[l0]);
                CHECK(g_rows_disabled[l0], "directory other route should be disabled");
            }
        }
        click(BSP_BTN_OK);
        CHECK(g_app->page == AIR_APP_DIRECTORY, "other route entered page=%d", (int)g_app->page);
        CHECK(strstr(g_notice_text, "路线包") != NULL, "other route notice=%s", g_notice_text);
        for (int i = 0; i < (int)pkg; ++i) click(BSP_BTN_DOWN);
        CHECK(g_app->directory_sel == (int)pkg, "directory_sel back=%d", g_app->directory_sel);
        click(BSP_BTN_OK);
        CHECK(g_app->page == AIR_APP_CHAPTERS, "chapters page=%d", (int)g_app->page);
        CHECK(g_rows_count >= 1, "chapter rows=%d", g_rows_count);
        CHECK(g_rows_count >= 1, "chapter rows=%d", g_rows_count);
        for (int i = 0; i < g_rows_count; ++i) {
            CHECK(strcmp(g_rows_preview[i], "可进入") == 0,
                  "chapter row %d preview=%s", i, g_rows_preview[i]);
            CHECK(!g_rows_disabled[i], "chapter row %d should be enabled", i);
        }
        const uint16_t ch_node = first_installed_route_chapter(pack, pkg);
        click(BSP_BTN_OK);
        CHECK(g_app->page == AIR_APP_GAME, "chapter open page=%d", (int)g_app->page);
        CHECK(g_app->game_mode == AIR_GAME_CHAPTER, "chapter mode=%d", (int)g_app->game_mode);
        CHECK(g_app->engine_valid && g_app->engine.node == ch_node,
              "chapter node=%u expected=%u", (unsigned)g_app->engine.node, (unsigned)ch_node);
    }
    printf("route-app pkg=%u: chapter-select zero-prog PASS\n", (unsigned)pkg);

    // 5) Full normal-mode play from entry to ending with prog all zero.
    if (boot_app(blob, size)) return 1;
    click(BSP_BTN_OK);
    int ended = 0;
    long presses = 1;
    for (int guard = 0; guard < 200000; ++guard) {
        if (g_app->page == AIR_APP_ENDING) { ended = 1; break; }
        if (g_app->page == AIR_APP_GAME) { click(BSP_BTN_OK); presses++; continue; }
        if (g_app->page == AIR_APP_CHOICE) { click(BSP_BTN_OK); presses++; continue; }
        if (g_app->page == AIR_APP_ERROR) {
            fprintf(stderr, "FAIL: route app error page: %s\n", g_error_text);
            return 1;
        }
        fprintf(stderr, "FAIL: unexpected page %d at guard %d notice=%s\n",
                (int)g_app->page, guard, g_notice_text);
        return 1;
    }
    CHECK(ended, "ending not reached within guard (page=%d)", (int)g_app->page);
    CHECK(g_ending_title[0] != 0, "ending title empty");
    CHECK(g_app->ending_return == AIR_APP_TITLE, "ending_return=%d", (int)g_app->ending_return);
    CHECK(g_saved_progress.clear_mask == (uint16_t)(1u << pkg),
          "clear_mask=0x%04x expected=0x%04x", (unsigned)g_saved_progress.clear_mask,
          (unsigned)(1u << pkg));
    CHECK(g_saved_progress.unlocked_mask == 0, "unlocked_mask=0x%04x expected zero",
          (unsigned)g_saved_progress.unlocked_mask);
    CHECK(air_route_policy_cleared(pkg, g_saved_progress.clear_mask), "cleared policy false");
    click(BSP_BTN_OK);
    CHECK(g_app->page == AIR_APP_TITLE, "post-ending page=%d", (int)g_app->page);
    CHECK(strstr(g_title_progress, "已通关") != NULL, "post-ending title progress=%s", g_title_progress);
    printf("route-app pkg=%u: entry-to-ending zero-prog PASS presses=%ld clear_mask=0x%04x unlocked_mask=0x0000\n",
           (unsigned)pkg, presses, (unsigned)g_saved_progress.clear_mask);

    return g_fails ? 1 : 0;
}

int main(int argc, char **argv)
{
    if (argc != 2) {
        fprintf(stderr, "usage: %s <route-pack.bin>\n", argv[0]);
        return 2;
    }
    size_t size = 0;
    unsigned char *blob = load_file(argv[1], &size);
    if (!blob) {
        fprintf(stderr, "cannot read %s\n", argv[1]);
        return 2;
    }
    g_app = (air_app_t *)calloc(1, sizeof(*g_app));
    if (!g_app) {
        free(blob);
        return 2;
    }
    const int rc = run_pkg(blob, size);
    if (rc == 0 && g_fails == 0) {
        printf("HAMIDASHI_ROUTE_APP_TEST PASS pkg=%d packs=%s\n", HAMIDASHI_PKG, argv[1]);
    }
    free(g_app);
    free(blob);
    return rc == 0 && g_fails == 0 ? 0 : 1;
}
