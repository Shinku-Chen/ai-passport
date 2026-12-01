#include "ginka_app.h"
#include "ginka_fonts.h"
#include "ginka_image.h"
#include "ginka_text.h"
#include "esp_timer.h"

#include "lvgl.h"
#include "draw/snapshot/lv_snapshot.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint8_t *s_pack;
static size_t s_pack_size;
enum { DISPLAY_W = 320, DISPLAY_H = 240, BSP_DRAW_PIXELS = 240 * 40 };
static uint16_t s_fb[DISPLAY_W * DISPLAY_H];
static uint16_t s_draw[BSP_DRAW_PIXELS];
static uint16_t s_flushed[DISPLAY_W * DISPLAY_H];
static unsigned s_flush_count;
#ifdef GINKA_HOST_HEAP
size_t host_heap_begin(void);
size_t host_heap_peak(void);
static size_t s_heap_before_app;
#endif

typedef struct { char key[16]; uint8_t data[160]; size_t len; } host_entry_t;
typedef struct { host_entry_t entries[64]; int count; } host_store_t;
static host_store_t s_store;

static host_entry_t *host_find(const char *key) {
    for (int i = 0; i < s_store.count; ++i) if (strcmp(s_store.entries[i].key, key) == 0) return &s_store.entries[i];
    return NULL;
}
static bool store_read(void *ctx, const char *key, uint8_t *buf, size_t cap, size_t *len) {
    (void)ctx;
    host_entry_t *e = host_find(key);
    if (!e) { *len = 0; return true; }
    if (e->len > cap) return false;
    memcpy(buf, e->data, e->len);
    *len = e->len;
    return true;
}
static bool store_write(void *ctx, const char *key, const uint8_t *buf, size_t len) {
    (void)ctx;
    if (len > 160) return false;
    host_entry_t *e = host_find(key);
    if (!e) { if (s_store.count >= 64) return false; e = &s_store.entries[s_store.count++]; snprintf(e->key, sizeof(e->key), "%s", key); }
    memcpy(e->data, buf, len);
    e->len = len;
    return true;
}
static bool store_erase(void *ctx, const char *key) {
    (void)ctx;
    host_entry_t *e = host_find(key);
    if (!e) return true;
    *e = s_store.entries[--s_store.count];
    return true;
}

int bsp_battery_soc(void) { return 77; }
bool bsp_lvgl_lock(int timeout_ms) { (void)timeout_ms; return true; }
void bsp_lvgl_unlock(void) { }

static void flush_cb(lv_display_t *disp, const lv_area_t *area, uint8_t *px_map) {
    ++s_flush_count;
    if (lv_display_get_render_mode(disp) == LV_DISPLAY_RENDER_MODE_PARTIAL) {
        const uint32_t width = (uint32_t)lv_area_get_width(area);
        const uint32_t stride = lv_draw_buf_width_to_stride(width, LV_COLOR_FORMAT_RGB565);
        for (int y = area->y1; y <= area->y2; ++y) {
            memcpy(&s_flushed[y * DISPLAY_W + area->x1],
                   px_map + stride * (uint32_t)(y - area->y1), width * sizeof(uint16_t));
        }
    }
    lv_display_flush_ready(disp);
}

static void snapshot(const char *path) {
    lv_obj_t *scr = lv_screen_active();
    lv_draw_buf_t *buf = lv_snapshot_take(scr, LV_COLOR_FORMAT_RGB565);
    if (!buf) { printf("snapshot failed: %s\n", path); return; }
    FILE *f = fopen(path, "wb");
    if (!f) { lv_draw_buf_destroy(buf); return; }
    fprintf(f, "P6\n%u %u\n255\n", (unsigned)buf->header.w, (unsigned)buf->header.h);
    for (uint32_t y = 0; y < buf->header.h; ++y) {
        const uint16_t *row = (const uint16_t *)(buf->data + y * buf->header.stride);
        for (uint32_t x = 0; x < buf->header.w; ++x) {
            uint16_t px = row[x];
            uint8_t rgb[3];
            rgb[0] = (uint8_t)(((px >> 11) & 0x1F) * 255 / 31);
            rgb[1] = (uint8_t)(((px >> 5) & 0x3F) * 255 / 63);
            rgb[2] = (uint8_t)((px & 0x1F) * 255 / 31);
            fwrite(rgb, 1, 3, f);
        }
    }
    fclose(f);
    lv_draw_buf_destroy(buf);
    printf("snapshot %s\n", path);
}

