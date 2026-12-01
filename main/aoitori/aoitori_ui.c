// main/aoitori/aoitori_ui.c —— 羽毛主题：深青底、金线、羽状分隔。
#include "aoitori_ui.h"

#include "aoitori_gfx.h"

#include "lvgl.h"

#include <string.h>

LV_FONT_DECLARE(gal_cjk_16);
LV_FONT_DECLARE(gal_cjk_20);

#define C_BG 0x08131C
#define C_PANEL 0x0D2230
#define C_PANEL2 0x102A38
#define C_GOLD 0xC9A156
#define C_GOLD_DIM 0x7D6438
#define C_TEXT 0xF5EFE2
#define C_MUTED 0x9CB6CC
#define C_ACCENT 0x7FD1C0
#define C_DARK 0x050B10

static lv_obj_t *box(lv_obj_t *parent, int x, int y, int w, int h, uint32_t color, int radius)
{
    lv_obj_t *o = lv_obj_create(parent);
    lv_obj_remove_style_all(o);
    lv_obj_set_pos(o, x, y);
    lv_obj_set_size(o, w, h);
    lv_obj_set_style_bg_color(o, lv_color_hex(color), 0);
    lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(o, radius, 0);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_clear_flag(o, LV_OBJ_FLAG_CLICKABLE);
    return o;
}

static lv_obj_t *label(lv_obj_t *parent, const char *text, int x, int y, int w,
                       const lv_font_t *font, uint32_t color)
{
    lv_obj_t *o = lv_label_create(parent);
    lv_obj_remove_style_all(o);
    lv_label_set_text(o, text ? text : "");
    lv_obj_set_pos(o, x, y);
    if (w > 0) lv_obj_set_width(o, w);
    lv_label_set_long_mode(o, w > 0 ? LV_LABEL_LONG_MODE_DOTS : LV_LABEL_LONG_MODE_WRAP);
    lv_obj_set_style_text_font(o, font, 0);
    lv_obj_set_style_text_color(o, lv_color_hex(color), 0);
    lv_obj_set_style_text_line_space(o, 0, 0);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_SCROLLABLE);
    return o;
}

static void feather_rule(lv_obj_t *parent, int x, int y, int w)
{
    lv_obj_t *o = box(parent, x, y, w, 1, C_GOLD, 0);
    lv_obj_set_style_bg_opa(o, 180, 0);
}

