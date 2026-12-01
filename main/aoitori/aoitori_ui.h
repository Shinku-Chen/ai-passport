// main/aoitori/aoitori_ui.h —— 羽毛主题阅读/菜单界面。
#pragma once

#include "aoitori_pack.h"

#include <stdbool.h>
#include <stdint.h>

struct _lv_obj_t;

typedef struct {
    const char *label;
    const char *value;
    bool enabled;
} aoi_row_t;

typedef struct {
    struct _lv_obj_t *root;
    struct _lv_obj_t *content;
    struct _lv_obj_t *read_panel;
    struct _lv_obj_t *name_plate;
    struct _lv_obj_t *name_label;
    struct _lv_obj_t *body_label;
    struct _lv_obj_t *auto_label;
    struct _lv_obj_t *bottom;
    struct _lv_obj_t *bottom_title;
    struct _lv_obj_t *bottom_body;
    struct _lv_obj_t *rows[8];
    struct _lv_obj_t *row_labels[8];
    struct _lv_obj_t *row_values[8];
    struct _lv_obj_t *row_marks[8];
    uint8_t row_count;
    uint8_t font_size;
    bool ready;
} aoi_ui_t;

bool aoi_ui_init(aoi_ui_t *ui);
void aoi_ui_set_font(aoi_ui_t *ui, uint8_t size);
void aoi_ui_reading(aoi_ui_t *ui, const char *speaker, const char *body, bool auto_on);
void aoi_ui_reading_hide(aoi_ui_t *ui);
void aoi_ui_show_title(aoi_ui_t *ui, const char *title, const aoi_row_t *rows,
                       uint8_t count, uint8_t cursor, const char *footer);
void aoi_ui_show_list(aoi_ui_t *ui, const char *title, const aoi_row_t *rows,
                      uint8_t count, uint8_t cursor, const char *footer);
void aoi_ui_list_cursor(aoi_ui_t *ui, uint8_t cursor);
void aoi_ui_show_bottom(aoi_ui_t *ui, const char *title, const char *body);
void aoi_ui_hide_bottom(aoi_ui_t *ui);
void aoi_ui_show_op(aoi_ui_t *ui, const char *status);
void aoi_ui_show_fault(aoi_ui_t *ui, const char *body);
void aoi_ui_set_auto(aoi_ui_t *ui, bool on);
struct _lv_obj_t *aoi_ui_root(aoi_ui_t *ui);