static void pump(int n) {
    for (int i = 0; i < n; ++i) lv_timer_handler();
    lv_refr_now(NULL);
}

static void gallery_check(bool ok, const char *step)
{
    printf("%s %s\n", ok ? "PASS" : "FAIL", step);
    if (!ok) exit(6);
}

static bool screen_has_label(lv_obj_t *obj, const char *text)
{
    if (lv_obj_check_type(obj, &lv_label_class) && strstr(lv_label_get_text(obj), text)) {
        return true;
    }
    for (uint32_t i = 0; i < lv_obj_get_child_count(obj); ++i) {
        if (screen_has_label(lv_obj_get_child(obj, i), text)) return true;
    }
    return false;
}

static void gallery_key(ginka_key_t key, bool long_press)
{
    const int64_t started = esp_timer_get_time();
    const unsigned before = s_flush_count;
#ifdef GINKA_HOST_HEAP
    const size_t heap_before_key = host_heap_begin();
#endif
    ginka_app_test_key(key, long_press);
    const int64_t handled = esp_timer_get_time();
    pump(1);
    printf("host key=%d long=%d handler_us=%lld render_flush_us=%lld flushes=%u\n",
           key, long_press, (long long)(handled - started),
           (long long)(esp_timer_get_time() - handled), s_flush_count - before);
#ifdef GINKA_HOST_HEAP
    printf("host heap peak above app init base=%zu B, above pre-key live=%zu B\n",
           host_heap_peak() - s_heap_before_app, host_heap_peak() - heap_before_key);
#endif
}

static void save_flush(const char *path)
{
    FILE *file = fopen(path, "wb");
    gallery_check(file != NULL, "open flush evidence");
    const size_t count = fwrite(s_flushed, sizeof(s_flushed), 1, file);
    const int closed = fclose(file);
    gallery_check(count == 1 && closed == 0, "save flush evidence");
}

static void save_art_flush(lv_obj_t *screen, const char *name)
{
    char path[96];
    snprintf(path, sizeof(path), "%s-flush.rgb565", name);
    save_flush(path);
    lv_obj_t *image = lv_obj_get_child(screen, 0);
    gallery_check(lv_obj_check_type(image, &lv_image_class), "identify artwork layer");
    const uint32_t count = lv_obj_get_child_count(screen);
    for (uint32_t i = 1; i < count; ++i) {
        lv_obj_add_flag(lv_obj_get_child(screen, i), LV_OBJ_FLAG_HIDDEN);
    }
    pump(1);
    snprintf(path, sizeof(path), "%s-art-flush.rgb565", name);
    save_flush(path);

    lv_obj_add_flag(image, LV_OBJ_FLAG_HIDDEN);
    pump(1);
    snprintf(path, sizeof(path), "%s-bg-flush.rgb565", name);
    save_flush(path);

    for (uint32_t i = 0; i < count; ++i) {
        lv_obj_remove_flag(lv_obj_get_child(screen, i), LV_OBJ_FLAG_HIDDEN);
    }
    pump(1);
}

static void synthetic_cover(const char *path, const char *label, int width, int height)
{
    FILE *input = fopen(path, "rb");
    gallery_check(input != NULL, "open marked JPEG");
    fseek(input, 0, SEEK_END);
    const long size = ftell(input);
    rewind(input);
    gallery_check(size > 0 && size < 100000, "marked JPEG size");
    uint8_t *data = malloc((size_t)size);
    gallery_check(data && fread(data, 1, (size_t)size, input) == (size_t)size, "read marked JPEG");
    fclose(input);

    ginka_file_t file = {
        .data = data, .size = (uint32_t)size, .format = GINKA_FILE_JPEG,
        .width = width, .height = height,
    };
    lv_obj_t *screen = lv_screen_active();
    ginka_image_t art = {0};
    gallery_check(ginka_image_prepare(&art, &file), "decode marked JPEG");
    lv_obj_t *image = ginka_image_show(screen, &art, DISPLAY_W, DISPLAY_H, true);
    gallery_check(image != NULL, "scale marked JPEG");
    pump(1);
    save_art_flush(screen, label);
    lv_obj_delete(image);
    ginka_image_release(&art);
    free(data);
}

