#include "ginka_app.h"

#include "ginka_fonts.h"
#include "ginka_image.h"
#include "ginka_text.h"
#include "misc/cache/instance/lv_image_cache.h"

#include "bsp_battery.h"
#include "bsp_display.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"

#include <stdatomic.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

static const char *TAG = "ginka";



#define C_BG 0x071426
#define C_PANEL 0x0B2038
#define C_PANEL2 0x102B49
#define C_CYAN 0x36D6F0
#define C_GOLD 0xF4C96A
#define C_WHITE 0xE8F4FF
#define C_MUTED 0x7C9AB8
#define C_RED 0xFF6B6B
#define C_GREEN 0x5FE0A0

#define GINKA_STAGE_W 320
#define GINKA_STAGE_H 180
#define GINKA_STAGE_MAX_IMAGES 16
#define GINKA_PAGE_MAX_IMAGES 8
#define GINKA_TEXT_PAGES 16
#define GINKA_READER_MAX_LINES 2
#define GINKA_FAST_BATCH_FRAMES 12
#define GINKA_CHAPTER_X 8
#define GINKA_CHAPTER_PAD 3
#define GINKA_READER_BATTERY_X 264
#define GINKA_TEXT_BUF 768
#define GINKA_GALLERY_PAGE_SIZE 4

typedef enum {
    PAGE_TITLE = 0,
    PAGE_READER,
    PAGE_CHOICE,
    PAGE_MENU,
    PAGE_SLOTS,
    PAGE_SETTINGS,
    PAGE_HISTORY,
    PAGE_ROUTES,
    PAGE_CHAPTERS,
    PAGE_GALLERY,
    PAGE_CG,
    PAGE_END,
    PAGE_ABOUT,
    PAGE_ERROR,
    PAGE_CONFIRM,
} ginka_page_t;

typedef struct {
    lv_obj_t *obj;
    lv_image_dsc_t dsc;
} ginka_img_t;

typedef struct {
    ginka_pack_t pack;
    ginka_state_t story;
    ginka_store_t store;
    ginka_settings_t settings;
    uint32_t progress;
    bool pack_ok;
    char error[128];

    ginka_page_t page;
    ginka_page_t return_page;
    ginka_page_t slots_return_page;
    int cursor;
    int page_index;
    int slot_role;
    int slot_page;
    int pending_slot;
    int pending_action;
    int route_filter;
    int chapter_page;
    int gallery_page;
    int gallery_group;
    int gallery_variant;
    bool gallery_failed;
    uint32_t battery_soc;

    ginka_text_page_t pages[GINKA_TEXT_PAGES];
    int page_count;
    const char *current_text;
    uint32_t current_text_len;
    char page_text[GINKA_TEXT_BUF];
    size_t page_text_len;
    bool typing;
    size_t typing_pos;
    uint32_t typing_due_ms;
    uint32_t auto_due_ms;
    bool fast_forward;
    const char *chapter_label;
    char gallery_caption[64];
    char toast_text[80];

    lv_obj_t *stage;
    lv_obj_t *speaker;
    lv_obj_t *speaker_plate;
    lv_obj_t *text;
    lv_obj_t *chapter_pill;
    lv_obj_t *battery;
    lv_obj_t *choice_title;
    lv_obj_t *choice_cards[3];
    uint32_t choice_card_count;
    lv_obj_t *gallery_cells[GINKA_GALLERY_PAGE_SIZE];
    lv_obj_t *gallery_error;
    lv_obj_t *title_rows[8];
    lv_obj_t *title_labels[8];
    bool has_save;

    ginka_image_t opaque_art;
    ginka_img_t stage_images[GINKA_STAGE_MAX_IMAGES];
    int stage_image_count;
    ginka_img_t page_images[GINKA_PAGE_MAX_IMAGES];
    int page_image_count;
} ginka_app_t;

static ginka_app_t s_app;
static atomic_bool s_fast_forward_held;

void ginka_app_set_fast_forward_held(bool held)
{
    atomic_store_explicit(&s_fast_forward_held, held, memory_order_relaxed);
}

static bool title_next_unlocked(void);
static bool title_after_unlocked(void);

static uint32_t now_ms(void)
{
    return (uint32_t)(esp_timer_get_time() / 1000ULL);
}

static int round_div(int num, int den)
{
    if (den == 0) return 0;
    if (num >= 0) return (num + den / 2) / den;
    return -((-num + den / 2) / den);
}

static int design_to_display(int value)
{
    return round_div(value * GINKA_STAGE_W, 432);
}


static lv_color_t color(uint32_t hex)
{
    return lv_color_hex(hex);
}

static lv_obj_t *make_obj(lv_obj_t *parent, int x, int y, int w, int h, uint32_t bg, uint32_t border)
{
    // lv_obj_create asserts on an allocation failure in the firmware build.
    lv_obj_t *obj = lv_obj_class_create_obj(&lv_obj_class, parent);
    if (!obj) return NULL;
    lv_obj_class_init_obj(obj);
    lv_obj_set_pos(obj, x, y);
    lv_obj_set_size(obj, w, h);
    lv_obj_set_style_radius(obj, 0, 0);
    lv_obj_set_style_pad_all(obj, 0, 0);
    lv_obj_set_style_bg_opa(obj, 255, 0);
    lv_obj_set_style_bg_color(obj, color(bg), 0);
    lv_obj_set_style_border_width(obj, border ? 1 : 0, 0);
    lv_obj_set_style_border_color(obj, color(border ? border : bg), 0);
    lv_obj_clear_flag(obj, LV_OBJ_FLAG_SCROLLABLE);
    return obj;
}

static lv_obj_t *make_label_widget(lv_obj_t *parent, const lv_font_t *font, uint32_t text_color,
                                   int x, int y, int w, int h)
{
    lv_obj_t *label = lv_label_create(parent);
    if (!label) return NULL;
    lv_obj_set_pos(label, x, y);
    lv_obj_set_size(label, w, h);
    lv_obj_set_style_text_font(label, font, 0);
    lv_obj_set_style_text_color(label, color(text_color), 0);
    lv_obj_set_style_text_line_space(label, 0, 0);
    lv_label_set_long_mode(label, LV_LABEL_LONG_CLIP);
    return label;
}

static lv_obj_t *make_label(lv_obj_t *parent, const char *text, const lv_font_t *font,
                            uint32_t text_color, int x, int y, int w, int h)
{
    lv_obj_t *label = make_label_widget(parent, font, text_color, x, y, w, h);
    if (label) lv_label_set_text(label, text ? text : "");
    return label;
}

// The gallery captions point to the pack, literals or the page's caption buffer.
static lv_obj_t *make_gallery_label(lv_obj_t *parent, const char *text, const lv_font_t *font,
                                   uint32_t text_color, int x, int y, int w, int h)
{
    lv_obj_t *label = make_label_widget(parent, font, text_color, x, y, w, h);
    if (label) lv_label_set_text_static(label, text);
    return label;
}

static void set_label_text(lv_obj_t *label, const char *text)
{
    if (label) lv_label_set_text(label, text ? text : "");
}

static void toast_timer_cb(lv_timer_t *timer)
{
    lv_obj_t *label = (lv_obj_t *)lv_timer_get_user_data(timer);
    if (label) lv_obj_delete(label);
}

static void toast(const char *message)
{
    if (!message) return;
    snprintf(s_app.toast_text, sizeof(s_app.toast_text), "%s", message);
    lv_obj_t *label = lv_label_create(lv_layer_top());
    if (!label) return;
    lv_label_set_text(label, s_app.toast_text);
    lv_obj_set_style_text_font(label, &ginka_font_16, 0);
    lv_obj_set_style_text_color(label, color(C_WHITE), 0);
    lv_obj_set_style_bg_color(label, color(C_PANEL2), 0);
    lv_obj_set_style_bg_opa(label, 235, 0);
    lv_obj_set_style_border_width(label, 1, 0);
    lv_obj_set_style_border_color(label, color(C_CYAN), 0);
    lv_obj_set_style_pad_all(label, 5, 0);
    lv_obj_align(label, LV_ALIGN_BOTTOM_MID, 0, -8);
    lv_timer_t *timer = lv_timer_create(toast_timer_cb, 1800, label);
    if (timer) lv_timer_set_repeat_count(timer, 1);
    lv_obj_fade_in(label, 120, 0);
}

static void clear_root(void)
{
    lv_obj_t *scr = lv_screen_active();
    if (!scr) return;
    if (s_app.gallery_error) lv_obj_add_flag(s_app.gallery_error, LV_OBJ_FLAG_HIDDEN);
    s_app.gallery_failed = false;
    lv_obj_clean(scr);
    ginka_image_release(&s_app.opaque_art);
    s_app.stage = NULL;
    s_app.speaker = NULL;
    s_app.speaker_plate = NULL;
    s_app.text = NULL;
    s_app.chapter_pill = NULL;
    s_app.battery = NULL;
    s_app.choice_title = NULL;
    for (int i = 0; i < 3; ++i) s_app.choice_cards[i] = NULL;
    for (int i = 0; i < 8; ++i) { s_app.title_rows[i] = NULL; s_app.title_labels[i] = NULL; }
    for (int i = 0; i < GINKA_GALLERY_PAGE_SIZE; ++i) s_app.gallery_cells[i] = NULL;
    s_app.choice_card_count = 0;
    s_app.stage_image_count = 0;
    s_app.page_image_count = 0;
}

#if (defined(ESP_PLATFORM) && !defined(GINKA_INLINE_STAGE_ART)) || defined(GINKA_HOST_STAGE_ART)
extern const uint8_t ginka_stage_art_start[] __asm__("ginka_stage_art_start");
extern const uint8_t ginka_stage_art_end[] __asm__("ginka_stage_art_end");

static bool mapped_stage_image(uint32_t file_index, lv_image_dsc_t *image)
{
    const uint8_t *art = ginka_stage_art_start;
    const size_t size = (size_t)(ginka_stage_art_end - art);
    const size_t header_size = 24;
    const size_t entry_size = 8;
    if (size < header_size || (uintptr_t)art % 4 != 0 ||
        memcmp(art, "GINKARG2", 8) != 0 || ginka_read_u64(art + 8) != s_app.pack.pack_id ||
        ginka_read_u32(art + 16) != s_app.pack.file_count ||
        ginka_read_u32(art + 20) != ginka_read_u32(s_app.pack.data + 200) ||
        file_index >= s_app.pack.file_count ||
        s_app.pack.file_count > (size - header_size) / entry_size) return false;

    const size_t data_start = header_size + s_app.pack.file_count * entry_size;
    const uint8_t *entry = art + header_size + file_index * entry_size;
    const uint32_t offset = ginka_read_u32(entry);
    const uint16_t width = ginka_read_u16(entry + 4);
    const uint16_t height = ginka_read_u16(entry + 6);
    const size_t stride = (size_t)width * 4;
    if (stride == 0 || stride > UINT16_MAX || height == 0 || offset < data_start ||
        offset > size || offset % 4 != 0 || height > (size - offset) / stride) return false;

    image->header.cf = LV_COLOR_FORMAT_ARGB8888;
    image->header.w = width;
    image->header.h = height;
    image->header.stride = (uint16_t)stride;
    image->data_size = (uint32_t)(stride * height);
    image->data = art + offset;
    return true;
}
#endif