static void feather_mark(lv_obj_t *parent, int x, int y, uint32_t color)
{
    static lv_point_precise_t pts[4] = {{0, 12}, {2, 7}, {5, 3}, {9, 0}};
    lv_obj_t *l = lv_line_create(parent);
    lv_line_set_points(l, pts, 4);
    lv_obj_set_pos(l, x, y);
    lv_obj_set_style_line_color(l, lv_color_hex(color), 0);
    lv_obj_set_style_line_width(l, 2, 0);
    lv_obj_set_style_line_rounded(l, true, 0);
    lv_obj_remove_flag(l, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_clear_flag(l, LV_OBJ_FLAG_CLICKABLE);
}

static void clear_content(aoi_ui_t *ui)
{
    if (!ui->content) return;
    lv_obj_clean(ui->content);
    ui->row_count = 0;
    for (int i = 0; i < 8; ++i) {
        ui->rows[i] = NULL;
        ui->row_labels[i] = NULL;
        ui->row_values[i] = NULL;
        ui->row_marks[i] = NULL;
    }
}

static void content_reset(aoi_ui_t *ui, bool opaque)
{
    lv_obj_set_style_bg_color(ui->content, lv_color_hex(C_BG), 0);
    lv_obj_set_style_bg_opa(ui->content, opaque ? LV_OPA_COVER : LV_OPA_TRANSP,
                            0);
    lv_obj_clear_flag(ui->content, LV_OBJ_FLAG_HIDDEN);
    clear_content(ui);
}

static void build_rows(aoi_ui_t *ui, int x, int y, int w, const aoi_row_t *rows,
                       uint8_t count, uint8_t cursor, int row_h)
{
    for (uint8_t i = 0; i < count && i < 8; ++i) {
        const bool sel = (i == cursor);
        lv_obj_t *r = box(ui->content, x, y + i * row_h, w, row_h - 2,
                          sel ? 0x173A47 : 0x0B1B26, 3);
        lv_obj_t *mark = box(r, 0, 3, 2, row_h - 8, C_GOLD, 0);
        if (sel) {
            lv_obj_set_style_border_width(r, 1, 0);
            lv_obj_set_style_border_color(r, lv_color_hex(C_GOLD_DIM), 0);
        } else {
            lv_obj_add_flag(mark, LV_OBJ_FLAG_HIDDEN);
        }
        ui->rows[i] = r;
        ui->row_marks[i] = mark;
        const int label_w = rows[i].value ? (w - 78) : (w - 20);
        ui->row_labels[i] = label(r, rows[i].label, 10, (row_h - 2 - 18) / 2,
                                  label_w, &gal_cjk_16, rows[i].enabled ? C_TEXT : 0x536A78);
        if (rows[i].value) {
            ui->row_values[i] = label(r, rows[i].value, w - 74,
                                      (row_h - 2 - 18) / 2, 62, &gal_cjk_16,
                                      rows[i].enabled ? C_GOLD : 0x536A78);
        }
    }
    ui->row_count = count;
}

void aoi_ui_list_cursor(aoi_ui_t *ui, uint8_t cursor)
{
    if (!ui || !ui->content || cursor >= ui->row_count) return;
    for (uint8_t i = 0; i < ui->row_count; ++i) {
        lv_obj_t *r = ui->rows[i];
        if (!r) continue;
        const bool sel = (i == cursor);
        lv_obj_set_style_bg_color(r, lv_color_hex(sel ? 0x173A47 : 0x0B1B26), 0);
        lv_obj_set_style_border_width(r, sel ? 1 : 0, 0);
        lv_obj_set_style_border_color(r, lv_color_hex(C_GOLD_DIM), 0);
        lv_obj_t *mark = ui->row_marks[i];
        if (mark) {
            if (sel) lv_obj_clear_flag(mark, LV_OBJ_FLAG_HIDDEN);
            else lv_obj_add_flag(mark, LV_OBJ_FLAG_HIDDEN);
        }
    }
}

bool aoi_ui_init(aoi_ui_t *ui)
{
    if (!ui) return false;
    memset(ui, 0, sizeof(*ui));
    ui->font_size = 16;
    ui->root = lv_obj_create(lv_screen_active());
    if (!ui->root) return false;
    lv_obj_remove_style_all(ui->root);
    lv_obj_set_pos(ui->root, 0, 0);
    lv_obj_set_size(ui->root, 320, 240);
    lv_obj_set_style_bg_color(ui->root, lv_color_hex(C_BG), 0);
    lv_obj_set_style_bg_opa(ui->root, LV_OPA_COVER, 0);
    lv_obj_remove_flag(ui->root, LV_OBJ_FLAG_SCROLLABLE);

    if (!aoi_gfx_init(ui->root)) return false;

    // Reading panel: flush with the bottom edge, translucent, gold hairline.
    ui->read_panel = box(ui->root, 0, 180, 320, 60, C_PANEL, 0);
    lv_obj_set_style_bg_opa(ui->read_panel, 226, 0);
    feather_rule(ui->read_panel, 0, 0, 320);
    feather_mark(ui->read_panel, 2, 42, C_GOLD_DIM);

    ui->name_plate = box(ui->root, 8, 158, 40, 22, C_PANEL2, 3);
    lv_obj_set_style_border_width(ui->name_plate, 1, 0);
    lv_obj_set_style_border_color(ui->name_plate, lv_color_hex(C_GOLD_DIM), 0);
    lv_obj_set_style_bg_opa(ui->name_plate, 190, 0);
    ui->name_label = label(ui->name_plate, "", 7, 1, 144, &gal_cjk_16, C_GOLD);
    lv_label_set_long_mode(ui->name_label, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_set_height(ui->name_label, gal_cjk_16.line_height);

    ui->body_label = label(ui->read_panel, "", 8, 4, 304, &gal_cjk_16, C_TEXT);
    lv_label_set_long_mode(ui->body_label, LV_LABEL_LONG_MODE_WRAP);
    lv_obj_set_style_text_line_space(ui->body_label, 0, 0);
    lv_obj_set_height(ui->body_label, 54);

    ui->auto_label = label(ui->root, "自动", 268, 2, 48, &gal_cjk_16, C_GOLD);
    lv_obj_add_flag(ui->auto_label, LV_OBJ_FLAG_HIDDEN);

    ui->content = box(ui->root, 0, 0, 320, 240, C_BG, 0);
    lv_obj_set_style_bg_opa(ui->content, LV_OPA_TRANSP, 0);
    lv_obj_add_flag(ui->content, LV_OBJ_FLAG_HIDDEN);

    ui->bottom = box(ui->root, 0, 180, 320, 60, C_PANEL, 0);
    lv_obj_set_style_bg_opa(ui->bottom, 238, 0);
    feather_rule(ui->bottom, 0, 0, 320);
    ui->bottom_title = label(ui->bottom, "", 10, 5, 300, &gal_cjk_20, C_TEXT);
    ui->bottom_body = label(ui->bottom, "", 10, 30, 300, &gal_cjk_16, C_MUTED);
    lv_obj_add_flag(ui->bottom, LV_OBJ_FLAG_HIDDEN);

    aoi_ui_reading_hide(ui);
    ui->ready = true;
    return true;
}

void aoi_ui_set_font(aoi_ui_t *ui, uint8_t size)
{
    if (!ui || !ui->body_label) return;
    ui->font_size = (size == 20) ? 20 : 16;
    const lv_font_t *f = (size == 20) ? &gal_cjk_20 : &gal_cjk_16;
    lv_obj_set_style_text_font(ui->body_label, f, 0);
    lv_obj_set_height(ui->body_label, size == 20 ? 48 : 54);
    lv_obj_set_y(ui->body_label, 4);
}

void aoi_ui_reading(aoi_ui_t *ui, const char *speaker, const char *body, bool auto_on)
{
    if (!ui || !ui->ready) return;
    lv_obj_add_flag(ui->content, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(ui->bottom, LV_OBJ_FLAG_HIDDEN);
    lv_obj_clear_flag(ui->read_panel, LV_OBJ_FLAG_HIDDEN);
    aoi_gfx_set_visible(true);
    if (speaker && speaker[0]) {
        lv_label_set_text(ui->name_label, speaker);
        lv_point_t extent;
        lv_text_get_size(&extent, speaker, &gal_cjk_16, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
        const int w = extent.x > 144 ? 144 : (extent.x > 0 ? extent.x : 1);
        lv_obj_set_width(ui->name_label, w);
        lv_obj_set_width(ui->name_plate, w + 16);
        lv_obj_clear_flag(ui->name_plate, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_add_flag(ui->name_plate, LV_OBJ_FLAG_HIDDEN);
    }
    lv_label_set_text(ui->body_label, body ? body : "");
    aoi_ui_set_auto(ui, auto_on);
}

void aoi_ui_reading_hide(aoi_ui_t *ui)
{
    if (!ui) return;
    if (ui->read_panel) lv_obj_add_flag(ui->read_panel, LV_OBJ_FLAG_HIDDEN);
    if (ui->name_plate) lv_obj_add_flag(ui->name_plate, LV_OBJ_FLAG_HIDDEN);
    if (ui->auto_label) lv_obj_add_flag(ui->auto_label, LV_OBJ_FLAG_HIDDEN);
}

void aoi_ui_set_auto(aoi_ui_t *ui, bool on)
{
    if (!ui || !ui->auto_label) return;
    if (on) lv_obj_clear_flag(ui->auto_label, LV_OBJ_FLAG_HIDDEN);
    else lv_obj_add_flag(ui->auto_label, LV_OBJ_FLAG_HIDDEN);
}

void aoi_ui_show_title(aoi_ui_t *ui, const char *title, const aoi_row_t *rows,
                       uint8_t count, uint8_t cursor, const char *footer)
{
    if (!ui || !ui->ready) return;
    aoi_ui_reading_hide(ui);
    aoi_gfx_set_visible(true);
    content_reset(ui, false);
    // Right-hand menu pillar over the black side of the title portrait.
    lv_obj_t *pillar = box(ui->content, 160, 0, 160, 180, 0x071019, 0);
    lv_obj_set_style_bg_opa(pillar, 224, 0);
    lv_obj_t *v = box(pillar, 0, 4, 1, 172, C_GOLD_DIM, 0);
    lv_obj_set_style_bg_opa(v, 170, 0);
    feather_mark(pillar, 140, 6, C_GOLD);
    label(ui->content, title ? title : "", 170, 0, 140, &gal_cjk_20, C_GOLD);
    label(ui->content, "AOI TORI", 170, 24, 140, &lv_font_montserrat_14, C_MUTED);
    build_rows(ui, 170, 40, 144, rows, count, cursor, 20);
    if (footer) {
        lv_obj_t *f = label(ui->content, footer, 8, 218, 304, &gal_cjk_16, C_MUTED);
        lv_obj_set_style_text_align(f, LV_TEXT_ALIGN_CENTER, 0);
    }
    lv_obj_add_flag(ui->bottom, LV_OBJ_FLAG_HIDDEN);
}

void aoi_ui_show_list(aoi_ui_t *ui, const char *title, const aoi_row_t *rows,
                      uint8_t count, uint8_t cursor, const char *footer)
{
    if (!ui || !ui->ready) return;
    aoi_ui_reading_hide(ui);
    content_reset(ui, true);
    lv_obj_t *head = box(ui->content, 0, 0, 320, 30, 0x0B1D29, 0);
    lv_obj_set_style_bg_opa(head, 255, 0);
    feather_rule(head, 0, 29, 320);
    label(head, title ? title : "", 10, 4, 250, &gal_cjk_20, C_TEXT);
    feather_mark(head, 300, 7, C_GOLD);
    build_rows(ui, 8, 36, 304, rows, count, cursor, 28);
    if (footer) {
        lv_obj_t *f = label(ui->content, footer, 8, 218, 304, &gal_cjk_16, C_MUTED);
        lv_obj_set_style_text_align(f, LV_TEXT_ALIGN_CENTER, 0);
    }
    lv_obj_add_flag(ui->bottom, LV_OBJ_FLAG_HIDDEN);
}

void aoi_ui_show_bottom(aoi_ui_t *ui, const char *title, const char *body)
{
    if (!ui || !ui->ready) return;
    aoi_ui_reading_hide(ui);
    lv_obj_add_flag(ui->content, LV_OBJ_FLAG_HIDDEN);
    lv_obj_clear_flag(ui->bottom, LV_OBJ_FLAG_HIDDEN);
    aoi_gfx_set_visible(true);
    lv_label_set_text(ui->bottom_title, title ? title : "");
    lv_label_set_text(ui->bottom_body, body ? body : "");
}

void aoi_ui_hide_bottom(aoi_ui_t *ui)
{
    if (ui && ui->bottom) lv_obj_add_flag(ui->bottom, LV_OBJ_FLAG_HIDDEN);
}

void aoi_ui_show_op(aoi_ui_t *ui, const char *status)
{
    if (!ui || !ui->ready) return;
    aoi_ui_reading_hide(ui);
    lv_obj_add_flag(ui->content, LV_OBJ_FLAG_HIDDEN);
    lv_obj_clear_flag(ui->bottom, LV_OBJ_FLAG_HIDDEN);
    lv_label_set_text(ui->bottom_title, "OP 动画");
    lv_label_set_text(ui->bottom_body, status ? status : "");
    aoi_gfx_set_visible(true);
}

void aoi_ui_show_fault(aoi_ui_t *ui, const char *body)
{
    if (!ui || !ui->ready) return;
    aoi_ui_reading_hide(ui);
    aoi_gfx_set_visible(false);
    content_reset(ui, true);
    lv_obj_set_style_bg_color(ui->content, lv_color_hex(C_DARK), 0);
    lv_obj_t *t = label(ui->content, "读取遇到问题", 10, 72, 300, &gal_cjk_20, C_GOLD);
    lv_obj_set_style_text_align(t, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_t *b = label(ui->content, body ? body : "未知错误", 18, 108, 284,
                        &gal_cjk_16, C_TEXT);
    lv_obj_set_style_text_align(b, LV_TEXT_ALIGN_CENTER, 0);
    label(ui->content, "长按 OK 返回标题", 10, 208, 300, &gal_cjk_16, C_MUTED);
}

struct _lv_obj_t *aoi_ui_root(aoi_ui_t *ui) { return ui ? ui->root : NULL; }