static void gallery_regression(void)
{
    lv_obj_t *screen = lv_screen_active();
    gallery_check(screen_has_label(screen, "EXTRA"), "title rendered");
    save_art_flush(screen, "title-initial");
    gallery_key(GINKA_KEY_UP, false);
    gallery_key(GINKA_KEY_UP, false);
    save_art_flush(screen, "title-extra-focus");
    gallery_key(GINKA_KEY_OK, false);
    gallery_check(screen_has_label(screen, "CG "), "EXTRA list rendered");

    gallery_key(GINKA_KEY_OK, false);
    gallery_check(screen_has_label(screen, "ev002"), "ev002 rendered");
    save_art_flush(screen, "gallery-ev002");
    for (int group = 0; group < 3; ++group) gallery_key(GINKA_KEY_DOWN, false);
    for (int run = 0; run < 3; ++run) {
        if (run != 0) gallery_key(GINKA_KEY_OK, false);
        gallery_check(screen_has_label(screen, "ev004"), "ev004 group rendered");
        gallery_check(screen_has_label(screen, "1/14"), "ev004a variant rendered");
        if (run == 0) save_art_flush(screen, "gallery-ev004a");

        gallery_key(GINKA_KEY_OK, false);
        gallery_check(screen_has_label(screen, "2/14"), "ev004a difference rendered");
        if (run == 0) save_art_flush(screen, "gallery-ev004b");
        gallery_key(GINKA_KEY_OK, true);
        gallery_check(screen_has_label(screen, "CG "), "return to EXTRA list");
    }
    gallery_key(GINKA_KEY_OK, true);
    gallery_check(screen_has_label(screen, "EXTRA"), "return to title");
    save_art_flush(screen, "title-return");
}

static void reader_pixels(void)
{
    lv_obj_t *screen = lv_screen_active();
    for (int i = 0; i < 3; ++i) gallery_key(GINKA_KEY_UP, false);
    gallery_key(GINKA_KEY_OK, false);
    lv_obj_t *stage = lv_obj_get_child(screen, 0);
    lv_obj_t *panel = lv_obj_get_child(screen, 1);
    lv_obj_t *plate = lv_obj_get_child(screen, 2);
    gallery_check(stage && panel && plate, "reader shell rendered");
    lv_area_t panel_area;
    lv_area_t name_area;
    lv_obj_get_coords(panel, &panel_area);
    lv_obj_get_coords(plate, &name_area);
    gallery_check(!lv_obj_has_flag(plate, LV_OBJ_FLAG_HIDDEN) &&
                  name_area.y2 + 1 == panel_area.y1 && lv_area_get_height(&name_area) == 20 &&
                  lv_obj_get_style_text_font(lv_obj_get_child(plate, 0), LV_PART_MAIN) == &ginka_font_16,
                  "16px nameplate touches the outside of the panel");
    printf("reader frame=%u name_y=%d name_h=%d panel_y=%d overlap=0\n",
           (unsigned)ginka_app_test_frame(), (int)name_area.y1,
           (int)lv_area_get_height(&name_area), (int)panel_area.y1);
    save_flush("reader-flush.rgb565");

    gallery_check(lv_obj_check_type(lv_obj_get_child(stage, 0), &lv_image_class), "reader real background");
    for (uint32_t i = 1; i < lv_obj_get_child_count(screen); ++i) {
        lv_obj_add_flag(lv_obj_get_child(screen, i), LV_OBJ_FLAG_HIDDEN);
    }
    for (uint32_t i = 1; i < lv_obj_get_child_count(stage); ++i) {
        lv_obj_add_flag(lv_obj_get_child(stage, i), LV_OBJ_FLAG_HIDDEN);
    }
    pump(1);
    save_flush("reader-art-flush.rgb565");
    lv_obj_add_flag(lv_obj_get_child(stage, 0), LV_OBJ_FLAG_HIDDEN);
    pump(1);
    save_flush("reader-bg-flush.rgb565");
    for (uint32_t i = 1; i < lv_obj_get_child_count(screen); ++i) {
        lv_obj_remove_flag(lv_obj_get_child(screen, i), LV_OBJ_FLAG_HIDDEN);
    }
    for (uint32_t i = 0; i < lv_obj_get_child_count(stage); ++i) {
        lv_obj_remove_flag(lv_obj_get_child(stage, i), LV_OBJ_FLAG_HIDDEN);
    }
    pump(1);
}

