// main/air_ui.h —— LVGL 界面层：标题、正文、选项、列表、CG、结局、错误。
//
// 版面（横屏 320x240）：
//   CG 页    画布铺满 320x240，底部 46px 半透明字幕带；
//   正文页   画面 320x180，y 180..239 是正文带（60px，行 16px）。
// 标题页把 logo 画在画面左上，菜单行叠在画面右侧；列表页整屏覆盖。
#pragma once

#include "air_image.h"

#include "lvgl.h"

#include <stdbool.h>
#include <stdint.h>

// 对话框几何（320x240，画面区 320x180）：阅读页 176..240（64 高，原 90），
// CG 页只留 194..240（46 高）的字幕带，让 CG 尽量露出来。
#define AIR_PANEL_Y 180
#define AIR_PANEL_READ_H 60
#define AIR_PANEL_CG_Y 180
#define AIR_PANEL_CG_H 60

#define AIR_UI_ROWS 8
#define AIR_UI_ROW_TEXT 96
#define AIR_UI_ROW_META 96
#define AIR_UI_ROW_PREVIEW 96

typedef enum {
    AIR_PAGE_START = 0,
    AIR_PAGE_TITLE,
    AIR_PAGE_GAME,
    AIR_PAGE_CHOICE,
    AIR_PAGE_MENU,
    AIR_PAGE_LIST,
    AIR_PAGE_CG,
    AIR_PAGE_ENDING,
    AIR_PAGE_ERROR,
} air_page_t;

typedef enum {
    AIR_LIST_COMPACT = 0,   // 7 行 × 24px（菜单/设置/章节）
    AIR_LIST_CARD,          // 4 行 × 46px（存档/读档）
    AIR_LIST_HISTORY,       // 4 行 × 46px（历史）
    AIR_LIST_TITLE,         // 标题页右侧 8 行 × 21px
} air_list_style_t;

typedef struct {
    const char *text;
    const char *meta;
    const char *preview;
    bool disabled;
} air_ui_row_t;

typedef struct {
    lv_obj_t *root;
    air_canvas_t canvas;
    const lv_font_t *font;
    const lv_font_t *font_small;
    const lv_font_t *font_large;

    lv_obj_t *chapter_label;
    lv_obj_t *battery_label;
    lv_obj_t *auto_label;
    lv_obj_t *notice_label;
    lv_obj_t *notice_text;
    lv_obj_t *title_progress_label;

    lv_obj_t *panel;
    lv_obj_t *speaker_box;
    lv_obj_t *speaker_label;
    lv_obj_t *text_label;
    lv_obj_t *page_label;

    lv_obj_t *cg_caption;
    lv_obj_t *cg_hint;

    lv_obj_t *overlay;
    lv_obj_t *overlay_title;
    lv_obj_t *overlay_sub;
    lv_obj_t *overlay_footer;
    lv_obj_t *rows[AIR_UI_ROWS];
    lv_obj_t *row_text[AIR_UI_ROWS];
    lv_obj_t *row_meta[AIR_UI_ROWS];
    lv_obj_t *row_preview[AIR_UI_ROWS];
    int row_count;
    int row_selected;
    int row_top;
    air_list_style_t row_style;

    lv_obj_t *help_view;
    lv_obj_t *help_label;

    lv_obj_t *ending_title;
    lv_obj_t *ending_body;
    lv_obj_t *error_text;

    air_page_t page;
    char title_progress[48];
} air_ui_t;

// 建界面（需持有 LVGL 锁）。pixels 为 320x180 RGB565 画布缓冲。
bool air_ui_create(air_ui_t *ui, uint16_t *pixels, const lv_font_t *font_small, const lv_font_t *font_large);

void air_ui_show_page(air_ui_t *ui, air_page_t page);
void air_ui_set_chapter(air_ui_t *ui, const char *text);
void air_ui_set_battery(air_ui_t *ui, int percent);
void air_ui_set_auto(air_ui_t *ui, bool auto_mode, bool fast_forward);
void air_ui_set_panel_opacity(air_ui_t *ui, int level);
void air_ui_set_font_scale(air_ui_t *ui, bool large);

// 正文页：speaker 可为空；text 已按行插入 '\n'；page 从 1 开始。
void air_ui_set_game(air_ui_t *ui, const char *speaker, const char *text,
                        int page, int pages);
void air_ui_set_text(air_ui_t *ui, const char *text);
void air_ui_set_speaker(air_ui_t *ui, const char *speaker);
void air_ui_set_page(air_ui_t *ui, int page, int pages);

// 列表/选项：rows 在调用期间有效；UI 会把文字复制进 LVGL。
void air_ui_set_rows(air_ui_t *ui, air_list_style_t style, const char *title,
                        const char *subtitle, const char *footer, const air_ui_row_t *rows,
                        int count, int selected);
// 窗口式列表：rows 只提供当前可见行（最多 7/3 行），first 是窗口在总表中的下标。
void air_ui_set_window(air_ui_t *ui, air_list_style_t style, const char *title,
                          const char *subtitle, const char *footer, const air_ui_row_t *rows,
                          int visible, int first, int total, int selected);
void air_ui_set_choice_rows(air_ui_t *ui, const air_ui_row_t *rows, int count,
                               int selected);

// 标题页：logo 已由 app 画进画布；这里只更新菜单与进度文字。
void air_ui_set_title_rows(air_ui_t *ui, const air_ui_row_t *rows, int count,
                              int selected, const char *progress);

// CG 页：caption 两行（标签 + 差分）。
void air_ui_set_cg(air_ui_t *ui, const char *caption, const char *hint);
void air_ui_set_panel_hidden(air_ui_t *ui, bool hidden);

// Raw OP pages: hide the LVGL canvas and keep only the static top bar; the
// centered 320x180 video area is refreshed by the strip DMA path.
void air_ui_op_begin(air_ui_t *ui);
void air_ui_op_end(air_ui_t *ui);

void air_ui_set_ending(air_ui_t *ui, const char *title, const char *body);
void air_ui_set_error(air_ui_t *ui, const char *text);
void air_ui_set_notice(air_ui_t *ui, const char *text);
void air_ui_hide_notice(air_ui_t *ui);
void air_ui_set_help(air_ui_t *ui, const char *text);
void air_ui_scroll(air_ui_t *ui, int dy);

// 宿主机测试：当前可见行数/选中行。
int air_ui_row_count(const air_ui_t *ui);
int air_ui_row_selected(const air_ui_t *ui);
