// main/gal/gal_ui.h —— 《魔法使之夜》移植的 LVGL 界面层（320×240 横屏）。
//
// 版面（与上游 REDMI Watch 5 版面同构，按 320×240 重排）：
//   y   0..179  剧情舞台：16:9 全宽 320×180（背景 + 立绘合成图）
//   y 180..239  对话框：60 px 贴底，16px 档 3 行、20px 档 2 行
// 章节名/状态（自动、快进）叠在舞台左上/右上；名牌与正文都在面板内。
//
// 内部把「菜单/存档/读档/设置/历史/鉴赏/章节/关于」合并成同一个可复用列表页：
// 同一时刻只会显示一个列表，页面标题与行内容由 gal_app 提供，避免为每一屏
// 都常驻一批行对象（真机教训：常驻行对象会吃掉 LVGL 池并拖垮绘制）。
//
// 本模块只画“给定内容”，页面与按键语义在 gal_app.c；图像解码/合成在 gal_media.c。
#pragma once

#include "lvgl.h"

#include <stdbool.h>
#include <stdint.h>

#define GAL_UI_W 320
#define GAL_UI_H 240
#define GAL_STAGE_H 180
#define GAL_PANEL_Y GAL_STAGE_H
#define GAL_PANEL_H (GAL_UI_H - GAL_STAGE_H)

#define GAL_TEXT_X 6
// 顶部章节/状态槽（压在阅读图上方，与正文面板不相交）
#define GAL_TOPBAR_H 19
#define GAL_TEXT_W (GAL_UI_W - 2 * GAL_TEXT_X)
#define GAL_TEXT_LINES_SMALL 3
#define GAL_TEXT_LINES_LARGE 2
#define GAL_CHARS_PER_LINE_SMALL 19
#define GAL_CHARS_PER_LINE_LARGE 15

#define GAL_ROWS_MAX 8
#define GAL_TEXT_CAP 1024
#define GAL_LABEL_CAP 128

typedef enum {
    GAL_PAGE_START = 0,
    GAL_PAGE_TITLE,
    GAL_PAGE_GAME,
    GAL_PAGE_CHOICE,
    GAL_PAGE_LIST,
    GAL_PAGE_CG_VIEW,
    GAL_PAGE_OP,
    GAL_PAGE_ENDING,
    GAL_PAGE_ABOUT,
    GAL_PAGE_ERROR,
    GAL_PAGE_COUNT,
} gal_page_t;

typedef struct {
    lv_obj_t *rows[GAL_ROWS_MAX];
    lv_obj_t *labels[GAL_ROWS_MAX];
    lv_obj_t *values[GAL_ROWS_MAX];
    lv_obj_t *cursor;
    int cap;
    int row_h;
    int x, y, w;
    int window_top;
} gal_list_t;

typedef struct {
    lv_obj_t *pages[GAL_PAGE_COUNT];

    lv_obj_t *brand;
    lv_obj_t *brand_sub;
    lv_obj_t *start_hint;

    lv_obj_t *title_art;
    lv_obj_t *title_header;
    gal_list_t title_list;

    lv_obj_t *stage;                 // 三条分带的父容器
    lv_obj_t *stage_strips[3];
    lv_obj_t *title_strips[3];
    lv_obj_t *op_img;
    lv_obj_t *topbar;
    lv_obj_t *chapter;
    lv_obj_t *status;
    lv_obj_t *battery;
    lv_obj_t *notice;
    lv_obj_t *panel;
    lv_obj_t *text;
    gal_list_t choice_list;
    lv_obj_t *choice_prompt;

    lv_obj_t *list_header;
    lv_obj_t *list_footer;
    gal_list_t list;

    lv_obj_t *cg_img;
    lv_obj_t *cg_caption;
    lv_obj_t *ending_title;
    lv_obj_t *ending_sub;
    lv_obj_t *about_text;
    lv_obj_t *error_text;

    const lv_font_t *font_small;
    const lv_font_t *font_large;

    bool large_font;
    uint8_t panel_opa;

    char typing_target[GAL_TEXT_CAP];
    uint32_t typing_total;
    uint32_t typing_shown;
    uint32_t typing_step_ms;
    uint32_t typing_accum_ms;
    bool typing_active;
    const void *last_stage;
    uint32_t last_stage_generation;
    bool stage_bound;
} gal_ui_t;

bool gal_ui_create(gal_ui_t *ui, const lv_font_t *small, const lv_font_t *large);
void gal_ui_show_page(gal_ui_t *ui, gal_page_t page);
void gal_ui_set_brand(gal_ui_t *ui, const char *title, const char *sub);
void gal_ui_set_start_hint(gal_ui_t *ui, const char *hint);

struct gal_media_stage_s;
void gal_ui_set_stage(gal_ui_t *ui, const struct gal_media_stage_s *stage, const char *chapter);
void gal_ui_set_status(gal_ui_t *ui, const char *status);
void gal_ui_set_battery(gal_ui_t *ui, int percent);
void gal_ui_set_notice(gal_ui_t *ui, const char *notice);

void gal_ui_set_text(gal_ui_t *ui, const char *page_text, uint32_t ms_per_char);
void gal_ui_reveal_all(gal_ui_t *ui);
bool gal_ui_typing(const gal_ui_t *ui);
bool gal_ui_typing_tick(gal_ui_t *ui, uint32_t elapsed_ms);
int gal_ui_text_lines(const gal_ui_t *ui);
int gal_ui_chars_per_line(const gal_ui_t *ui);

void gal_ui_set_title_rows(gal_ui_t *ui, const char *header, const char *const *labels,
                           int count, int sel);
void gal_ui_set_choice(gal_ui_t *ui, const char *prompt, const char *const *labels,
                       int count, int sel);
void gal_ui_set_list(gal_ui_t *ui, const char *header, const char *footer,
                     const char *const *labels, const char *const *values, int count, int sel);
int gal_ui_list_window_top(const gal_ui_t *ui, int count, int sel);
void gal_ui_set_list_window(gal_ui_t *ui, const char *header, const char *footer,
                            const char *const *labels, const char *const *values,
                            int count, int sel, int first);
void gal_ui_set_list_row_enabled(gal_ui_t *ui, int row, bool enabled);
void gal_ui_set_list_footer(gal_ui_t *ui, const char *text);

void gal_ui_set_cg(gal_ui_t *ui, const lv_image_dsc_t *dsc, const char *caption);
void gal_ui_set_title_stage(gal_ui_t *ui, const struct gal_media_stage_s *stage);
void gal_ui_set_op(gal_ui_t *ui, const lv_image_dsc_t *dsc);
void gal_ui_set_ending(gal_ui_t *ui, const char *title, const char *sub);
void gal_ui_set_about(gal_ui_t *ui, const char *text);
void gal_ui_set_error(gal_ui_t *ui, const char *text);
void gal_ui_set_title_art(gal_ui_t *ui, const lv_image_dsc_t *dsc);

void gal_ui_set_font_tier(gal_ui_t *ui, bool large);
void gal_ui_set_panel_transparency(gal_ui_t *ui, uint8_t percent);