static lv_obj_t *reader_body(void)
{
    lv_obj_t *panel = lv_obj_get_child(lv_screen_active(), 1);
    if (!panel || lv_obj_get_child_count(panel) != 1) return NULL;
    lv_obj_t *body = lv_obj_get_child(panel, 0);
    return lv_obj_check_type(body, &lv_label_class) ? body : NULL;
}

static void reader_pagination(void)
{
    for (int step = 0; step < 639; ++step) {
        lv_obj_t *body = reader_body();
        gallery_check(body != NULL, "dialogue panel only contains story text");
        const uint32_t frame = ginka_app_test_frame();
        char first[768];
        snprintf(first, sizeof(first), "%s", lv_label_get_text(body));

        ginka_app_test_key(GINKA_KEY_UP, false);
        pump(1);
        body = reader_body();
        if (ginka_app_test_frame() != frame || !body || !strcmp(first, lv_label_get_text(body))) continue;
        save_flush("reader-page-next.rgb565");
        ginka_app_test_key(GINKA_KEY_DOWN, false);
        pump(1);
        body = reader_body();
        gallery_check(body && ginka_app_test_frame() == frame && !strcmp(first, lv_label_get_text(body)),
                      "previous page restores same frame and text with no page indicator");
        save_flush("reader-page-prev.rgb565");
        printf("Reader pagination stays within source frame %u\n", (unsigned)frame);
        return;
    }
    gallery_check(false, "natural multi-page frame reached");
}

static void title_variants(void)
{
    lv_obj_t *screen = lv_screen_active();
    ginka_app_test_set_progress(GINKA_PROGRESS_START);
    pump(1);
    save_art_flush(screen, "title-after-start");
    ginka_app_test_set_progress(GINKA_PROGRESS_NEXT);
    pump(1);
    save_art_flush(screen, "title-after-next");
}

static int capture_dialogue(const char *name, int font_px)
{
    lv_obj_t *screen = lv_screen_active();
    lv_obj_t *panel = lv_obj_get_child(screen, 1);
    lv_obj_t *body = reader_body();
    lv_obj_t *plate = lv_obj_get_child(screen, 2);
    gallery_check(body && panel && plate, "dialogue has one text label");
    lv_area_t content;
    lv_area_t box;
    lv_area_t plate_box;
    lv_area_t panel_box;
    lv_obj_get_content_coords(panel, &content);
    lv_obj_get_coords(body, &box);
    lv_obj_get_coords(plate, &plate_box);
    lv_obj_get_coords(panel, &panel_box);
    const lv_font_t *font = font_px == 20 ? &ginka_font_20 : &ginka_font_16;
    gallery_check(lv_obj_get_style_text_font(body, LV_PART_MAIN) == font, "selected story font");
    gallery_check(box.y1 == content.y1 + 8, "body begins at 8px inner top inset");
    gallery_check(plate_box.y2 + 1 == panel_box.y1, "speaker plate above dialogue frame");

    const char *text = lv_label_get_text(body);
    gallery_check(text[0] != '\0', "body pixels represent non-empty story text");
    int lines = 1;
    for (const char *p = text; *p; ++p) {
        if (*p == '\n') ++lines;
    }
    char path[96];
    snprintf(path, sizeof(path), "%s.rgb565", name);
    save_flush(path);
    lv_obj_add_flag(body, LV_OBJ_FLAG_HIDDEN);
    pump(1);
    snprintf(path, sizeof(path), "%s-bg.rgb565", name);
    save_flush(path);
    lv_obj_remove_flag(body, LV_OBJ_FLAG_HIDDEN);
    pump(1);
    printf("DIALOGUE %s frame=%u lines=%d body=%d,%d..%d,%d font=%d line_height=%d\n",
           name, (unsigned)ginka_app_test_frame(), lines, (int)box.x1, (int)box.y1,
           (int)box.x2, (int)box.y2, font_px, (int)lv_font_get_line_height(font));
    printf("TEXT %s: ", name);
    for (const char *p = text; *p; ++p) putchar(*p == '\n' ? '|' : *p);
    putchar('\n');
    return lines;
}