static bool make_file_image(ginka_img_t *slot, lv_obj_t *parent, uint32_t file_index,
                            int x, int y, int display_width, bool stage)
{
    if (!slot || !parent) return false;
    ginka_file_t file;
    if (!ginka_pack_get_file(&s_app.pack, file_index, &file)) return false;
    if (slot->dsc.data) lv_image_cache_drop(&slot->dsc);
    memset(&slot->dsc, 0, sizeof(slot->dsc));
    slot->dsc.header.magic = LV_IMAGE_HEADER_MAGIC;
    slot->dsc.header.cf = LV_COLOR_FORMAT_RAW;
    slot->dsc.header.w = file.width;
    slot->dsc.header.h = file.height;
    slot->dsc.header.stride = 0;
    slot->dsc.data_size = file.size;
    slot->dsc.data = file.data;
    if (file.format == GINKA_FILE_BGRA8888) {
        slot->dsc.header.cf = LV_COLOR_FORMAT_ARGB8888;
        slot->dsc.header.stride = file.width * 4u;
    }
#if (defined(ESP_PLATFORM) && !defined(GINKA_INLINE_STAGE_ART)) || defined(GINKA_HOST_STAGE_ART)
    else if (stage && !mapped_stage_image(file_index, &slot->dsc)) {
        ESP_LOGE(TAG, "stage bitmap missing file=%u crc=%08x",
                 (unsigned)file_index, (unsigned)file.crc32);
        return false;
    }
#else
    (void)stage;
#endif
    slot->obj = lv_image_create(parent);
    if (!slot->obj) return false;
    lv_image_set_src(slot->obj, &slot->dsc);
    lv_image_set_antialias(slot->obj, true);
    const uint32_t width = slot->dsc.header.w;
    const uint32_t height = slot->dsc.header.h;
    const uint32_t scale = width ? ((uint32_t)display_width * 256u + width / 2u) / width : 256u;
    const int sw = (int)(width * scale / 256u);
    const int sh = (int)(height * scale / 256u);
    lv_obj_set_size(slot->obj, sw > 1 ? sw : 1, sh > 1 ? sh : 1);
    lv_obj_set_pos(slot->obj, x, y);
    lv_image_set_inner_align(slot->obj, LV_IMAGE_ALIGN_STRETCH);
    lv_obj_update_layout(slot->obj);
    return true;
}

static bool make_image(ginka_img_t *slot, lv_obj_t *parent, uint32_t asset_index,
                       int x, int y, int display_width)
{
    ginka_asset_t asset;
    return ginka_pack_get_asset(&s_app.pack, asset_index, &asset) &&
           make_file_image(slot, parent, asset.file_index, x, y, display_width, false);
}

static bool show_opaque_art(lv_obj_t *parent, uint32_t asset_index, int width, int height, bool cover)
{
    ginka_asset_t asset;
    ginka_file_t file;
    if (!ginka_pack_get_asset(&s_app.pack, asset_index, &asset) ||
        !ginka_pack_get_file(&s_app.pack, asset.file_index, &file)) return false;
    return ginka_image_prepare(&s_app.opaque_art, &file) &&
           ginka_image_show(parent, &s_app.opaque_art, width, height, cover) != NULL;
}

static const char *node_title(uint32_t node_index)
{
    ginka_node_t node;
    if (!ginka_pack_get_node(&s_app.pack, node_index, &node)) return "";
    return node.title;
}

static uint32_t saved_at_now(void)
{
    time_t t = time(NULL);
    if (t < 1700000000) return 0;
    return (uint32_t)t;
}

static void sync_progress(void)
{
    uint32_t next = s_app.progress | (s_app.story.progress & GINKA_PROGRESS_ALL);
    if (next == s_app.progress) return;
    s_app.progress = next;
    s_app.story.progress = next;
    if (s_app.store.write) ginka_store_save_progress(&s_app.store, next);
}

static void update_battery_label(void)
{
    if (!s_app.battery) return;
    int soc = bsp_battery_soc();
    if (soc < 0) {
        set_label_text(s_app.battery, "--");
    } else {
        char buf[16];
        snprintf(buf, sizeof(buf), "%d%%", soc);
        set_label_text(s_app.battery, buf);
    }
}





static ginka_img_t *next_stage_image(void)
{
    if (s_app.stage_image_count >= GINKA_STAGE_MAX_IMAGES) return NULL;
    return &s_app.stage_images[s_app.stage_image_count++];
}

static ginka_img_t *next_page_image(void)
{
    if (s_app.page_image_count >= GINKA_PAGE_MAX_IMAGES) return NULL;
    return &s_app.page_images[s_app.page_image_count++];
}

// The story uses frame indices relative to each node (including in saves).
static bool get_story_frame(uint32_t node_index, uint32_t frame_index, ginka_frame_t *frame)
{
    ginka_node_t node;
    return ginka_pack_get_node(&s_app.pack, node_index, &node) &&
           frame_index < node.frame_count &&
           ginka_pack_get_frame(&s_app.pack, node.first_frame + frame_index, frame);
}

static void render_stage(uint32_t node_index, uint32_t frame_index)
{
    if (!s_app.stage) return;
    lv_obj_clean(s_app.stage);
    s_app.stage_image_count = 0;
    lv_obj_set_style_bg_color(s_app.stage, color(0x000000), 0);
    lv_obj_set_style_bg_opa(s_app.stage, 255, 0);

    ginka_frame_t frame;
    if (!get_story_frame(node_index, frame_index, &frame)) return;
    if (frame.bg_asset != GINKA_PACK_NO_ASSET) {
        if (!show_opaque_art(s_app.stage, frame.bg_asset, GINKA_STAGE_W, GINKA_STAGE_H, true)) {
            ESP_LOGE(TAG, "stage artwork failed frame=%u asset=%u", (unsigned)frame_index,
                     (unsigned)frame.bg_asset);
        }
    } else {
        ginka_image_release(&s_app.opaque_art);
    }
    for (uint16_t i = 0; i < frame.sprite_count; ++i) {
        ginka_sprite_t sprite;
        ginka_asset_t asset;
        if (!ginka_pack_get_sprite(&s_app.pack, frame.sprite_first + i, &sprite)) continue;
        if (!ginka_pack_get_asset(&s_app.pack, sprite.asset, &asset)) continue;
        int left_design = 216 + round_div((int)sprite.x * 432, 1280) - (int)asset.design_w / 2;
        int top_design = (243 - (int)asset.design_h > 0 ? 243 - (int)asset.design_h : 0) +
                         round_div((int)sprite.y * 243, 720);
        int left = design_to_display(left_design);
        int top = design_to_display(top_design);
        ginka_img_t *body = next_stage_image();
        if (body) {
            make_file_image(body, s_app.stage, asset.file_index, left, top,
                            design_to_display((int)asset.design_w), true);
        }
        if (asset.patch_file != GINKA_PACK_NO_ASSET) {
            int px = left + design_to_display((int)asset.patch_x);
            int py = top + design_to_display((int)asset.patch_y);
            int pw = design_to_display((int)asset.patch_w);
            int ph = design_to_display((int)asset.patch_h);
            lv_obj_t *viewport = lv_obj_create(s_app.stage);
            lv_obj_set_pos(viewport, px, py);
            lv_obj_set_size(viewport, pw > 1 ? pw : 1, ph > 1 ? ph : 1);
            lv_obj_set_style_radius(viewport, 0, 0);
            lv_obj_set_style_pad_all(viewport, 0, 0);
            lv_obj_set_style_bg_opa(viewport, 0, 0);
            lv_obj_set_style_border_width(viewport, 0, 0);
            lv_obj_clear_flag(viewport, LV_OBJ_FLAG_SCROLLABLE);
            ginka_img_t *patch = next_stage_image();
            if (patch) {
                make_file_image(patch, viewport, asset.patch_file,
                           -design_to_display((int)asset.atlas_left),
                           -design_to_display((int)asset.atlas_top),
                           design_to_display((int)asset.atlas_w), true);
            }
        }
    }
    lv_obj_invalidate(s_app.stage);
}

static uint16_t font_advance(void *ctx, uint32_t codepoint)
{
    const lv_font_t *font = ctx;
    lv_font_glyph_dsc_t dsc;
    if (font && lv_font_get_glyph_dsc(font, &dsc, codepoint, 0)) {
        return (uint16_t)(dsc.adv_w > 0 ? dsc.adv_w : font->line_height / 2);
    }
    return codepoint < 0x80 ? 8 : (uint16_t)(font ? font->line_height : 16);
}

static const lv_font_t *body_font(void)
{
    return s_app.settings.font_size == 20 ? &ginka_font_20 : &ginka_font_16;
}

static void show_full_page_text(void)
{
    if (s_app.text) lv_label_set_text(s_app.text, s_app.page_text);
    s_app.typing = false;
    s_app.auto_due_ms = now_ms() + 2500u + (uint32_t)s_app.settings.auto_speed * 1500u;
}

static void load_text_page(int page_index)
{
    if (!s_app.current_text || page_index < 0 || page_index >= s_app.page_count) return;
    s_app.page_index = page_index;
    const lv_font_t *font = body_font();
    int n = ginka_text_render_page(s_app.current_text, &s_app.pages[page_index], font_advance, (void *)font,
                                   304, s_app.page_text, sizeof(s_app.page_text));
    if (n < 0) {
        s_app.page_text[0] = 0;
        s_app.page_text_len = 0;
    } else {
        s_app.page_text_len = (size_t)n;
    }
    if (s_app.text) lv_obj_set_style_text_font(s_app.text, body_font(), 0);
    if (s_app.fast_forward || s_app.settings.text_speed == 0 || s_app.page_text_len == 0) {
        show_full_page_text();
    } else {
        s_app.typing = true;
        s_app.typing_pos = 0;
        s_app.typing_due_ms = now_ms();
        if (s_app.text) lv_label_set_text(s_app.text, "");
    }
}

static void paginate_current_text(void)
{
    const lv_font_t *font = body_font();
    s_app.page_count = ginka_text_paginate(s_app.current_text ? s_app.current_text : "", font_advance, (void *)font,
                                           304, GINKA_READER_MAX_LINES, s_app.pages, GINKA_TEXT_PAGES);
    if (s_app.page_count <= 0) {
        s_app.pages[0].start = 0;
        s_app.pages[0].end = s_app.current_text_len;
        s_app.pages[0].lines = 1;
        s_app.page_count = 1;
    }
    load_text_page(0);
}

static void set_speaker(const char *name)
{
    if (!s_app.speaker || !s_app.speaker_plate) return;
    lv_label_set_text(s_app.speaker, name ? name : "");
    if (!name || !name[0]) {
        lv_obj_add_flag(s_app.speaker_plate, LV_OBJ_FLAG_HIDDEN);
        return;
    }
    lv_obj_remove_flag(s_app.speaker_plate, LV_OBJ_FLAG_HIDDEN);
    lv_obj_update_layout(s_app.speaker);
    int w = (int)lv_obj_get_self_width(s_app.speaker) + 16;
    if (w < 40) w = 40;
    if (w > 304) w = 304;
    lv_obj_set_width(s_app.speaker_plate, w);
    lv_obj_set_width(s_app.speaker, w > 16 ? w - 16 : 24);
}
static void set_chapter_title(const char *title)
{
    s_app.chapter_label = title;
    lv_obj_t *label = s_app.chapter_pill;
    if (!label) return;
    if (!title[0]) {
        lv_obj_add_flag(label, LV_OBJ_FLAG_HIDDEN);
        return;
    }
    lv_point_t text_size;
    lv_text_get_size(&text_size, title, lv_obj_get_style_text_font(label, LV_PART_MAIN),
                     lv_obj_get_style_text_letter_space(label, LV_PART_MAIN),
                     lv_obj_get_style_text_line_space(label, LV_PART_MAIN),
                     LV_COORD_MAX, LV_TEXT_FLAG_EXPAND);
    const int max_width = GINKA_READER_BATTERY_X - GINKA_CHAPTER_X - 8;
    lv_obj_set_width(label, LV_MIN(text_size.x + 2 * GINKA_CHAPTER_PAD, max_width));
    lv_label_set_text(label, title);
    lv_obj_remove_flag(label, LV_OBJ_FLAG_HIDDEN);
}

