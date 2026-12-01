// main/gal/gal_ui.c —— 320×240 横屏界面实现。
#include "gal_ui.h"

#include "gal_media.h"

#include <stdio.h>
#include <string.h>

#define COL_BG 0x05070d
#define COL_PANEL 0x0a1018
#define COL_TEXT 0xe9eef6
#define COL_DIM 0x8ea0b8
#define COL_ACCENT 0xc9a227
#define COL_SEL 0x24344b
#define COL_SEL_ON 0x3d5a80
#define COL_DISABLED 0x5a687d

static lv_obj_t *mk_label(lv_obj_t *parent, const lv_font_t *font, uint32_t color)
{
    lv_obj_t *l = lv_label_create(parent);
    lv_obj_set_style_text_font(l, font, LV_PART_MAIN);
    lv_obj_set_style_text_color(l, lv_color_hex(color), LV_PART_MAIN);
    lv_label_set_text(l, "");
    return l;
}

static lv_obj_t *mk_page(gal_ui_t *ui, gal_page_t page)
{
    lv_obj_t *p = lv_obj_create(lv_screen_active());
    lv_obj_remove_style_all(p);
    lv_obj_set_size(p, GAL_UI_W, GAL_UI_H);
    lv_obj_set_pos(p, 0, 0);
    lv_obj_set_style_bg_color(p, lv_color_hex(COL_BG), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(p, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_remove_flag(p, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(p, LV_OBJ_FLAG_HIDDEN);
    ui->pages[page] = p;
    return p;
}

static void list_init(gal_ui_t *ui, gal_list_t *l, gal_page_t page, lv_obj_t *parent, int x,
                      int y, int w, int row_h, int cap, const lv_font_t *font)
{
    (void)ui;
    memset(l, 0, sizeof(*l));
    l->cap = cap > GAL_ROWS_MAX ? GAL_ROWS_MAX : cap;
    l->row_h = row_h;
    l->x = x;
    l->y = y;
    l->w = w;
    l->cursor = lv_obj_create(parent);
    lv_obj_remove_style_all(l->cursor);
    lv_obj_set_size(l->cursor, 3, row_h - 5);
    lv_obj_set_style_bg_color(l->cursor, lv_color_hex(COL_ACCENT), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(l->cursor, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_add_flag(l->cursor, LV_OBJ_FLAG_HIDDEN);
    for (int i = 0; i < l->cap; i++) {
        lv_obj_t *row = lv_obj_create(parent);
        lv_obj_remove_style_all(row);
        lv_obj_set_size(row, w, row_h);
        lv_obj_set_pos(row, x, y + i * row_h);
        lv_obj_remove_flag(row, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_add_flag(row, LV_OBJ_FLAG_HIDDEN);
        lv_obj_set_style_radius(row, 3, LV_PART_MAIN);
        lv_obj_t *lab = mk_label(row, font, COL_TEXT);
        lv_obj_set_pos(lab, 9, 1);
        lv_obj_set_width(lab, w - 14);
        lv_label_set_long_mode(lab, LV_LABEL_LONG_CLIP);
        lv_obj_t *val = mk_label(row, font, COL_DIM);
        lv_obj_set_width(val, w / 2);
        lv_obj_set_pos(val, w / 2 - 4, 1);
        lv_label_set_long_mode(val, LV_LABEL_LONG_CLIP);
        lv_obj_set_style_text_align(val, LV_TEXT_ALIGN_RIGHT, LV_PART_MAIN);
        l->rows[i] = row;
        l->labels[i] = lab;
        l->values[i] = val;
    }
}

static int window_top(const gal_list_t *l, int count, int sel, int want)
{
    int top = want;
    if (count <= l->cap) return 0;
    if (sel < top) top = sel;
    if (sel >= top + l->cap) top = sel - l->cap + 1;
    if (top > count - l->cap) top = count - l->cap;
    if (top < 0) top = 0;
    return top;
}

static void list_fill(gal_list_t *l, const char *const *labels, const char *const *values,
                      int count, int sel)
{
    const int top = window_top(l, count, sel, l->window_top);
    l->window_top = top;
    for (int i = 0; i < l->cap; i++) {
        const int idx = top + i;
        if (idx >= count) {
            lv_obj_add_flag(l->rows[i], LV_OBJ_FLAG_HIDDEN);
            continue;
        }
        lv_obj_remove_flag(l->rows[i], LV_OBJ_FLAG_HIDDEN);
        lv_label_set_text(l->labels[i], labels && labels[idx] ? labels[idx] : "");
        if (values && values[idx] && values[idx][0]) {
            lv_label_set_text(l->values[i], values[idx]);
            lv_obj_remove_flag(l->values[i], LV_OBJ_FLAG_HIDDEN);
        } else {
            lv_label_set_text(l->values[i], "");
            lv_obj_add_flag(l->values[i], LV_OBJ_FLAG_HIDDEN);
        }
        const bool selected = (idx == sel);
        // 每个可见选项都有自己的可读底条（只覆盖该行，不铺满全屏）：
        // 未选中也用深色半透明底保证文字可读，选中行更实、对比更明显。
        lv_obj_set_style_bg_color(l->rows[i], lv_color_hex(selected ? COL_SEL_ON : COL_SEL),
                                  LV_PART_MAIN);
        lv_obj_set_style_bg_opa(l->rows[i], selected ? LV_OPA_COVER : LV_OPA_60, LV_PART_MAIN);
        lv_obj_move_foreground(l->rows[i]);
    }
    if (count > 0 && sel >= top && sel < top + l->cap) {
        lv_obj_set_pos(l->cursor, l->x + 3, l->y + (sel - top) * l->row_h + 2);
        lv_obj_remove_flag(l->cursor, LV_OBJ_FLAG_HIDDEN);
        lv_obj_move_foreground(l->cursor);
    } else {
        lv_obj_add_flag(l->cursor, LV_OBJ_FLAG_HIDDEN);
    }
}

// Window-relative fill for lists whose full label set is too large for a bounded
// static array. labels[i]/values[i] describe item first+i, not item i.
static void list_fill_window(gal_list_t *l, const char *const *labels,
                             const char *const *values, int count, int sel, int first)
{
    int top = first;
    if (count <= l->cap) {
        top = 0;
    } else {
        if (top > count - l->cap) top = count - l->cap;
        if (top < 0) top = 0;
    }
    l->window_top = top;
    for (int i = 0; i < l->cap; i++) {
        const int idx = top + i;
        if (idx >= count) {
            lv_obj_add_flag(l->rows[i], LV_OBJ_FLAG_HIDDEN);
            continue;
        }
        lv_obj_remove_flag(l->rows[i], LV_OBJ_FLAG_HIDDEN);
        lv_label_set_text(l->labels[i], labels && labels[i] ? labels[i] : "");
        if (values && values[i] && values[i][0]) {
            lv_label_set_text(l->values[i], values[i]);
            lv_obj_remove_flag(l->values[i], LV_OBJ_FLAG_HIDDEN);
        } else {
            lv_label_set_text(l->values[i], "");
            lv_obj_add_flag(l->values[i], LV_OBJ_FLAG_HIDDEN);
        }
        const bool selected = (idx == sel);
        lv_obj_set_style_bg_color(l->rows[i], lv_color_hex(selected ? COL_SEL_ON : COL_SEL),
                                  LV_PART_MAIN);
        lv_obj_set_style_bg_opa(l->rows[i], selected ? LV_OPA_COVER : LV_OPA_60, LV_PART_MAIN);
        lv_obj_move_foreground(l->rows[i]);
    }
    if (count > 0 && sel >= top && sel < top + l->cap) {
        lv_obj_set_pos(l->cursor, l->x + 3, l->y + (sel - top) * l->row_h + 2);
        lv_obj_remove_flag(l->cursor, LV_OBJ_FLAG_HIDDEN);
        lv_obj_move_foreground(l->cursor);
    } else {
        lv_obj_add_flag(l->cursor, LV_OBJ_FLAG_HIDDEN);
    }
}

int gal_ui_list_window_top(const gal_ui_t *ui, int count, int sel)
{
    if (!ui) return 0;
    return window_top(&ui->list, count, sel, ui->list.window_top);
}

bool gal_ui_create(gal_ui_t *ui, const lv_font_t *small, const lv_font_t *large)
{
    memset(ui, 0, sizeof(*ui));
    ui->font_small = small;
    ui->font_large = large;
    ui->panel_opa = 70;

    lv_obj_t *scr = lv_screen_active();
    lv_obj_set_style_bg_color(scr, lv_color_hex(COL_BG), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, LV_PART_MAIN);

    // ---- 启动页 ----
    lv_obj_t *p = mk_page(ui, GAL_PAGE_START);
    ui->brand = mk_label(p, large, COL_TEXT);
    lv_obj_set_width(ui->brand, GAL_UI_W);
    lv_obj_set_style_text_align(ui->brand, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN);
    lv_obj_set_pos(ui->brand, 0, 80);
    ui->brand_sub = mk_label(p, small, COL_DIM);
    lv_obj_set_width(ui->brand_sub, GAL_UI_W);
    lv_obj_set_style_text_align(ui->brand_sub, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN);
    lv_obj_set_pos(ui->brand_sub, 0, 108);
    ui->start_hint = mk_label(p, small, COL_DIM);
    lv_obj_set_width(ui->start_hint, GAL_UI_W);
    lv_obj_set_style_text_align(ui->start_hint, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN);
    lv_obj_set_pos(ui->start_hint, 0, 200);

    // ---- 标题页（封面 + 菜单） ----
    p = mk_page(ui, GAL_PAGE_TITLE);
    ui->title_art = lv_obj_create(p);
    lv_obj_remove_style_all(ui->title_art);
    lv_obj_set_size(ui->title_art, GAL_UI_W, GAL_STAGE_H);
    lv_obj_set_pos(ui->title_art, 0, 0);
    lv_obj_add_flag(ui->title_art, LV_OBJ_FLAG_HIDDEN);
    lv_obj_remove_flag(ui->title_art, LV_OBJ_FLAG_SCROLLABLE);
    for (int i = 0; i < 3; i++) {
        ui->title_strips[i] = lv_image_create(ui->title_art);
        // 标题图与正文同一新几何：225x43 分带（42 源行 + 1 guard），366/256 缩放。
        lv_obj_set_size(ui->title_strips[i], 225, 43);
        lv_image_set_inner_align(ui->title_strips[i], LV_IMAGE_ALIGN_TOP_LEFT);
        lv_obj_set_pos(ui->title_strips[i], 0, i * 60);
        lv_image_set_pivot(ui->title_strips[i], 0, 0);
        lv_image_set_scale(ui->title_strips[i], 366);
        lv_obj_add_flag(ui->title_strips[i], LV_OBJ_FLAG_OVERFLOW_VISIBLE);
    }
    ui->title_header = mk_label(p, small, COL_ACCENT);
    lv_obj_set_pos(ui->title_header, 10, 4);
    lv_obj_set_width(ui->title_header, 300);
    lv_label_set_long_mode(ui->title_header, LV_LABEL_LONG_CLIP);
    list_init(ui, &ui->title_list, GAL_PAGE_TITLE, p, 12, 26, 296, 24, 8, small);

    // ---- 剧情页 ----
    p = mk_page(ui, GAL_PAGE_GAME);
    ui->stage = lv_obj_create(p);
    lv_obj_remove_style_all(ui->stage);
    lv_obj_set_size(ui->stage, GAL_UI_W, GAL_STAGE_H);
    lv_obj_set_pos(ui->stage, 0, 0);
    lv_obj_remove_flag(ui->stage, LV_OBJ_FLAG_SCROLLABLE);
    for (int i = 0; i < 3; i++) {
        ui->stage_strips[i] = lv_image_create(ui->stage);
        // 对象尺寸 = 源尺寸；scale(512)+pivot(0,0) 把 160x30 画成 320x60 并从对象左上角起。
        lv_obj_set_size(ui->stage_strips[i], 225, 43);
        lv_image_set_inner_align(ui->stage_strips[i], LV_IMAGE_ALIGN_TOP_LEFT);
        lv_obj_set_pos(ui->stage_strips[i], 0, i * 60);
        lv_image_set_pivot(ui->stage_strips[i], 0, 0);
        // 224x126 -> 320x180：1.4297x = 366/256（非整数，靠 +1 行/列 guard 消接缝）。
        lv_image_set_scale(ui->stage_strips[i], 366);
        // 放大后的内容会超出对象自身的 160x30 边界，必须允许溢出，
        // 否则 LVGL 会按对象尺寸裁掉右边两列/底行。
        lv_obj_add_flag(ui->stage_strips[i], LV_OBJ_FLAG_OVERFLOW_VISIBLE);
        lv_obj_add_flag(ui->stage_strips[i], LV_OBJ_FLAG_HIDDEN);
    }
    // 章节/状态放在屏幕顶部、阅读图之上（半透明条，image 仍完整 320x180）。
    ui->topbar = lv_obj_create(p);
    lv_obj_remove_style_all(ui->topbar);
    lv_obj_set_size(ui->topbar, GAL_UI_W, GAL_TOPBAR_H);
    lv_obj_set_pos(ui->topbar, 0, 0);
    lv_obj_set_style_bg_color(ui->topbar, lv_color_hex(COL_PANEL), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(ui->topbar, LV_OPA_60, LV_PART_MAIN);
    lv_obj_remove_flag(ui->topbar, LV_OBJ_FLAG_SCROLLABLE);
    ui->chapter = mk_label(ui->topbar, small, COL_TEXT);
    lv_obj_set_pos(ui->chapter, GAL_TEXT_X, 0);
    lv_obj_set_width(ui->chapter, 196);
    lv_label_set_long_mode(ui->chapter, LV_LABEL_LONG_CLIP);
    ui->status = mk_label(ui->topbar, small, COL_ACCENT);
    // chapter 占 6..201；status 从 204 起、宽 110（右缘 313），两槽不再重叠 2 列。
    lv_obj_set_pos(ui->status, 204, 0);
    lv_obj_set_width(ui->status, 110);
    lv_obj_set_style_text_align(ui->status, LV_TEXT_ALIGN_RIGHT, LV_PART_MAIN);
    lv_label_set_long_mode(ui->status, LV_LABEL_LONG_CLIP);
    ui->notice = mk_label(p, small, COL_ACCENT);
    lv_obj_set_pos(ui->notice, 4, 160);
    lv_obj_set_width(ui->notice, 312);
    lv_obj_set_style_text_align(ui->notice, LV_TEXT_ALIGN_RIGHT, LV_PART_MAIN);
    lv_label_set_long_mode(ui->notice, LV_LABEL_LONG_CLIP);
    ui->battery = mk_label(p, small, COL_DIM);
    lv_obj_set_pos(ui->battery, 270, 218);
    lv_obj_set_width(ui->battery, 48);
    lv_obj_set_style_text_align(ui->battery, LV_TEXT_ALIGN_RIGHT, LV_PART_MAIN);
    lv_label_set_long_mode(ui->battery, LV_LABEL_LONG_CLIP);

    ui->panel = lv_obj_create(p);
    lv_obj_remove_style_all(ui->panel);
    lv_obj_set_size(ui->panel, GAL_UI_W, GAL_PANEL_H);
    lv_obj_set_pos(ui->panel, 0, GAL_PANEL_Y);
    lv_obj_set_style_bg_color(ui->panel, lv_color_hex(COL_PANEL), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(ui->panel, LV_OPA_70, LV_PART_MAIN);
    lv_obj_set_style_border_color(ui->panel, lv_color_hex(0x24303f), LV_PART_MAIN);
    lv_obj_set_style_border_width(ui->panel, 1, LV_PART_MAIN);
    lv_obj_set_style_border_side(ui->panel, LV_BORDER_SIDE_TOP, LV_PART_MAIN);
    lv_obj_remove_flag(ui->panel, LV_OBJ_FLAG_SCROLLABLE);

    // 正文从面板第一行开始：16px 3 行(19)，20px 2 行(23)。
    ui->text = mk_label(ui->panel, small, COL_TEXT);
    lv_obj_set_pos(ui->text, GAL_TEXT_X, 1);
    lv_obj_set_width(ui->text, GAL_TEXT_W);
    lv_obj_set_height(ui->text, GAL_PANEL_H - 2);
    lv_label_set_long_mode(ui->text, LV_LABEL_LONG_CLIP);
    lv_obj_set_style_text_line_space(ui->text, 0, LV_PART_MAIN);

    // ---- 选项页 ----
    p = mk_page(ui, GAL_PAGE_CHOICE);
    ui->choice_prompt = mk_label(p, small, COL_ACCENT);
    lv_obj_set_pos(ui->choice_prompt, 8, 4);
    lv_obj_set_width(ui->choice_prompt, 304);
    lv_label_set_long_mode(ui->choice_prompt, LV_LABEL_LONG_CLIP);
    list_init(ui, &ui->choice_list, GAL_PAGE_CHOICE, p, 8, 28, 304, 24, 8, small);

    // ---- 通用列表页 ----
    p = mk_page(ui, GAL_PAGE_LIST);
    ui->list_header = mk_label(p, small, COL_ACCENT);
    lv_obj_set_pos(ui->list_header, 8, 4);
    lv_obj_set_width(ui->list_header, 304);
    lv_label_set_long_mode(ui->list_header, LV_LABEL_LONG_CLIP);
    ui->list_footer = mk_label(p, small, COL_DIM);
    lv_obj_set_pos(ui->list_footer, 8, 226);
    lv_obj_set_width(ui->list_footer, 304);
    lv_obj_set_style_text_align(ui->list_footer, LV_TEXT_ALIGN_RIGHT, LV_PART_MAIN);
    lv_label_set_long_mode(ui->list_footer, LV_LABEL_LONG_CLIP);
    list_init(ui, &ui->list, GAL_PAGE_LIST, p, 8, 26, 304, 23, 8, small);

    // ---- CG 查看 ----
    p = mk_page(ui, GAL_PAGE_CG_VIEW);
    ui->cg_img = lv_image_create(p);
    lv_obj_set_pos(ui->cg_img, 0, 0);
    ui->cg_caption = mk_label(p, small, COL_TEXT);
    lv_obj_set_pos(ui->cg_caption, 6, 186);
    lv_obj_set_width(ui->cg_caption, 308);
    lv_label_set_long_mode(ui->cg_caption, LV_LABEL_LONG_CLIP);

    // ---- OP ----
    p = mk_page(ui, GAL_PAGE_OP);
    ui->op_img = lv_image_create(p);
    lv_obj_set_pos(ui->op_img, 0, 0);
    lv_obj_set_size(ui->op_img, GAL_UI_W, GAL_STAGE_H);
    lv_image_set_pivot(ui->op_img, 0, 0);
    lv_image_set_scale(ui->op_img, 366);   // 无 OP 视频；对象保留但永不显示
    lv_obj_add_flag(ui->op_img, LV_OBJ_FLAG_OVERFLOW_VISIBLE);
    lv_image_set_inner_align(ui->op_img, LV_IMAGE_ALIGN_TOP_LEFT);
    lv_obj_add_flag(ui->op_img, LV_OBJ_FLAG_HIDDEN);

    // ---- 结局 / 关于 / 错误 ----
    p = mk_page(ui, GAL_PAGE_ENDING);
    ui->ending_title = mk_label(p, large, COL_TEXT);
    lv_obj_set_width(ui->ending_title, GAL_UI_W);
    lv_obj_set_style_text_align(ui->ending_title, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN);
    lv_obj_set_pos(ui->ending_title, 0, 92);
    ui->ending_sub = mk_label(p, small, COL_DIM);
    lv_obj_set_width(ui->ending_sub, GAL_UI_W);
    lv_obj_set_style_text_align(ui->ending_sub, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN);
    lv_obj_set_pos(ui->ending_sub, 0, 122);

    p = mk_page(ui, GAL_PAGE_ABOUT);
    ui->about_text = mk_label(p, small, COL_TEXT);
    lv_obj_set_pos(ui->about_text, 8, 6);
    lv_obj_set_width(ui->about_text, 304);
    lv_label_set_long_mode(ui->about_text, LV_LABEL_LONG_WRAP);

    p = mk_page(ui, GAL_PAGE_ERROR);
    ui->error_text = mk_label(p, small, COL_TEXT);
    lv_obj_set_pos(ui->error_text, 8, 24);
    lv_obj_set_width(ui->error_text, 304);
    lv_label_set_long_mode(ui->error_text, LV_LABEL_LONG_WRAP);

    gal_ui_show_page(ui, GAL_PAGE_START);
    return true;
}

void gal_ui_show_page(gal_ui_t *ui, gal_page_t page)
{
    if (page < 0 || page >= GAL_PAGE_COUNT || !ui->pages[page]) return;
    if (!lv_obj_has_flag(ui->pages[page], LV_OBJ_FLAG_HIDDEN)) return;
    for (int i = 0; i < GAL_PAGE_COUNT; i++) {
        if (!ui->pages[i]) continue;
        if (i == (int)page) {
            lv_obj_remove_flag(ui->pages[i], LV_OBJ_FLAG_HIDDEN);
            lv_obj_move_foreground(ui->pages[i]);
        } else {
            lv_obj_add_flag(ui->pages[i], LV_OBJ_FLAG_HIDDEN);
        }
    }
}

void gal_ui_set_brand(gal_ui_t *ui, const char *title, const char *sub)
{
    if (ui->brand) lv_label_set_text(ui->brand, title ? title : "");
    if (ui->brand_sub) lv_label_set_text(ui->brand_sub, sub ? sub : "");
}

void gal_ui_set_start_hint(gal_ui_t *ui, const char *hint)
{
    if (ui->start_hint) lv_label_set_text(ui->start_hint, hint ? hint : "");
}

void gal_ui_set_stage(gal_ui_t *ui, const struct gal_media_stage_s *stage, const char *chapter)
{
    if (!ui->stage) return;
    if (!stage) {
        for (int i = 0; i < 3; i++) {
            if (ui->stage_strips[i]) lv_obj_add_flag(ui->stage_strips[i], LV_OBJ_FLAG_HIDDEN);
        }
        ui->stage_bound = false;
    } else if (!ui->stage_bound || ui->last_stage != stage ||
               ui->last_stage_generation != stage->generation) {
        for (int i = 0; i < 3 && i < stage->count; i++) {
            lv_image_set_src(ui->stage_strips[i], stage->strips[i]);
            lv_obj_remove_flag(ui->stage_strips[i], LV_OBJ_FLAG_HIDDEN);
        }
        ui->last_stage = stage;
        ui->last_stage_generation = stage->generation;
        ui->stage_bound = true;
    }
    const char *label = chapter ? chapter : "";
    if (ui->chapter && strcmp(lv_label_get_text(ui->chapter), label) != 0)
        lv_label_set_text(ui->chapter, label);
}

void gal_ui_set_title_stage(gal_ui_t *ui, const struct gal_media_stage_s *stage)
{
    if (!ui->title_art) return;
    if (!stage) {
        lv_obj_add_flag(ui->title_art, LV_OBJ_FLAG_HIDDEN);
        return;
    }
    lv_obj_remove_flag(ui->title_art, LV_OBJ_FLAG_HIDDEN);
    for (int i = 0; i < 3 && i < stage->count; i++) {
        lv_image_set_src(ui->title_strips[i], stage->strips[i]);
    }
}

void gal_ui_set_status(gal_ui_t *ui, const char *status)
{
    const char *label = status ? status : "";
    if (ui->status && strcmp(lv_label_get_text(ui->status), label) != 0)
        lv_label_set_text(ui->status, label);
}

void gal_ui_set_battery(gal_ui_t *ui, int percent)
{
    if (!ui->battery) return;
    if (percent < 0) {
        lv_label_set_text(ui->battery, "");
        return;
    }
    char buf[12];
    snprintf(buf, sizeof(buf), "%d%%", percent);
    lv_label_set_text(ui->battery, buf);
}

void gal_ui_set_notice(gal_ui_t *ui, const char *notice)
{
    if (ui->notice) lv_label_set_text(ui->notice, notice ? notice : "");
}

void gal_ui_set_text(gal_ui_t *ui, const char *page_text, uint32_t ms_per_char)
{
    const char *t = page_text ? page_text : "";
    size_t len = strlen(t);
    if (len >= sizeof(ui->typing_target)) {
        len = sizeof(ui->typing_target) - 1;
    }
    memcpy(ui->typing_target, t, len);
    ui->typing_target[len] = 0;
    ui->typing_total = (uint32_t)len;
    ui->typing_shown = 0;
    ui->typing_step_ms = ms_per_char;
    ui->typing_accum_ms = 0;
    ui->typing_active = (ms_per_char > 0);
    if (ui->typing_active) {
        lv_label_set_text(ui->text, "");
    } else {
        ui->typing_shown = ui->typing_total;
        lv_label_set_text(ui->text, ui->typing_target);
    }
}

void gal_ui_reveal_all(gal_ui_t *ui)
{
    ui->typing_active = false;
    ui->typing_shown = ui->typing_total;
    lv_label_set_text(ui->text, ui->typing_target);
}

bool gal_ui_typing(const gal_ui_t *ui)
{
    return ui->typing_active;
}

bool gal_ui_typing_tick(gal_ui_t *ui, uint32_t elapsed_ms)
{
    if (!ui->typing_active) return false;
    if (ui->typing_step_ms == 0) {
        gal_ui_reveal_all(ui);
        return true;
    }
    ui->typing_accum_ms += elapsed_ms;
    if (ui->typing_accum_ms < ui->typing_step_ms) return false;
    uint32_t steps = ui->typing_accum_ms / ui->typing_step_ms;
    ui->typing_accum_ms %= ui->typing_step_ms;
    if (steps > 24) steps = 24;
    while (steps-- && ui->typing_shown < ui->typing_total) {
        ui->typing_shown++;
        while (ui->typing_shown < ui->typing_total &&
               ((uint8_t)ui->typing_target[ui->typing_shown] & 0xC0) == 0x80) {
            ui->typing_shown++;
        }
    }
    // 不在这里开 1 KB 栈缓冲:输入任务的栈只有几 KB,直接临时截断 target。
    const char saved = ui->typing_target[ui->typing_shown];
    ui->typing_target[ui->typing_shown] = 0;
    lv_label_set_text(ui->text, ui->typing_target);
    ui->typing_target[ui->typing_shown] = saved;
    if (ui->typing_shown >= ui->typing_total) {
        ui->typing_active = false;
        return true;
    }
    return false;
}

int gal_ui_text_lines(const gal_ui_t *ui)
{
    return ui->large_font ? GAL_TEXT_LINES_LARGE : GAL_TEXT_LINES_SMALL;
}

int gal_ui_chars_per_line(const gal_ui_t *ui)
{
    return ui->large_font ? GAL_CHARS_PER_LINE_LARGE : GAL_CHARS_PER_LINE_SMALL;
}

void gal_ui_set_title_rows(gal_ui_t *ui, const char *header, const char *const *labels,
                           int count, int sel)
{
    if (ui->title_header) lv_label_set_text(ui->title_header, header ? header : "");
    list_fill(&ui->title_list, labels, NULL, count, sel);
}

void gal_ui_set_choice(gal_ui_t *ui, const char *prompt, const char *const *labels, int count,
                       int sel)
{
    if (ui->choice_prompt) lv_label_set_text(ui->choice_prompt, prompt ? prompt : "");
    list_fill(&ui->choice_list, labels, NULL, count, sel);
}

void gal_ui_set_list(gal_ui_t *ui, const char *header, const char *footer,
                     const char *const *labels, const char *const *values, int count, int sel)
{
    if (ui->list_header) lv_label_set_text(ui->list_header, header ? header : "");
    if (ui->list_footer) lv_label_set_text(ui->list_footer, footer ? footer : "");
    list_fill(&ui->list, labels, values, count, sel);
}

void gal_ui_set_list_window(gal_ui_t *ui, const char *header, const char *footer,
                            const char *const *labels, const char *const *values,
                            int count, int sel, int first)
{
    if (ui->list_header) lv_label_set_text(ui->list_header, header ? header : "");
    if (ui->list_footer) lv_label_set_text(ui->list_footer, footer ? footer : "");
    list_fill_window(&ui->list, labels, values, count, sel, first);
}

void gal_ui_set_list_footer(gal_ui_t *ui, const char *text)
{
    if (ui && ui->list_footer) lv_label_set_text(ui->list_footer, text ? text : "");
}

void gal_ui_set_list_row_enabled(gal_ui_t *ui, int row, bool enabled)
{
    const int i = row - ui->list.window_top;
    if (i < 0 || i >= ui->list.cap) return;
    lv_obj_set_style_text_color(ui->list.labels[i],
                                lv_color_hex(enabled ? COL_TEXT : COL_DISABLED), LV_PART_MAIN);
}

void gal_ui_set_cg(gal_ui_t *ui, const lv_image_dsc_t *dsc, const char *caption)
{
    if (dsc) {
        lv_image_set_src(ui->cg_img, dsc);
        lv_obj_set_pos(ui->cg_img, 0, 0);
        lv_obj_set_size(ui->cg_img, GAL_UI_W, GAL_STAGE_H);
        lv_image_set_pivot(ui->cg_img, 0, 0);
        lv_image_set_scale(ui->cg_img, 366);   // 224x126 -> 320x180
        lv_obj_add_flag(ui->cg_img, LV_OBJ_FLAG_OVERFLOW_VISIBLE);
        lv_image_set_inner_align(ui->cg_img, LV_IMAGE_ALIGN_TOP_LEFT);
        lv_obj_remove_flag(ui->cg_img, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_add_flag(ui->cg_img, LV_OBJ_FLAG_HIDDEN);
    }
    if (ui->cg_caption) lv_label_set_text(ui->cg_caption, caption ? caption : "");
}

void gal_ui_set_op(gal_ui_t *ui, const lv_image_dsc_t *dsc)
{
    if (!ui->op_img) return;
    if (!dsc) {
        lv_obj_add_flag(ui->op_img, LV_OBJ_FLAG_HIDDEN);
        return;
    }
    lv_obj_remove_flag(ui->op_img, LV_OBJ_FLAG_HIDDEN);
    lv_image_set_src(ui->op_img, dsc);
}

void gal_ui_set_ending(gal_ui_t *ui, const char *title, const char *sub)
{
    if (ui->ending_title) lv_label_set_text(ui->ending_title, title ? title : "");
    if (ui->ending_sub) lv_label_set_text(ui->ending_sub, sub ? sub : "");
}

void gal_ui_set_about(gal_ui_t *ui, const char *text)
{
    if (ui->about_text) lv_label_set_text(ui->about_text, text ? text : "");
}

void gal_ui_set_error(gal_ui_t *ui, const char *text)
{
    if (ui->error_text) lv_label_set_text(ui->error_text, text ? text : "");
}

void gal_ui_set_title_art(gal_ui_t *ui, const lv_image_dsc_t *dsc)
{
    (void)ui;
    (void)dsc;
}

void gal_ui_set_font_tier(gal_ui_t *ui, bool large)
{
    ui->large_font = large;
    if (ui->text) {
        lv_obj_set_style_text_font(ui->text, large ? ui->font_large : ui->font_small,
                                   LV_PART_MAIN);
        lv_obj_set_style_text_line_space(ui->text, 0, LV_PART_MAIN);
    }
}

void gal_ui_set_panel_transparency(gal_ui_t *ui, uint8_t percent)
{
    if (percent > 55) percent = 55;
    const uint8_t opa = (uint8_t)(((100u - percent) * 255u) / 100u);
    ui->panel_opa = opa;
    if (ui->panel) lv_obj_set_style_bg_opa(ui->panel, opa, LV_PART_MAIN);
}