static void dialogue_alignment(bool typing, int font_px)
{
    gallery_key(GINKA_KEY_OK, false);
    lv_obj_t *body = reader_body();
    gallery_check(body != NULL, "natural Start enters reader");
    uint32_t frame = ginka_app_test_frame();
    if (typing) {
        char first[5] = {0};
        const char *text = lv_label_get_text(body);
        uint32_t codepoint;
        int bytes = ginka_text_utf8_decode(text, &codepoint);
        gallery_check(bytes > 0 && bytes < (int)sizeof(first) && text[bytes] == '\0',
                      "one glyph at start of typewriter");
        memcpy(first, text, (size_t)bytes);
        capture_dialogue("typing-prefix", font_px);
        gallery_key(GINKA_KEY_UP, false);
        body = reader_body();
        gallery_check(ginka_app_test_frame() == frame && body &&
                      strncmp(lv_label_get_text(body), first, (size_t)bytes) == 0 &&
                      strlen(lv_label_get_text(body)) > (size_t)bytes,
                      "short UP reveals same page and prefix");
        capture_dialogue("typing-full", font_px);
        return;
    }

    char first[768];
    snprintf(first, sizeof(first), "%s", lv_label_get_text(body));
    gallery_check(capture_dialogue("page-initial", font_px) > 1, "source first page has multiple lines");
    gallery_key(GINKA_KEY_UP, false);
    body = reader_body();
    gallery_check(body && ginka_app_test_frame() == frame && strcmp(first, lv_label_get_text(body)),
                  "forward stays within source frame");
    const int next_lines = capture_dialogue("page-next", font_px);
    gallery_key(GINKA_KEY_DOWN, false);
    body = reader_body();
    gallery_check(body && ginka_app_test_frame() == frame && strcmp(first, lv_label_get_text(body)) == 0,
                  "backward restores original page");
    capture_dialogue("page-prev", font_px);

    if (next_lines > 1) {
        for (int i = 0; i < 100; ++i) {
            gallery_key(GINKA_KEY_UP, false);
            body = reader_body();
            gallery_check(body != NULL, "reader reaches next source message");
            const char *text = lv_label_get_text(body);
            if (text[0] && !strchr(text, '\n')) {
                capture_dialogue("single-line", font_px);
                return;
            }
        }
        gallery_check(false, "single-line story page reached");
    }
}