static void build_reader_shell(void)
{
    clear_root();
    lv_obj_t *scr = lv_screen_active();
    lv_obj_set_style_bg_color(scr, color(C_BG), 0);
    lv_obj_set_style_bg_opa(scr, 255, 0);

    s_app.stage = lv_obj_create(scr);
    lv_obj_set_pos(s_app.stage, 0, 0);
    lv_obj_set_size(s_app.stage, GINKA_STAGE_W, GINKA_STAGE_H);
    lv_obj_set_style_radius(s_app.stage, 0, 0);
    lv_obj_set_style_pad_all(s_app.stage, 0, 0);
    lv_obj_set_style_border_width(s_app.stage, 0, 0);
    lv_obj_set_style_bg_color(s_app.stage, color(0x000000), 0);
    lv_obj_set_style_bg_opa(s_app.stage, 255, 0);
    lv_obj_clear_flag(s_app.stage, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *panel = make_obj(scr, 0, 164, 320, 76, C_PANEL, C_CYAN);
    const int name_y = 164 - 20;
    s_app.speaker_plate = make_obj(scr, 8, name_y, 240, 20, C_PANEL2, 0);
    lv_obj_set_style_radius(s_app.speaker_plate, 6, 0);
    s_app.speaker = make_label(s_app.speaker_plate, "", &ginka_font_16, C_GOLD, 6, 0, 228, 20);
    ESP_LOGI(TAG, "name y=%d h=%d panel_top=%d overlap=%d", name_y, 20, 164, (name_y + 20 > 164) ? (name_y + 20 - 164) : 0);
    s_app.text = make_label(panel, "", &ginka_font_16, C_WHITE, 8, 8, 304, 50);
    lv_label_set_long_mode(s_app.text, LV_LABEL_LONG_CLIP);

    s_app.chapter_pill = make_label(scr, "", &ginka_font_16, C_WHITE, GINKA_CHAPTER_X, 4, 0, 22);
    lv_label_set_long_mode(s_app.chapter_pill, LV_LABEL_LONG_DOT);
    lv_obj_set_style_bg_color(s_app.chapter_pill, color(C_PANEL), 0);
    lv_obj_set_style_bg_opa(s_app.chapter_pill, 205, 0);
    lv_obj_set_style_pad_all(s_app.chapter_pill, GINKA_CHAPTER_PAD, 0);
    s_app.battery = make_label(scr, "", &ginka_font_16, C_MUTED, GINKA_READER_BATTERY_X, 4, 48, 22);
    lv_obj_set_style_text_align(s_app.battery, LV_TEXT_ALIGN_RIGHT, 0);
    update_battery_label();
}

static void build_error_page(const char *message);
static void build_title_page(void);
static void show_gallery_failure(void);
static void stop_reader_modes(void)
{
    s_app.fast_forward = false;
    if (s_app.settings.auto_enabled) {
        s_app.settings.auto_enabled = 0;
        ginka_store_save_settings(&s_app.store, &s_app.settings);
    }
}

static void build_choice_page(const ginka_location_t *loc);
static void build_end_page(const char *title, const char *detail, ginka_page_t back_page);

static void render_current(void)
{
    if (!s_app.pack_ok) {
        build_error_page(s_app.error);
        return;
    }
    ginka_location_t loc;
    ginka_story_result_t r = ginka_story_locate(&s_app.pack, &s_app.story, &loc);
    if (r != GINKA_STORY_OK) {
        snprintf(s_app.error, sizeof(s_app.error), "%s", loc.error ? loc.error : ginka_story_result_str(r));
        build_error_page(s_app.error);
        return;
    }
    sync_progress();
    if (loc.type == GINKA_LOC_CHOICE) {
        s_app.cursor = 0;
        build_choice_page(&loc);
        return;
    }
    if (loc.type == GINKA_LOC_END) {
        const char *end_title = node_title(loc.node);
        const bool dev_cutoff = ginka_pack_find_node(&s_app.pack, ginka_hash_id("@cut")) == (int32_t)loc.node;
        if (dev_cutoff || strstr(end_title, "未包含") != NULL) {
            build_end_page(dev_cutoff ? "开发切片结束" : end_title,
                           "当前开发切片未包含该篇章；完整内容请使用全内容包。", PAGE_TITLE);
        } else {
            build_end_page("故事 · 完结", "本阶段剧情已阅读完毕。已解锁的后续篇章可在标题页进入。", PAGE_TITLE);
        }
        return;
    }
    if (loc.type == GINKA_LOC_CHAPTER_END) {
        build_end_page("章节试读结束", "目录试读不会解锁新篇章进度。", PAGE_CHAPTERS);
        return;
    }
    if (loc.type != GINKA_LOC_TEXT) {
        build_error_page(loc.error ? loc.error : "剧情状态错误");
        return;
    }

    ginka_frame_t frame;
    if (!get_story_frame(loc.node, loc.frame, &frame)) {
        build_error_page("剧情文本下标无效");
        return;
    }
    s_app.page = PAGE_READER;
    s_app.current_text = frame.text;
    s_app.current_text_len = frame.text_len;
    // The choice page has its own stage but no dialogue label.
    if (!s_app.text) {
        build_reader_shell();
    }
    set_speaker(frame.speaker);
    set_chapter_title(node_title(loc.node));
    render_stage(loc.node, loc.frame);
    paginate_current_text();
}

static void build_choice_page(const ginka_location_t *loc)
{
    s_app.page = PAGE_CHOICE;
    s_app.cursor = 0;
    clear_root();
    lv_obj_t *scr = lv_screen_active();
    lv_obj_set_style_bg_color(scr, color(C_BG), 0);
    lv_obj_set_style_bg_opa(scr, 255, 0);

    s_app.stage = lv_obj_create(scr);
    lv_obj_set_pos(s_app.stage, 0, 0);
    lv_obj_set_size(s_app.stage, GINKA_STAGE_W, GINKA_STAGE_H);
    lv_obj_set_style_radius(s_app.stage, 0, 0);
    lv_obj_set_style_pad_all(s_app.stage, 0, 0);
    lv_obj_set_style_border_width(s_app.stage, 0, 0);
    lv_obj_set_style_bg_color(s_app.stage, color(0x000000), 0);
    lv_obj_set_style_bg_opa(s_app.stage, 255, 0);
    lv_obj_clear_flag(s_app.stage, LV_OBJ_FLAG_SCROLLABLE);
    if (loc->stage_node < s_app.pack.node_count) render_stage(loc->stage_node, loc->stage_frame);

    lv_obj_t *shade = make_obj(scr, 0, 0, 320, 240, C_BG, 0);
    lv_obj_set_style_bg_opa(shade, 185, 0);
    lv_obj_t *title = make_label(scr, "请选择下一步", &ginka_font_20, C_GOLD, 12, 8, 296, 28);
    lv_obj_set_style_text_align(title, LV_TEXT_ALIGN_CENTER, 0);
    s_app.choice_title = title;
    for (uint32_t i = 0; i < loc->choice_count && i < 3; ++i) {
        ginka_choice_t choice;
        if (!ginka_pack_get_choice(&s_app.pack, loc->choice_first + i, &choice)) continue;
        int y = 48 + (int)i * 54;
        lv_obj_t *card = make_obj(scr, 8, y, 304, 44, C_PANEL2, (int)i == s_app.cursor ? C_GOLD : C_MUTED);
        if (i < 3) s_app.choice_cards[i] = card;
        s_app.choice_card_count = i + 1;
        lv_obj_t *label = make_label(card, choice.text, &ginka_font_16, C_WHITE, 10, 6, 284, 32);
        lv_label_set_long_mode(label, LV_LABEL_LONG_WRAP);
    }
    lv_obj_t *hint = make_label(scr, "上/下选择 · OK 确认 · 长按OK 菜单", &ginka_font_16, C_MUTED, 8, 214, 304, 22);
    lv_obj_set_style_text_align(hint, LV_TEXT_ALIGN_CENTER, 0);
}

static void update_title_selection(void)
{
#ifdef GINKA_INPUT_DIAG
    ESP_LOGI(TAG, "diag title cursor=%d", s_app.cursor);
#endif
    bool enabled[8] = {true, s_app.has_save, title_next_unlocked(), title_after_unlocked(), true, true, true, true};
    for (int i = 0; i < 8; ++i) {
        if (!s_app.title_rows[i]) continue;
        lv_obj_set_style_border_width(s_app.title_rows[i], i == s_app.cursor ? 1 : 0, 0);
        lv_obj_set_style_border_color(s_app.title_rows[i], color(i == s_app.cursor ? C_GOLD : 0), 0);
        lv_obj_set_style_bg_opa(s_app.title_rows[i], i == s_app.cursor ? 235 : 0, 0);
        if (s_app.title_labels[i]) {
            lv_obj_set_style_text_color(s_app.title_labels[i], color(enabled[i] ? (i == s_app.cursor ? C_GOLD : C_WHITE) : C_MUTED), 0);
        }
    }
}
static void update_choice_selection(void)
{
    for (uint32_t i = 0; i < s_app.choice_card_count && i < 3; ++i) {
        if (s_app.choice_cards[i]) {
            lv_obj_set_style_border_color(s_app.choice_cards[i], color((int)i == s_app.cursor ? C_GOLD : C_MUTED), 0);
        }
    }
}

static void reader_advance(void)
{
    if (s_app.page != PAGE_READER) return;
    if (s_app.typing) {
        show_full_page_text();
        return;
    }
    if (s_app.page_index + 1 < s_app.page_count) {
        load_text_page(s_app.page_index + 1);
        return;
    }
    ginka_location_t loc;
    ginka_story_result_t r = ginka_story_advance(&s_app.pack, &s_app.story, &loc);
    if (r != GINKA_STORY_OK) {
        snprintf(s_app.error, sizeof(s_app.error), "%s", loc.error ? loc.error : ginka_story_result_str(r));
        build_error_page(s_app.error);
        return;
    }
    render_current();
    if (s_app.page != PAGE_READER) stop_reader_modes();
}

static void reader_back(void)
{
    s_app.fast_forward = false;
    stop_reader_modes();
    if (s_app.page != PAGE_READER) return;
    if (s_app.typing) {
        show_full_page_text();
        return;
    }
    if (s_app.page_index > 0) {
        load_text_page(s_app.page_index - 1);
        return;
    }
    ginka_location_t loc;
    ginka_story_result_t r = ginka_story_previous(&s_app.pack, &s_app.story, &loc);
    if (r != GINKA_STORY_OK) {
        snprintf(s_app.error, sizeof(s_app.error), "%s", loc.error ? loc.error : ginka_story_result_str(r));
        build_error_page(s_app.error);
        return;
    }
    render_current();
}

static bool title_next_unlocked(void)
{
    return (s_app.progress & GINKA_PROGRESS_START) != 0;
}

static bool title_after_unlocked(void)
{
    return (s_app.progress & GINKA_PROGRESS_NEXT) != 0;
}

static void build_about_page(void)
{
    s_app.page = PAGE_ABOUT;
    clear_root();
    lv_obj_t *scr = lv_screen_active();
    lv_obj_set_style_bg_color(scr, color(C_BG), 0);
    lv_obj_set_style_bg_opa(scr, 255, 0);
    make_label(scr, "GINKA · 作品信息", &ginka_font_20, C_GOLD, 12, 8, 296, 28);
    lv_obj_t *box = make_obj(scr, 8, 42, 304, 168, C_PANEL, C_CYAN);
    lv_obj_t *label = make_label(box, "", &ginka_font_16, C_WHITE, 8, 6, 288, 156);
    lv_label_set_long_mode(label, LV_LABEL_LONG_WRAP);
    char text[512];
    snprintf(text, sizeof(text),
             "GINKA · FoloToy AI Passport\n"
             "%s\n"
             "上游 commit 300318d\n"
             "包 ID %016llx\n"
             "视野 %ux%u · 字体 16/20px\n"
             "%u 章 · CG 32组134差分。\n"
             "音视频/OP/ED/voice：源缺失 GATE，未伪造。",
             s_app.pack.view_w == 160 ? "全剧情图文 · 160×90 实验档" : "开发切片 r1 · 非最终内容包",
             (unsigned long long)s_app.pack.pack_id, (unsigned)s_app.pack.view_w,
             (unsigned)s_app.pack.view_h, (unsigned)s_app.pack.chapter_count);
    lv_label_set_text(label, text);
    make_label(scr, "长按 OK 返回标题", &ginka_font_16, C_MUTED, 12, 216, 296, 20);
}

static void build_error_page(const char *message)
{
    s_app.page = PAGE_ERROR;
    stop_reader_modes();
    clear_root();
    lv_obj_t *scr = lv_screen_active();
    lv_obj_set_style_bg_color(scr, color(C_BG), 0);
    lv_obj_set_style_bg_opa(scr, 255, 0);
    make_label(scr, "无法继续", &ginka_font_20, C_RED, 12, 18, 296, 30);
    lv_obj_t *box = make_obj(scr, 8, 58, 304, 132, C_PANEL, C_RED);
    lv_obj_t *label = make_label(box, message ? message : "未知错误", &ginka_font_16, C_WHITE, 8, 8, 288, 116);
    lv_label_set_long_mode(label, LV_LABEL_LONG_WRAP);
    make_label(scr, s_app.pack_ok ? "长按 OK 返回标题" : "包校验失败，请重新生成内容包", &ginka_font_16, C_MUTED, 12, 212, 296, 20);
}

static void build_end_page(const char *title, const char *detail, ginka_page_t back_page)
{
    s_app.page = PAGE_END;
    stop_reader_modes();
    s_app.return_page = back_page;
    clear_root();
    lv_obj_t *scr = lv_screen_active();
    lv_obj_set_style_bg_color(scr, color(C_BG), 0);
    lv_obj_set_style_bg_opa(scr, 255, 0);
    lv_obj_t *box = make_obj(scr, 16, 40, 288, 140, C_PANEL, C_CYAN);
    lv_obj_t *t = make_label(box, title ? title : "故事 · 完结", &ginka_font_20, C_GOLD, 10, 12, 268, 32);
    lv_obj_set_style_text_align(t, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_t *d = make_label(box, detail ? detail : "", &ginka_font_16, C_WHITE, 10, 54, 268, 70);
    lv_label_set_long_mode(d, LV_LABEL_LONG_WRAP);
    char progress[96];
    snprintf(progress, sizeof(progress), "本篇 %s · NEXT %s · AFTER %s",
             (s_app.progress & GINKA_PROGRESS_START) ? "已解锁" : "未解锁",
             (s_app.progress & GINKA_PROGRESS_NEXT) ? "已解锁" : "未解锁",
             (s_app.progress & GINKA_PROGRESS_AFTER) ? "已解锁" : "未解锁");
    make_label(scr, progress, &ginka_font_16, C_MUTED, 16, 190, 288, 20);
    make_label(scr, "OK 返回", &ginka_font_16, C_CYAN, 16, 214, 288, 20);
}

static const char *title_bg_id(void)
{
    if ((s_app.progress & (GINKA_PROGRESS_NEXT | GINKA_PROGRESS_AFTER)) != 0) return "ui.title.bg3";
    if ((s_app.progress & GINKA_PROGRESS_START) != 0) return "ui.title.bg2";
    return "ui.title.bg1";
}

static void build_title_page(void)
{
    s_app.page = PAGE_TITLE;
    stop_reader_modes();
    clear_root();
    lv_obj_t *scr = lv_screen_active();
    lv_obj_set_style_bg_color(scr, color(C_BG), 0);
    lv_obj_set_style_bg_opa(scr, 255, 0);

    lv_display_t *display = lv_obj_get_display(scr);
    const int viewport_w = lv_display_get_horizontal_resolution(display);
    const int viewport_h = lv_display_get_vertical_resolution(display);
    int32_t bg_index = ginka_pack_find_asset(&s_app.pack, ginka_hash_id(title_bg_id()));
    if (bg_index >= 0 && !show_opaque_art(scr, (uint32_t)bg_index, viewport_w, viewport_h, false)) {
        ESP_LOGE(TAG, "title artwork failed asset=%d", (int)bg_index);
    }
    lv_obj_t *left = make_obj(scr, 0, 0, 172, 240, C_BG, 0);
    if (!left) goto failed;
    lv_obj_set_style_bg_opa(left, 208, 0);

    int32_t logo_index = ginka_pack_find_asset(&s_app.pack, ginka_hash_id("ui.title.logo"));
    if (logo_index >= 0) {
        ginka_img_t *logo = next_page_image();
        if (logo) make_image(logo, scr, (uint32_t)logo_index, 8, 6, 140);
    }

    bool has_save = false;
    ginka_store_any_slot(&s_app.store, &s_app.pack, &has_save);
    const char *items[8] = {"开始游戏", "继续阅读", "NEXT 篇章", "AFTER 篇章", "读取进度", "系统设置", "EXTRA 鉴赏", "作品信息"};
    bool enabled[8] = {true, s_app.has_save, title_next_unlocked(), title_after_unlocked(), true, true, true, true};
    if (s_app.cursor < 0 || s_app.cursor >= 8) s_app.cursor = 0;
    for (int i = 0; i < 8; ++i) {
        int y = 54 + i * 21;
        lv_obj_t *row = make_obj(scr, 6, y, 160, 20, (i == s_app.cursor) ? C_PANEL2 : C_BG, (i == s_app.cursor) ? C_GOLD : 0);
        if (!row) goto failed;
        lv_obj_set_style_bg_opa(row, (i == s_app.cursor) ? 235 : 0, 0);
        lv_obj_t *label = make_label(row, items[i], &ginka_font_16, enabled[i] ? (i == s_app.cursor ? C_GOLD : C_WHITE) : C_MUTED, 6, 0, 150, 20);
        if (!label) goto failed;
        s_app.title_rows[i] = row;
        s_app.title_labels[i] = label;
    }
    if (make_label(scr, "OK 进入 · 上/下选择", &ginka_font_16, C_MUTED, 6, 224, 160, 14)) return;
failed:
    show_gallery_failure();
}


static void build_menu_page(void)
{
    s_app.page = PAGE_MENU;
    stop_reader_modes();
#ifdef GINKA_INPUT_DIAG
    ESP_LOGI(TAG, "diag menu cursor=%d", s_app.cursor);
#endif
    clear_root();
    lv_obj_t *scr = lv_screen_active();
    lv_obj_set_style_bg_color(scr, color(C_BG), 0);
    lv_obj_set_style_bg_opa(scr, 255, 0);
    make_label(scr, "GINKA · SYSTEM", &ginka_font_20, C_CYAN, 10, 6, 300, 26);
    make_label(scr, s_app.chapter_label[0] ? s_app.chapter_label : "阅读中", &ginka_font_16, C_MUTED, 190, 8, 120, 22);
    lv_obj_set_style_text_align(lv_obj_get_child(scr, 1), LV_TEXT_ALIGN_RIGHT, 0);

    char auto_label[32];
    snprintf(auto_label, sizeof(auto_label), "自动播放：%s", s_app.settings.auto_enabled ? "开" : "关");
    const char *items[8] = {"保存进度", "读取进度", auto_label, "历史记录", "章节目录", "CG 鉴赏", "系统设置", "返回游戏"};
    if (s_app.cursor < 0 || s_app.cursor >= 8) s_app.cursor = 7;
    for (int i = 0; i < 8; ++i) {
        int col = i % 2;
        int row = i / 2;
        int x = 8 + col * 156;
        int y = 38 + row * 46;
        lv_obj_t *card = make_obj(scr, x, y, 148, 40, C_PANEL, i == s_app.cursor ? C_GOLD : C_MUTED);
        lv_obj_t *label = make_label(card, items[i], &ginka_font_16, i == s_app.cursor ? C_GOLD : C_WHITE, 8, 8, 132, 24);
        lv_label_set_long_mode(label, LV_LABEL_LONG_WRAP);
    }
    make_label(scr, "OK 选择 · 长按OK 返回阅读", &ginka_font_16, C_MUTED, 8, 220, 304, 18);
}

static void build_settings_page(void)
{
    s_app.page = PAGE_SETTINGS;
    stop_reader_modes();
    clear_root();
    lv_obj_t *scr = lv_screen_active();
    lv_obj_set_style_bg_color(scr, color(C_BG), 0);
    lv_obj_set_style_bg_opa(scr, 255, 0);
    make_label(scr, "GINKA · 设置", &ginka_font_20, C_CYAN, 10, 6, 300, 26);
    char rows[5][48];
    snprintf(rows[0], sizeof(rows[0]), "文字速度：%s", s_app.settings.text_speed ? "逐字" : "即时");
    snprintf(rows[1], sizeof(rows[1]), "自动速度：%s", s_app.settings.auto_speed == 0 ? "慢" : (s_app.settings.auto_speed == 1 ? "中" : "快"));
    snprintf(rows[2], sizeof(rows[2]), "字号：%dpx", s_app.settings.font_size);
    snprintf(rows[3], sizeof(rows[3]), "自动播放：%s", s_app.settings.auto_enabled ? "开" : "关");
    snprintf(rows[4], sizeof(rows[4]), "返回");
    if (s_app.cursor < 0 || s_app.cursor >= 5) s_app.cursor = 0;
    for (int i = 0; i < 5; ++i) {
        int y = 40 + i * 36;
        lv_obj_t *row = make_obj(scr, 8, y, 304, 32, C_PANEL, i == s_app.cursor ? C_GOLD : C_MUTED);
        make_label(row, rows[i], &ginka_font_16, i == s_app.cursor ? C_GOLD : C_WHITE, 10, 4, 284, 24);
    }
    make_label(scr, "OK 切换/返回 · 长按OK 返回", &ginka_font_16, C_MUTED, 8, 222, 304, 16);
}

static void save_settings(void)
{
    ginka_store_save_settings(&s_app.store, &s_app.settings);
}

static void build_slots_page(void)
{
    s_app.page = PAGE_SLOTS;
    stop_reader_modes();
#ifdef GINKA_INPUT_DIAG
    ESP_LOGI(TAG, "diag slots cursor=%d", s_app.cursor);
#endif
    clear_root();
    lv_obj_t *scr = lv_screen_active();
    lv_obj_set_style_bg_color(scr, color(C_BG), 0);
    lv_obj_set_style_bg_opa(scr, 255, 0);
    char head[48];
    snprintf(head, sizeof(head), "%s · %d/8", s_app.slot_role ? "读取" : "保存", s_app.slot_page + 1);
    make_label(scr, head, &ginka_font_20, C_CYAN, 10, 4, 300, 24);
    const char *rows[7];
    char rowbuf[7][64];
    rows[0] = "‹ 上一页";
    rows[5] = "下一页 ›";
    rows[6] = "返回菜单";
    for (int i = 0; i < 4; ++i) {
        uint32_t slot = (uint32_t)(s_app.slot_page * 4 + i);
        ginka_checkpoint_t cp;
        char preview[GINKA_PREVIEW_SIZE];
        uint32_t saved_at = 0;
        bool occupied = false;
        ginka_save_result_t sr = GINKA_SAVE_OK;
        bool ok = ginka_store_read_slot(&s_app.store, slot, &s_app.pack, &cp, preview, &saved_at, &occupied, &sr);
        if (!occupied) {
            snprintf(rowbuf[i + 1], sizeof(rowbuf[i + 1]), "NO.%02u  空栏位", (unsigned)(slot + 1));
        } else if (!ok) {
            snprintf(rowbuf[i + 1], sizeof(rowbuf[i + 1]), "NO.%02u  存档无法读取", (unsigned)(slot + 1));
        } else {
            int32_t node = ginka_pack_find_node(&s_app.pack, cp.node_hash);
            const char *title = node >= 0 ? node_title((uint32_t)node) : "存档";
            snprintf(rowbuf[i + 1], sizeof(rowbuf[i + 1]), "NO.%02u  %s  %s", (unsigned)(slot + 1), title, preview);
        }
        rows[i + 1] = rowbuf[i + 1];
    }
    if (s_app.cursor < 0 || s_app.cursor >= 7) s_app.cursor = 1;
    for (int i = 0; i < 7; ++i) {
        int y = 30 + i * 27;
        lv_obj_t *row = make_obj(scr, 6, y, 308, 24, C_PANEL, i == s_app.cursor ? C_GOLD : C_MUTED);
        lv_obj_t *label = make_label(row, rows[i], &ginka_font_16, i == s_app.cursor ? C_GOLD : C_WHITE, 6, 0, 296, 24);
        lv_label_set_long_mode(label, LV_LABEL_LONG_DOT);
    }
    make_label(scr, "OK 选择 · 长按OK 删除存档", &ginka_font_16, C_MUTED, 6, 222, 308, 14);
}

static void build_confirm_page(int action, int slot, const char *title, const char *detail)
{
    s_app.page = PAGE_CONFIRM;
    s_app.pending_action = action;
    s_app.pending_slot = slot;
    clear_root();
    lv_obj_t *scr = lv_screen_active();
    lv_obj_set_style_bg_color(scr, color(C_BG), 0);
    lv_obj_set_style_bg_opa(scr, 255, 0);
    lv_obj_t *box = make_obj(scr, 16, 46, 288, 124, C_PANEL, C_GOLD);
    lv_obj_t *t = make_label(box, title, &ginka_font_20, C_GOLD, 10, 10, 268, 30);
    lv_obj_set_style_text_align(t, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_t *d = make_label(box, detail, &ginka_font_16, C_WHITE, 10, 48, 268, 64);
    lv_label_set_long_mode(d, LV_LABEL_LONG_WRAP);
    make_label(scr, "OK 确认 · 长按OK 取消", &ginka_font_16, C_MUTED, 16, 186, 288, 20);
}

static void build_history_page(void)
{
    s_app.page = PAGE_HISTORY;
    stop_reader_modes();
    clear_root();
    lv_obj_t *scr = lv_screen_active();
    lv_obj_set_style_bg_color(scr, color(C_BG), 0);
    lv_obj_set_style_bg_opa(scr, 255, 0);
    make_label(scr, "GINKA · 历史记录", &ginka_font_20, C_CYAN, 10, 4, 300, 24);
    lv_obj_t *list = lv_obj_create(scr);
    lv_obj_set_pos(list, 6, 30);
    lv_obj_set_size(list, 308, 190);
    lv_obj_set_style_bg_color(list, color(C_PANEL), 0);
    lv_obj_set_style_bg_opa(list, 255, 0);
    lv_obj_set_style_border_width(list, 1, 0);
    lv_obj_set_style_border_color(list, color(C_CYAN), 0);
    lv_obj_set_style_pad_all(list, 4, 0);
    lv_obj_set_style_radius(list, 0, 0);
    lv_obj_set_scroll_dir(list, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(list, LV_SCROLLBAR_MODE_AUTO);
    int y = 0;
    int count = 0;
    int32_t cur_node = -1;
    uint32_t cur_frame = 0;
    ginka_location_t loc;
    if (ginka_story_locate(&s_app.pack, &s_app.story, &loc) == GINKA_STORY_OK && loc.type == GINKA_LOC_TEXT) {
        cur_node = (int32_t)loc.node;
        cur_frame = loc.frame;
    }
    for (int i = (int)s_app.story.history_count - 1; i >= 0; --i) {
        ginka_checkpoint_t *cp = &s_app.story.history[i];
        int32_t node = ginka_pack_find_node(&s_app.pack, cp->node_hash);
        if (node < 0) continue;
        ginka_node_t node_meta;
        uint32_t frame_index = cp->frame;
        if (ginka_pack_get_node(&s_app.pack, (uint32_t)node, &node_meta) && frame_index >= node_meta.frame_count) {
            node = ginka_pack_find_node(&s_app.pack, cp->last_text_node_hash);
            if (node < 0) continue;
            frame_index = cp->last_text_frame;
        }
        ginka_frame_t frame;
        if (!get_story_frame((uint32_t)node, frame_index, &frame)) continue;
        lv_obj_t *sp = make_label(list, frame.speaker, &ginka_font_16, C_GOLD, 4, y, 292, 20);
        (void)sp;
        lv_obj_t *tx = make_label(list, frame.text, &ginka_font_16, C_WHITE, 4, y + 18, 292, 24);
        lv_label_set_long_mode(tx, LV_LABEL_LONG_DOT);
        y += 44;
        count++;
    }
    if (cur_node >= 0) {
        ginka_frame_t frame;
        if (get_story_frame((uint32_t)cur_node, cur_frame, &frame)) {
            lv_obj_t *sp = make_label(list, frame.speaker, &ginka_font_16, C_CYAN, 4, y, 292, 20);
            (void)sp;
            lv_obj_t *tx = make_label(list, frame.text, &ginka_font_16, C_WHITE, 4, y + 18, 292, 24);
            lv_label_set_long_mode(tx, LV_LABEL_LONG_DOT);
            y += 44;
            count++;
        }
    }
    if (count == 0) make_label(list, "还没有可回看的文本", &ginka_font_16, C_MUTED, 4, 4, 292, 22);
    lv_obj_set_height(list, 190);
    make_label(scr, "上/下滚动 · OK 返回", &ginka_font_16, C_MUTED, 6, 222, 308, 14);
}


static const char *route_name(int route)
{
    switch (route) {
    case 0: return "本篇剧情";
    case 1: return "NEXT 篇章";
    case 2: return "分支结局";
    case 3: return "AFTER";
    default: return "其他";
    }
}

static int chapters_for_route(int route)
{
    int count = 0;
    for (uint32_t i = 0; i < s_app.pack.chapter_count; ++i) {
        ginka_chapter_t ch;
        if (ginka_pack_get_chapter(&s_app.pack, i, &ch) && ch.route == route) count++;
    }
    return count;
}

static void build_routes_page(void)
{
    s_app.page = PAGE_ROUTES;
    stop_reader_modes();
    clear_root();
    lv_obj_t *scr = lv_screen_active();
    lv_obj_set_style_bg_color(scr, color(C_BG), 0);
    lv_obj_set_style_bg_opa(scr, 255, 0);
    make_label(scr, "GINKA · 章节目录", &ginka_font_20, C_CYAN, 10, 6, 300, 26);
    if (s_app.cursor < 0 || s_app.cursor >= 5) s_app.cursor = 0;
    for (int i = 0; i < 5; ++i) {
        int y = 44 + i * 36;
        char text[64];
        if (i < 4) {
            int count = chapters_for_route(i);
            snprintf(text, sizeof(text), "%s  (%d 章)", route_name(i), count);
        } else {
            snprintf(text, sizeof(text), "返回菜单");
        }
        lv_obj_t *row = make_obj(scr, 8, y, 304, 32, C_PANEL, i == s_app.cursor ? C_GOLD : C_MUTED);
        make_label(row, text, &ginka_font_16, i == s_app.cursor ? C_GOLD : C_WHITE, 10, 4, 284, 24);
    }
    make_label(scr, "章节试读不会改变主线解锁进度", &ginka_font_16, C_MUTED, 8, 226, 304, 14);
}

static void build_chapters_page(void)
{
    s_app.page = PAGE_CHAPTERS;
    stop_reader_modes();
    clear_root();
    lv_obj_t *scr = lv_screen_active();
    lv_obj_set_style_bg_color(scr, color(C_BG), 0);
    lv_obj_set_style_bg_opa(scr, 255, 0);
    int route = s_app.route_filter;
    int total = chapters_for_route(route);
    int pages = total > 0 ? (total + 3) / 4 : 1;
    if (s_app.chapter_page >= pages) s_app.chapter_page = pages - 1;
    if (s_app.chapter_page < 0) s_app.chapter_page = 0;
    char head[64];
    snprintf(head, sizeof(head), "%s · %d/%d", route_name(route), s_app.chapter_page + 1, pages);
    make_label(scr, head, &ginka_font_20, C_CYAN, 10, 4, 300, 24);
    const char *rows[7];
    char rowbuf[4][64];
    rows[0] = "‹ 上一页";
    rows[5] = "下一页 ›";
    rows[6] = "返回目录";
    int idx = s_app.chapter_page * 4;
    int slot = 0;
    for (uint32_t i = 0; i < s_app.pack.chapter_count && slot < 4; ++i) {
        ginka_chapter_t ch;
        if (!ginka_pack_get_chapter(&s_app.pack, i, &ch) || ch.route != route) continue;
        if (idx > 0) { idx--; continue; }
        snprintf(rowbuf[slot], sizeof(rowbuf[slot]), "%s", ch.title);
        rows[slot + 1] = rowbuf[slot];
        slot++;
    }
    for (int i = slot; i < 4; ++i) rows[i + 1] = "（本页无章节）";
    if (s_app.cursor < 0 || s_app.cursor >= 7) s_app.cursor = 1;
    for (int i = 0; i < 7; ++i) {
        int y = 30 + i * 27;
        lv_obj_t *row = make_obj(scr, 6, y, 308, 24, C_PANEL, i == s_app.cursor ? C_GOLD : C_MUTED);
        lv_obj_t *label = make_label(row, rows[i], &ginka_font_16, i == s_app.cursor ? C_GOLD : C_WHITE, 6, 0, 296, 24);
        lv_label_set_long_mode(label, LV_LABEL_LONG_DOT);
    }
    make_label(scr, "OK 试读 · 长按OK 返回", &ginka_font_16, C_MUTED, 6, 224, 308, 12);
}

static bool gallery_openable(int index, ginka_gallery_group_t *group)
{
    return index >= 0 && ginka_pack_get_gallery_group(&s_app.pack, (uint32_t)index, group) &&
           group->variant_count > 0;
}

static int gallery_find(int index, int direction, bool wrap)
{
    const int count = (int)s_app.pack.gallery_group_count;
    for (int visited = 0; visited < count; ++visited, index += direction) {
        if (index < 0 || index >= count) {
            if (!wrap) break;
            index = index < 0 ? count - 1 : 0;
        }
        ginka_gallery_group_t group;
        if (gallery_openable(index, &group)) return index;
    }
    return -1;
}

static void show_gallery_failure(void)
{
    ESP_LOGE(TAG, "gallery page=%d failed group=%d variant=%d",
             (int)s_app.page, s_app.gallery_group, s_app.gallery_variant);
    clear_root();
    s_app.gallery_failed = true;
    // Prepared at startup so recovery does not need another label allocation.
    if (s_app.gallery_error) lv_obj_remove_flag(s_app.gallery_error, LV_OBJ_FLAG_HIDDEN);
}

static void update_gallery_selection(void)
{
    for (int i = 0; i < GINKA_GALLERY_PAGE_SIZE; ++i) {
        if (s_app.gallery_cells[i]) {
            lv_obj_set_style_border_color(s_app.gallery_cells[i], color(i == s_app.cursor ? C_GOLD : C_MUTED), 0);
        }
    }
}

static void build_gallery_page(void)
{
    s_app.page = PAGE_GALLERY;
    stop_reader_modes();
    clear_root();
    lv_obj_t *scr = lv_screen_active();
    lv_obj_set_style_bg_color(scr, color(C_BG), 0);
    lv_obj_set_style_bg_opa(scr, 255, 0);

    const int last_group = (int)s_app.pack.gallery_group_count - 1;
    int index = s_app.gallery_page * GINKA_GALLERY_PAGE_SIZE + s_app.cursor;
    if (index > last_group) index = last_group;
    if (index < 0) index = 0;
    int selected = gallery_find(index, 1, false);
    if (selected < 0) selected = gallery_find(index - 1, -1, false);
    s_app.gallery_page = selected < 0 ? 0 : selected / GINKA_GALLERY_PAGE_SIZE;
    s_app.cursor = selected < 0 ? -1 : selected % GINKA_GALLERY_PAGE_SIZE;

    if (selected < 0) {
        snprintf(s_app.gallery_caption, sizeof(s_app.gallery_caption), "没有 CG");
    } else {
        const unsigned pages = (s_app.pack.gallery_group_count + GINKA_GALLERY_PAGE_SIZE - 1) /
                               GINKA_GALLERY_PAGE_SIZE;
        snprintf(s_app.gallery_caption, sizeof(s_app.gallery_caption), "CG 鉴赏 · %d/%u", s_app.gallery_page + 1, pages);
    }
    if (!make_gallery_label(scr, s_app.gallery_caption, &ginka_font_20, C_CYAN, 8, 4, 304, 24)) goto failed;
    if (selected >= 0) {
        for (int i = 0; i < GINKA_GALLERY_PAGE_SIZE; ++i) {
            const int x = 8 + (i % 2) * 156;
            const int y = 30 + (i / 2) * 92;
            lv_obj_t *cell = make_obj(scr, x, y, 148, 84, C_PANEL, i == s_app.cursor ? C_GOLD : C_MUTED);
            if (!cell) goto failed;
            s_app.gallery_cells[i] = cell;
            ginka_gallery_group_t group;
            if (gallery_openable(s_app.gallery_page * GINKA_GALLERY_PAGE_SIZE + i, &group)) {
                ginka_gallery_variant_t variant;
                if (ginka_pack_get_gallery_variant(&s_app.pack, group.first_variant, &variant)) {
                    ginka_img_t *img = next_page_image();
                    if (!img || !make_image(img, cell, variant.asset, 12, 4, 124)) goto failed;
                }
                if (!make_gallery_label(cell, group.name, &ginka_font_16, C_WHITE, 4, 62, 140, 18)) goto failed;
            } else if (!make_gallery_label(cell, "—", &ginka_font_16, C_MUTED, 4, 30, 140, 20)) {
                goto failed;
            }
        }
    }
    const char *hint = selected < 0 ? "长按OK 返回" : "上/下选择 · OK 打开 · 长按OK 返回";
    if (make_gallery_label(scr, hint, &ginka_font_16, C_MUTED, 8, 220, 304, 16)) return;
failed:
    show_gallery_failure();
}

static void gallery_move(int direction)
{
    if (s_app.gallery_failed || s_app.cursor < 0) return;
    const int index = s_app.gallery_page * GINKA_GALLERY_PAGE_SIZE + s_app.cursor;
    const int next = gallery_find(index + direction, direction, false);
    if (next < 0) return;
    const int page = next / GINKA_GALLERY_PAGE_SIZE;
    s_app.cursor = next % GINKA_GALLERY_PAGE_SIZE;
    if (page == s_app.gallery_page) {
        update_gallery_selection();
    } else {
        s_app.gallery_page = page;
        build_gallery_page();
    }
}

static void build_cg_page(void)
{
    s_app.page = PAGE_CG;
    stop_reader_modes();
    clear_root();
    lv_obj_t *scr = lv_screen_active();
    lv_obj_set_style_bg_color(scr, color(C_BG), 0);
    lv_obj_set_style_bg_opa(scr, 255, 0);

    ginka_gallery_group_t group;
    if (!gallery_openable(s_app.gallery_group, &group)) goto failed;
    if (s_app.gallery_variant < 0 || s_app.gallery_variant >= (int)group.variant_count) {
        s_app.gallery_variant = 0;
    }
    ginka_gallery_variant_t variant;
    if (!ginka_pack_get_gallery_variant(&s_app.pack, group.first_variant + (uint32_t)s_app.gallery_variant,
                                        &variant)) goto failed;
    if (!show_opaque_art(scr, variant.asset, 320, 240, true)) goto failed;

    lv_obj_t *head = make_gallery_label(scr, group.name, &ginka_font_16, C_WHITE, 8, 4, 220, 22);
    if (!head) goto failed;
    lv_obj_set_style_bg_color(head, color(C_PANEL), 0);
    lv_obj_set_style_bg_opa(head, 190, 0);
    snprintf(s_app.gallery_caption, sizeof(s_app.gallery_caption), "%s · %d/%u", variant.label, s_app.gallery_variant + 1,
             (unsigned)group.variant_count);
    lv_obj_t *panel = make_obj(scr, 0, 196, 320, 44, C_PANEL, C_CYAN);
    if (!panel) goto failed;
    lv_obj_set_style_bg_opa(panel, 150, 0);
    if (!make_gallery_label(panel, s_app.gallery_caption, &ginka_font_16, C_GOLD, 8, 2, 304, 20) ||
        !make_gallery_label(panel, "上/下切换组 · OK 切换差分 · 长按OK 返回", &ginka_font_16, C_MUTED,
                    8, 22, 304, 18)) goto failed;
    return;
failed:
    show_gallery_failure();
}

static void save_slot(int slot)
{
    ginka_checkpoint_t cp;
    if (ginka_story_checkpoint(&s_app.pack, &s_app.story, &cp) != GINKA_STORY_OK) {
        toast("当前状态无法保存");
        return;
    }
    char preview[GINKA_PREVIEW_SIZE];
    ginka_location_t loc;
    if (ginka_story_locate(&s_app.pack, &s_app.story, &loc) == GINKA_STORY_OK && loc.type == GINKA_LOC_TEXT) {
        ginka_frame_t frame;
        if (get_story_frame(loc.node, loc.frame, &frame)) ginka_save_preview(frame.text, preview);
        else ginka_save_preview(s_app.chapter_label, preview);
    } else {
        ginka_save_preview(s_app.chapter_label[0] ? s_app.chapter_label : "剧情", preview);
    }
    ginka_save_result_t sr = GINKA_SAVE_OK;
    if (!ginka_store_save_slot(&s_app.store, (uint32_t)slot, &s_app.pack, &cp, preview, saved_at_now(), &sr)) {
        char msg[64];
        snprintf(msg, sizeof(msg), "保存失败：%s", ginka_save_result_str(sr));
        toast(msg);
        return;
    }
    toast("已保存");
    build_slots_page();
}

static void load_slot(int slot)
{
    ginka_checkpoint_t cp;
    char preview[GINKA_PREVIEW_SIZE];
    uint32_t saved_at = 0;
    bool occupied = false;
    ginka_save_result_t sr = GINKA_SAVE_OK;
    bool ok = ginka_store_read_slot(&s_app.store, (uint32_t)slot, &s_app.pack, &cp, preview, &saved_at, &occupied, &sr);
    if (!occupied) {
        toast("此栏位尚未保存");
        return;
    }
    if (!ok) {
        toast("此存档无法读取");
        return;
    }
    s_app.progress |= cp.progress;
    cp.progress = s_app.progress;
    if (ginka_story_restore(&s_app.pack, &s_app.story, &cp) != GINKA_STORY_OK) {
        toast("此存档无法恢复");
        return;
    }
    s_app.story.progress = s_app.progress;
    s_app.page = PAGE_READER;
    s_app.stage = NULL;
    render_current();
}

static void delete_slot(int slot)
{
    if (!ginka_store_delete_slot(&s_app.store, (uint32_t)slot)) {
        toast("删除失败");
        return;
    }
    toast("已删除存档");
    build_slots_page();
}

static void open_slots(int role, ginka_page_t return_page)
{
    s_app.slot_role = role;
    s_app.slot_page = 0;
    s_app.cursor = 1;
    s_app.slots_return_page = return_page;
    build_slots_page();
}

static void title_action(void)
{
    switch (s_app.cursor) {
    case 0:
        if (ginka_story_start(&s_app.story, &s_app.pack, s_app.progress, GINKA_ROUTE_START) != GINKA_STORY_OK) {
            toast("开始游戏失败");
            return;
        }
        s_app.page = PAGE_READER;
        s_app.stage = NULL;
        render_current();
        break;
    case 1:
        open_slots(1, PAGE_TITLE);
        break;
    case 2:
        if (!title_next_unlocked()) { toast("通关本篇后解锁"); return; }
        if (ginka_story_enter_route(&s_app.story, &s_app.pack, s_app.progress, GINKA_ROUTE_NEXT) != GINKA_STORY_OK) { toast("NEXT 篇未包含"); return; }
        s_app.page = PAGE_READER;
        s_app.stage = NULL;
        render_current();
        break;
    case 3:
        if (!title_after_unlocked()) { toast("通关 NEXT 后解锁"); return; }
        if (ginka_story_enter_route(&s_app.story, &s_app.pack, s_app.progress, GINKA_ROUTE_AFTER) != GINKA_STORY_OK) { toast("AFTER 篇未包含"); return; }
        s_app.page = PAGE_READER;
        s_app.stage = NULL;
        render_current();
        break;
    case 4:
        open_slots(1, PAGE_TITLE);
        break;
    case 5:
        s_app.return_page = PAGE_TITLE;
        s_app.cursor = 0;
        build_settings_page();
        break;
    case 6:
        s_app.gallery_page = 0;
        s_app.cursor = 0;
        build_gallery_page();
        break;
    case 7:
        build_about_page();
        break;
    }
}

static void menu_action(void)
{
    switch (s_app.cursor) {
    case 0: open_slots(0, PAGE_MENU); break;
    case 1: open_slots(1, PAGE_MENU); break;
    case 2:
        s_app.settings.auto_enabled = !s_app.settings.auto_enabled;
        save_settings();
        s_app.auto_due_ms = now_ms() + 2500u + (uint32_t)s_app.settings.auto_speed * 1500u;
        build_menu_page();
        break;
    case 3:
        s_app.return_page = PAGE_MENU;
        build_history_page();
        break;
    case 4:
        s_app.cursor = 0;
        build_routes_page();
        break;
    case 5:
        s_app.gallery_page = 0;
        s_app.cursor = 0;
        build_gallery_page();
        break;
    case 6:
        s_app.return_page = PAGE_MENU;
        s_app.cursor = 0;
        build_settings_page();
        break;
    default:
        render_current();
        break;
    }
}

static void settings_action(void)
{
    switch (s_app.cursor) {
    case 0: s_app.settings.text_speed = !s_app.settings.text_speed; save_settings(); break;
    case 1: s_app.settings.auto_speed = (uint8_t)((s_app.settings.auto_speed + 1u) % 3u); save_settings(); break;
    case 2: s_app.settings.font_size = s_app.settings.font_size == 16 ? 20 : 16; save_settings(); break;
    case 3: s_app.settings.auto_enabled = !s_app.settings.auto_enabled; save_settings(); break;
    default:
        if (s_app.return_page == PAGE_TITLE) build_title_page();
        else build_menu_page();
        return;
    }
    build_settings_page();
}

static void slots_action(void)
{
    if (s_app.cursor == 0) {
        if (s_app.slot_page > 0) s_app.slot_page--;
        build_slots_page();
        return;
    }
    if (s_app.cursor == 5) {
        if (s_app.slot_page < 7) s_app.slot_page++;
        build_slots_page();
        return;
    }
    if (s_app.cursor == 6) {
        if (s_app.slots_return_page == PAGE_TITLE) build_title_page();
        else build_menu_page();
        return;
    }
    int slot = s_app.slot_page * 4 + (s_app.cursor - 1);
    if (s_app.slot_role == 1) {
        load_slot(slot);
        return;
    }
    ginka_checkpoint_t cp;
    char preview[GINKA_PREVIEW_SIZE];
    uint32_t saved_at = 0;
    bool occupied = false;
    ginka_save_result_t sr = GINKA_SAVE_OK;
    ginka_store_read_slot(&s_app.store, (uint32_t)slot, &s_app.pack, &cp, preview, &saved_at, &occupied, &sr);
    if (occupied) {
        char title[32];
        snprintf(title, sizeof(title), "覆盖存档 %02d？", slot + 1);
        build_confirm_page(1, slot, title, preview);
    } else {
        save_slot(slot);
    }
}

static void confirm_action(bool confirmed)
{
    if (!confirmed) {
        build_slots_page();
        return;
    }
    if (s_app.pending_action == 1) save_slot(s_app.pending_slot);
    else if (s_app.pending_action == 2) delete_slot(s_app.pending_slot);
    else build_slots_page();
}

static void routes_action(void)
{
    if (s_app.cursor == 4) {
        build_menu_page();
        return;
    }
    s_app.route_filter = s_app.cursor;
    s_app.chapter_page = 0;
    s_app.cursor = 1;
    build_chapters_page();
}

static void chapters_action(void)
{
    if (s_app.cursor == 0) {
        if (s_app.chapter_page > 0) s_app.chapter_page--;
        build_chapters_page();
        return;
    }
    if (s_app.cursor == 5) {
        s_app.chapter_page++;
        build_chapters_page();
        return;
    }
    if (s_app.cursor == 6) {
        s_app.cursor = 0;
        build_routes_page();
        return;
    }
    int wanted = s_app.chapter_page * 4 + (s_app.cursor - 1);
    int found = -1;
    for (uint32_t i = 0; i < s_app.pack.chapter_count; ++i) {
        ginka_chapter_t ch;
        if (!ginka_pack_get_chapter(&s_app.pack, i, &ch) || ch.route != s_app.route_filter) continue;
        if (wanted-- == 0) { found = (int)i; break; }
    }
    if (found < 0) {
        toast("本页没有章节");
        return;
    }
    ginka_chapter_t ch;
    if (!ginka_pack_get_chapter(&s_app.pack, (uint32_t)found, &ch)) return;
    int32_t node = ginka_pack_find_node(&s_app.pack, ch.node_hash);
    if (node < 0) { toast("章节节点缺失"); return; }
    if (ginka_story_start_chapter(&s_app.story, &s_app.pack, s_app.progress, (uint32_t)node) != GINKA_STORY_OK) {
        toast("章节试读失败");
        return;
    }
    s_app.page = PAGE_READER;
    s_app.stage = NULL;
    render_current();
}

static void gallery_action(void)
{
    if (s_app.gallery_failed) {
        build_gallery_page();
        return;
    }
    if (s_app.cursor < 0) return;
    const int index = s_app.gallery_page * GINKA_GALLERY_PAGE_SIZE + s_app.cursor;
    ginka_gallery_group_t group;
    if (!gallery_openable(index, &group)) return;
    s_app.gallery_group = index;
    s_app.gallery_variant = 0;
    build_cg_page();
}

static void cg_action(void)
{
    ginka_gallery_group_t group;
    if (!s_app.gallery_failed && gallery_openable(s_app.gallery_group, &group)) {
        s_app.gallery_variant = (s_app.gallery_variant + 1) % (int)group.variant_count;
    }
    build_cg_page();
}

static void cg_move(int direction)
{
    const int next = gallery_find(s_app.gallery_group + direction, direction, true);
    if (next < 0) return;
    s_app.gallery_group = next;
    s_app.gallery_variant = 0;
    build_cg_page();
}

static void handle_key(ginka_key_t key, bool long_press)
{
#ifdef GINKA_INPUT_DIAG
    ESP_LOGI(TAG, "diag handle page=%d key=%d long=%d cursor=%d", (int)s_app.page, (int)key, (int)long_press, s_app.cursor);
#endif
    if (s_app.page == PAGE_ERROR) {
        if (long_press && s_app.pack_ok) build_title_page();
        return;
    }
    if (s_app.page == PAGE_TITLE) {
        if (s_app.gallery_failed) {
            if (key == GINKA_KEY_OK) build_title_page();
            return;
        }
        if (key == GINKA_KEY_UP) { s_app.cursor = (s_app.cursor + 7) % 8; update_title_selection(); }
        else if (key == GINKA_KEY_DOWN) { s_app.cursor = (s_app.cursor + 1) % 8; update_title_selection(); }
        else if (key == GINKA_KEY_OK && !long_press) title_action();
        return;
    }
    if (s_app.page == PAGE_READER) {
        if (key == GINKA_KEY_OK) {
            if (long_press) { s_app.cursor = 7; build_menu_page(); }
            else reader_advance();
        } else if (key == GINKA_KEY_UP) {
            if (long_press) {
                s_app.fast_forward = atomic_load_explicit(&s_fast_forward_held, memory_order_relaxed);
            } else {
                reader_advance();
            }
        } else if (key == GINKA_KEY_DOWN) {
            if (long_press) {
                s_app.settings.auto_enabled = !s_app.settings.auto_enabled; save_settings(); toast(s_app.settings.auto_enabled ? "自动播放开" : "自动播放关");
                s_app.auto_due_ms = now_ms() + 2500u + (uint32_t)s_app.settings.auto_speed * 1500u;
            } else {
                reader_back();
            }
        }
        return;
    }
    if (s_app.page == PAGE_CHOICE) {
        ginka_location_t loc;
        if (key == GINKA_KEY_UP) {
            if (s_app.cursor > 0) s_app.cursor--;
            update_choice_selection();
        } else if (key == GINKA_KEY_DOWN) {
            if (s_app.cursor + 1 < (int)s_app.choice_card_count) s_app.cursor++;
            update_choice_selection();
        } else if (key == GINKA_KEY_OK) {
            if (long_press) { s_app.cursor = 7; build_menu_page(); return; }
            if (ginka_story_choose(&s_app.pack, &s_app.story, (uint32_t)s_app.cursor, &loc) != GINKA_STORY_OK) {
                toast("选项无效");
                return;
            }
            render_current();
        }
        return;
    }
    if (s_app.page == PAGE_MENU) {
        if (key == GINKA_KEY_UP) { s_app.cursor = (s_app.cursor + 7) % 8; build_menu_page(); }
        else if (key == GINKA_KEY_DOWN) { s_app.cursor = (s_app.cursor + 1) % 8; build_menu_page(); }
        else if (key == GINKA_KEY_OK) {
            if (long_press) render_current();
            else menu_action();
        }
        return;
    }
    if (s_app.page == PAGE_SETTINGS) {
        if (key == GINKA_KEY_UP) { s_app.cursor = (s_app.cursor + 4) % 5; build_settings_page(); }
        else if (key == GINKA_KEY_DOWN) { s_app.cursor = (s_app.cursor + 1) % 5; build_settings_page(); }
        else if (key == GINKA_KEY_OK) {
            if (long_press) {
                if (s_app.return_page == PAGE_TITLE) build_title_page(); else build_menu_page();
            } else settings_action();
        }
        return;
    }
    if (s_app.page == PAGE_SLOTS) {
        if (key == GINKA_KEY_UP) { s_app.cursor = (s_app.cursor + 6) % 7; build_slots_page(); }
        else if (key == GINKA_KEY_DOWN) { s_app.cursor = (s_app.cursor + 1) % 7; build_slots_page(); }
        else if (key == GINKA_KEY_OK) {
            if (long_press) {
                if (s_app.cursor >= 1 && s_app.cursor <= 4) {
                    int slot = s_app.slot_page * 4 + (s_app.cursor - 1);
                    ginka_checkpoint_t cp;
                    char preview[GINKA_PREVIEW_SIZE];
                    uint32_t saved_at = 0;
                    bool occupied = false;
                    ginka_save_result_t sr = GINKA_SAVE_OK;
                    ginka_store_read_slot(&s_app.store, (uint32_t)slot, &s_app.pack, &cp, preview, &saved_at, &occupied, &sr);
                    if (occupied) {
                        char title[32];
                        snprintf(title, sizeof(title), "删除存档 %02d？", slot + 1);
                        build_confirm_page(2, slot, title, preview);
                    } else toast("空栏位无需删除");
                } else {
                    if (s_app.slots_return_page == PAGE_TITLE) build_title_page(); else build_menu_page();
                }
            } else slots_action();
        }
        return;
    }
    if (s_app.page == PAGE_CONFIRM) {
        if (key == GINKA_KEY_OK) confirm_action(!long_press);
        return;
    }
    if (s_app.page == PAGE_HISTORY) {
        lv_obj_t *scr = lv_screen_active();
        lv_obj_t *list = lv_obj_get_child(scr, 1);
        if (key == GINKA_KEY_UP) { if (list) lv_obj_scroll_by(list, 0, 40, LV_ANIM_OFF); }
        else if (key == GINKA_KEY_DOWN) { if (list) lv_obj_scroll_by(list, 0, -40, LV_ANIM_OFF); }
        else if (key == GINKA_KEY_OK) render_current();
        return;
    }
    if (s_app.page == PAGE_ROUTES) {
        if (key == GINKA_KEY_UP) { s_app.cursor = (s_app.cursor + 4) % 5; build_routes_page(); }
        else if (key == GINKA_KEY_DOWN) { s_app.cursor = (s_app.cursor + 1) % 5; build_routes_page(); }
        else if (key == GINKA_KEY_OK) {
            if (long_press) build_menu_page(); else routes_action();
        }
        return;
    }
    if (s_app.page == PAGE_CHAPTERS) {
        if (key == GINKA_KEY_UP) { s_app.cursor = (s_app.cursor + 6) % 7; build_chapters_page(); }
        else if (key == GINKA_KEY_DOWN) { s_app.cursor = (s_app.cursor + 1) % 7; build_chapters_page(); }
        else if (key == GINKA_KEY_OK) {
            if (long_press) { s_app.cursor = 0; build_routes_page(); } else chapters_action();
        }
        return;
    }
    if (s_app.page == PAGE_GALLERY) {
        if (key == GINKA_KEY_UP) gallery_move(-1);
        else if (key == GINKA_KEY_DOWN) gallery_move(1);
        else if (key == GINKA_KEY_OK) {
            if (long_press) build_title_page(); else gallery_action();
        }
        return;
    }
    if (s_app.page == PAGE_CG) {
        if (key == GINKA_KEY_UP) cg_move(-1);
        else if (key == GINKA_KEY_DOWN) cg_move(1);
        else if (key == GINKA_KEY_OK) {
            if (long_press) {
                s_app.gallery_page = s_app.gallery_group / GINKA_GALLERY_PAGE_SIZE;
                s_app.cursor = s_app.gallery_group % GINKA_GALLERY_PAGE_SIZE;
                build_gallery_page();
            } else {
                cg_action();
            }
        }
        return;
    }
    if (s_app.page == PAGE_END) {
        if (key == GINKA_KEY_OK) {
            if (s_app.return_page == PAGE_CHAPTERS) build_chapters_page(); else build_title_page();
        }
        return;
    }
    if (s_app.page == PAGE_ABOUT) {
        if (key == GINKA_KEY_OK) build_title_page();
        return;
    }
}

static void tick_typing(void)
{
    if (!s_app.typing || s_app.page != PAGE_READER) return;
    uint32_t now = now_ms();
    if (now < s_app.typing_due_ms) return;
    if (s_app.typing_pos < s_app.page_text_len) {
        uint32_t cp = 0;
        int bytes = ginka_text_utf8_decode(s_app.page_text + s_app.typing_pos, &cp);
        if (bytes <= 0) bytes = 1;
        s_app.typing_pos += (size_t)bytes;
        if (s_app.typing_pos > s_app.page_text_len) s_app.typing_pos = s_app.page_text_len;
        char tmp[GINKA_TEXT_BUF];
        size_t n = s_app.typing_pos < sizeof(tmp) ? s_app.typing_pos : sizeof(tmp) - 1;
        memcpy(tmp, s_app.page_text, n);
        tmp[n] = 0;
        if (s_app.text) lv_label_set_text(s_app.text, tmp);
        s_app.typing_due_ms = now + 30u;
    }
    if (s_app.typing_pos >= s_app.page_text_len) show_full_page_text();
}

static void fast_forward_batch(void)
{
    bool advanced = false;
    for (unsigned step = 0; step < GINKA_FAST_BATCH_FRAMES; ++step) {
        if (!atomic_load_explicit(&s_fast_forward_held, memory_order_relaxed)) break;
        ginka_location_t loc;
        ginka_story_result_t result = ginka_story_advance(&s_app.pack, &s_app.story, &loc);
        if (result != GINKA_STORY_OK) {
            build_error_page(loc.error ? loc.error : ginka_story_result_str(result));
            stop_reader_modes();
            return;
        }
        sync_progress();
        advanced = true;
        if (loc.type != GINKA_LOC_TEXT) break;
    }
    // History and route transitions ran for each sentence. Paint only the last
    // location, keeping full text visible even if UP was released mid-batch.
    if (advanced) render_current();
    if (s_app.page != PAGE_READER) {
        stop_reader_modes();
    } else if (!atomic_load_explicit(&s_fast_forward_held, memory_order_relaxed)) {
        s_app.fast_forward = false;
    }
}

static void app_tick(void)
{
    if (s_app.page != PAGE_READER) {
        stop_reader_modes();
        return;
    }
    if (s_app.fast_forward) {
        fast_forward_batch();
        return;
    }
    tick_typing();
    if (s_app.settings.auto_enabled && !s_app.typing && now_ms() >= s_app.auto_due_ms) {
        reader_advance();
    }
}

bool ginka_app_init(const uint8_t *pack_data, size_t pack_size, ginka_store_t *store)
{
    memset(&s_app, 0, sizeof(s_app));
    s_app.chapter_label = "";
    s_app.settings.text_speed = 0;
    s_app.settings.auto_speed = 1;
    s_app.settings.font_size = 16;
    s_app.settings.auto_enabled = 0;
    s_app.page = PAGE_TITLE;
    s_app.cursor = 0;
    if (store) s_app.store = *store;
    ginka_pack_result_t pr = ginka_pack_open(&s_app.pack, pack_data, pack_size);
    if (pr != GINKA_PACK_OK) {
        s_app.pack_ok = false;
        snprintf(s_app.error, sizeof(s_app.error), "内容包校验失败：%s", ginka_pack_result_str(pr));
    } else {
        s_app.pack_ok = true;
        ginka_store_load_settings(&s_app.store, &s_app.settings);
        uint32_t progress = 0;
        if (ginka_store_load_progress(&s_app.store, &progress)) s_app.progress = progress;
        ESP_LOGI(TAG, "pack ok nodes=%u frames=%u assets=%u files=%u view=%ux%u id=%016llx",
                 (unsigned)s_app.pack.node_count, (unsigned)s_app.pack.frame_count,
                 (unsigned)s_app.pack.asset_count, (unsigned)s_app.pack.file_count,
                 (unsigned)s_app.pack.view_w, (unsigned)s_app.pack.view_h,
                 (unsigned long long)s_app.pack.pack_id);
    }
    if (!bsp_lvgl_lock(1000)) return false;
    s_app.gallery_error = make_label_widget(lv_layer_top(), &ginka_font_16, C_WHITE, 0, 0, 320, 240);
    if (s_app.gallery_error) {
        lv_label_set_text_static(s_app.gallery_error, "加载失败\nOK 重试 · 长按OK 返回");
        lv_obj_set_style_bg_color(s_app.gallery_error, color(C_BG), LV_PART_MAIN);
        lv_obj_set_style_bg_opa(s_app.gallery_error, LV_OPA_COVER, LV_PART_MAIN);
        lv_obj_set_style_pad_top(s_app.gallery_error, 86, LV_PART_MAIN);
        lv_obj_set_style_text_align(s_app.gallery_error, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN);
        lv_obj_add_flag(s_app.gallery_error, LV_OBJ_FLAG_HIDDEN);
    }
#ifdef GINKA_AUTO_CG
    if (s_app.pack_ok) {
        s_app.gallery_group = 0;
        s_app.gallery_variant = 0;
        build_cg_page();
    } else {
        build_error_page(s_app.error);
    }
#else
    if (s_app.pack_ok) build_title_page(); else build_error_page(s_app.error);
#endif
    bsp_lvgl_unlock();
    ESP_LOGI(TAG, "free heap after UI=%u", (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT));
    return s_app.pack_ok;
}

void ginka_app_run(QueueHandle_t queue)
{
    if (!queue) return;
    for (;;) {
        TickType_t timeout = portMAX_DELAY;
        if (s_app.fast_forward) {
            // One scheduler tick lets the display task flush and gives the
            // queue a chance to deliver input before the next batch.
            timeout = 1;
        } else if (s_app.page == PAGE_READER && (s_app.typing || s_app.settings.auto_enabled)) {
            timeout = pdMS_TO_TICKS(20);
        }
        ginka_key_event_t ev;
        if (xQueueReceive(queue, &ev, timeout) == pdTRUE) {
            if (bsp_lvgl_lock(1000)) {
                switch (ev.ev) {
                case GINKA_EV_CLICK: handle_key((ginka_key_t)ev.key, false); break;
                case GINKA_EV_LONG: handle_key((ginka_key_t)ev.key, true); break;
                case GINKA_EV_RELEASE:
                    if (ev.key == GINKA_KEY_UP) s_app.fast_forward = false;
                    break;
                default: break;
                }
                app_tick();
                bsp_lvgl_unlock();
            }
        } else {
            if (bsp_lvgl_lock(1000)) {
                app_tick();
                bsp_lvgl_unlock();
            }
        }
    }
}

#ifdef GINKA_HOST
void ginka_app_test_key(int key, bool long_press)
{
    ginka_app_test_key_ev(key, long_press ? GINKA_EV_LONG : GINKA_EV_CLICK);
}

void ginka_app_test_key_ev(int key, int ev)
{
    if (key == GINKA_KEY_UP && (ev == GINKA_EV_LONG || ev == GINKA_EV_RELEASE)) {
        ginka_app_set_fast_forward_held(ev == GINKA_EV_LONG);
    }
    if (bsp_lvgl_lock(1000)) {
        switch (ev) {
        case GINKA_EV_CLICK: handle_key((ginka_key_t)key, false); break;
        case GINKA_EV_LONG: handle_key((ginka_key_t)key, true); break;
        case GINKA_EV_RELEASE:
            if (key == GINKA_KEY_UP) s_app.fast_forward = false;
            break;
        default: break;
        }
        app_tick();
        bsp_lvgl_unlock();
    }
}

void ginka_app_test_tick(void)
{
    if (bsp_lvgl_lock(1000)) {
        app_tick();
        bsp_lvgl_unlock();
    }
}

void ginka_app_test_start_chapter(uint64_t node_hash)
{
    int32_t node = ginka_pack_find_node(&s_app.pack, node_hash);
    if (node < 0) return;
    if (bsp_lvgl_lock(1000)) {
        ginka_story_start_chapter(&s_app.story, &s_app.pack, s_app.progress, (uint32_t)node);
        s_app.page = PAGE_READER;
        s_app.stage = NULL;
        render_current();
        bsp_lvgl_unlock();
    }
}

void ginka_app_test_open_gallery(void)
{
    if (bsp_lvgl_lock(1000)) {
        s_app.gallery_page = 0;
        s_app.cursor = 0;
        build_gallery_page();
        bsp_lvgl_unlock();
    }
}
void ginka_app_test_show_slots(int role)
{
    if (bsp_lvgl_lock(1000)) {
        open_slots(role, PAGE_MENU);
        bsp_lvgl_unlock();
    }
}

void ginka_app_test_show_settings(void)
{
    if (bsp_lvgl_lock(1000)) {
        s_app.return_page = PAGE_MENU;
        s_app.cursor = 0;
        build_settings_page();
        bsp_lvgl_unlock();
    }
}

void ginka_app_test_show_routes(void)
{
    if (bsp_lvgl_lock(1000)) {
        s_app.cursor = 0;
        build_routes_page();
        bsp_lvgl_unlock();
    }
}

void ginka_app_test_show_chapters(int route)
{
    if (bsp_lvgl_lock(1000)) {
        s_app.route_filter = route;
        s_app.chapter_page = 0;
        s_app.cursor = 1;
        build_chapters_page();
        bsp_lvgl_unlock();
    }
}

void ginka_app_test_show_menu(void)
{
    if (bsp_lvgl_lock(1000)) {
        s_app.cursor = 7;
        build_menu_page();
        bsp_lvgl_unlock();
    }
}

void ginka_app_test_save_slot(int slot)
{
    if (bsp_lvgl_lock(1000)) {
        save_slot(slot);
        bsp_lvgl_unlock();
    }
}
uint32_t ginka_app_test_node(void) { return s_app.story.node; }
uint32_t ginka_app_test_frame(void) { return s_app.story.frame; }
uint32_t ginka_app_test_progress(void) { return s_app.progress; }

void ginka_app_test_set_progress(uint32_t progress) {
    if (bsp_lvgl_lock(1000)) {
        s_app.progress = progress & GINKA_PROGRESS_ALL;
        s_app.story.progress = s_app.progress;
        build_title_page();
        bsp_lvgl_unlock();
    }
}

void ginka_app_test_show_history(void) {
    if (bsp_lvgl_lock(1000)) {
        s_app.return_page = PAGE_READER;
        build_history_page();
        bsp_lvgl_unlock();
    }
}

void ginka_app_test_show_slots_page(int page) {
    if (bsp_lvgl_lock(1000)) {
        s_app.slot_role = 0;
        s_app.slot_page = page < 0 ? 0 : (page > 7 ? 7 : page);
        s_app.cursor = 1;
        s_app.slots_return_page = PAGE_MENU;
        build_slots_page();
        bsp_lvgl_unlock();
    }
}

void ginka_app_test_open_gallery_page(int page) {
    if (bsp_lvgl_lock(1000)) {
        const int last_page = s_app.pack.gallery_group_count > 0
            ? (int)(s_app.pack.gallery_group_count - 1u) / GINKA_GALLERY_PAGE_SIZE : 0;
        s_app.gallery_page = page < 0 ? 0 : (page > last_page ? last_page : page);
        s_app.cursor = 0;
        build_gallery_page();
        bsp_lvgl_unlock();
    }
}

void ginka_app_test_show_cg(int group, int variant) {
    if (bsp_lvgl_lock(1000)) {
        s_app.gallery_group = group;
        s_app.gallery_variant = variant;
        build_cg_page();
        bsp_lvgl_unlock();
    }
}
#endif