int main(int argc, char **argv) {
    if (argc < 2) return 2;
    setvbuf(stdout, NULL, _IONBF, 0);
    const bool gallery_only = argc >= 3 && strcmp(argv[2], "--gallery-regression") == 0;
    const bool title_only = argc == 3 && strcmp(argv[2], "--title-layout") == 0;
    const bool dialogue_only = argc == 5 && strcmp(argv[2], "--dialogue-alignment") == 0;
    const int font_px = dialogue_only ? atoi(argv[3]) : 16;
    const bool typing = dialogue_only && strcmp(argv[4], "typing") == 0;
    if (dialogue_only && font_px != 16 && font_px != 20) return 2;
    FILE *f = fopen(argv[1], "rb");
    if (!f) return 3;
    fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
    s_pack = malloc((size_t)n);
    if (!s_pack) return 4;
    if (fread(s_pack, 1, (size_t)n, f) != (size_t)n) return 5;
    fclose(f);
    s_pack_size = (size_t)n;

    lv_init();
    lv_display_t *disp = lv_display_create(320, 240);
    if (gallery_only || title_only || dialogue_only) {
        lv_display_set_buffers(disp, s_draw, NULL, sizeof(s_draw), LV_DISPLAY_RENDER_MODE_PARTIAL);
    } else {
        lv_display_set_buffers(disp, s_fb, NULL, sizeof(s_fb), LV_DISPLAY_RENDER_MODE_DIRECT);
    }
    lv_display_set_flush_cb(disp, flush_cb);
    lv_display_set_color_format(disp, LV_COLOR_FORMAT_RGB565);

    ginka_store_t store;
    ginka_store_init(&store, NULL, store_read, store_write, store_erase);
#ifdef GINKA_HOST_HEAP
    s_heap_before_app = host_heap_begin();
#endif
    if (dialogue_only) {
        ginka_settings_t settings = {.text_speed = typing, .font_size = font_px, .auto_speed = 1};
        gallery_check(ginka_store_save_settings(&store, &settings), "load dialogue test settings");
    }
    bool ok = ginka_app_init(s_pack, s_pack_size, &store);
    printf("init=%d\n", ok);
    if (dialogue_only) {
        gallery_check(ok, "pack opened for dialogue");
        pump(1);
        dialogue_alignment(typing, font_px);
        ginka_app_test_open_gallery();
        lv_deinit();
        free(s_pack);
        return 0;
    }
    if (title_only) {
        gallery_check(ok, "pack opened for title aspect fixture");
        pump(1);
        save_art_flush(lv_screen_active(), "title-fixture-initial");
        gallery_key(GINKA_KEY_UP, false);
        gallery_key(GINKA_KEY_UP, false);
        save_art_flush(lv_screen_active(), "title-fixture-extra-focus");
        return 0;
    }
    if (gallery_only) {
        gallery_check(ok, "pack opened");
        pump(1);
#ifdef GINKA_HOST_HEAP
        printf("host title heap peak above app init base=%zu B\n", host_heap_peak() - s_heap_before_app);
#endif
        gallery_regression();
        reader_pixels();
        reader_pagination();
        title_variants();
        if (argc == 5) {
            ginka_app_test_open_gallery();
            lv_obj_clean(lv_screen_active());
            synthetic_cover(argv[3], "marked-wide", 256, 144);
            synthetic_cover(argv[4], "marked-portrait", 160, 256);
        }
        ginka_app_test_open_gallery(); // Release the last opaque source before deleting LVGL.
        lv_deinit();
        free(s_pack);
        return 0;
    }
    pump(10);
    snapshot("title.ppm");

    ginka_app_test_key(GINKA_KEY_OK, false);
    pump(10);
    snapshot("reader.ppm");

    for (int i = 0; i < 12; ++i) ginka_app_test_key(GINKA_KEY_OK, false);
    pump(10);
    snapshot("reader_advance.ppm");

    ginka_app_test_save_slot(0);
    pump(5);
    ginka_app_test_show_slots(0);
    pump(5);
    snapshot("slots.ppm");

    ginka_app_test_show_settings();
    pump(5);
    snapshot("settings.ppm");

    ginka_app_test_key(GINKA_KEY_DOWN, false);
    ginka_app_test_key(GINKA_KEY_DOWN, false);
    ginka_app_test_key(GINKA_KEY_OK, false);
    pump(5);
    ginka_app_test_key(GINKA_KEY_OK, true);
    pump(5);
    ginka_app_test_show_menu();
    ginka_app_test_key(GINKA_KEY_OK, false);
    pump(10);
    snapshot("reader_20.ppm");

    ginka_app_test_show_routes();
    pump(5);
    snapshot("routes.ppm");

    ginka_app_test_show_chapters(0);
    pump(5);
    snapshot("chapters.ppm");

    ginka_app_test_show_menu();
    pump(10);
    snapshot("menu.ppm");

    ginka_app_test_start_chapter(ginka_hash_id("scn002__start"));
    pump(5);
    for (int i = 0; i < 118; ++i) ginka_app_test_key(GINKA_KEY_OK, false);
    pump(10);
    snapshot("choice.ppm");

    ginka_app_test_open_gallery();
    pump(10);
    snapshot("gallery.ppm");
    ginka_app_test_key(GINKA_KEY_OK, false);
    pump(10);
    snapshot("cg.ppm");

    ginka_app_test_start_chapter(ginka_hash_id("scn901__start"));
    pump(5);
    for (int i = 0; i < 5; ++i) ginka_app_test_key(GINKA_KEY_OK, false);
    pump(10);
    snapshot("end.ppm");

    ginka_app_test_show_cg(3, 0);
    pump(10);
    snapshot("cg_ev004a.ppm");

    free(s_pack);
    return 0;
}
