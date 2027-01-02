// main/air/air_app.h -- Kanon three-button reader application state machine.
#pragma once
#include "air_engine.h"
#include "air_op_dma.h"
#include "air_store.h"
#include "air_text.h"
#include "air_ui.h"
#include <stdbool.h>
#include <stdint.h>
#define AIR_HISTORY_LINES 16
#define AIR_APP_ROWS 24
typedef struct { uint8_t btn; uint8_t ev; } air_key_t;
typedef enum {
    AIR_APP_START=0, AIR_APP_TITLE, AIR_APP_GAME, AIR_APP_CHOICE, AIR_APP_MENU, AIR_APP_SLOTS_SAVE, AIR_APP_SLOTS_LOAD,
    AIR_APP_SETTINGS, AIR_APP_HISTORY, AIR_APP_EXTRAS, AIR_APP_GALLERY, AIR_APP_GALLERY_CG,
    AIR_APP_RECALL, AIR_APP_MUSIC, AIR_APP_DIRECTORY, AIR_APP_CHAPTERS, AIR_APP_TRANSITION,
    AIR_APP_ABOUT, AIR_APP_ENDING, AIR_APP_OP, AIR_APP_CONFIRM, AIR_APP_ERROR,
} air_app_page_t;
typedef enum { AIR_GAME_NORMAL=0, AIR_GAME_CHAPTER, } air_game_mode_t;
typedef struct air_app {
    air_pack_t pack;
    air_ui_t ui;
    air_store_t store;
    air_engine_t engine;
    bool engine_valid, pack_ok, drawn_valid;
    uint16_t drawn_bg, drawn_sprite;
    air_app_page_t page, sub_return, menu_return, op_return, confirm_return, ending_return, settings_return;
    air_game_mode_t game_mode;
    int list_sel, list_top, list_count;
    air_ui_row_t rows[AIR_APP_ROWS];
    char row_text[AIR_APP_ROWS][160];
    char row_meta[AIR_APP_ROWS][64];
    char row_preview[AIR_APP_ROWS][96];
    int title_sel, menu_sel, settings_sel, history_sel, history_count, history_head;
    char history_text[AIR_HISTORY_LINES][192];
    char history_speaker[AIR_HISTORY_LINES][32];
    int slot_sel; bool slot_save_mode; int pending_slot;
    int gallery_tab, gallery_group, gallery_variant;
    bool gallery_from_recall;
    int recall_sel, recall_top, recall_group;
    uint16_t recall_frame;
    bool in_recall;
    int music_sel;
    bool music_playing;
    uint8_t music_kind;
    int chapter_route, chapter_sel, directory_sel;
    int transition_route, transition_chapter;
    int confirm_sel, confirm_action;
    uint16_t pixels[AIR_SCREEN_W * AIR_CANVAS_H];
    char text[AIR_PAGE_TEXT_CAP];
    char speaker[64];
    char chapter[96];
    char page_text[AIR_PAGE_TEXT_CAP];
    uint32_t page_offsets[AIR_MAX_PAGES + 1];
    int page_count, page_index;
    size_t typing_pos; bool typing; uint32_t type_accum;
    bool auto_mode, fast_forward; uint32_t auto_accum, ff_accum;
    uint32_t idle_ms, battery_ms, notice_ms, autosave_ms;
    int battery;
    uint16_t op_frame; uint32_t op_elapsed_ms; bool op_active, op_raw, op_fallback;
    air_op_dma_t op_dma; air_op_dma_io_t op_dma_io;
    char notice[64];
    uint16_t last_node, last_frame; bool last_valid;
    bool progress_dirty;
} air_app_t;
bool air_app_init(air_app_t *app, const uint8_t *pack_blob, uint32_t pack_size);
void air_app_key(air_app_t *app, const air_key_t *key);
void air_app_tick(air_app_t *app, uint32_t elapsed_ms);
uint32_t air_app_idle_ms(const air_app_t *app);
void air_app_flush(air_app_t *app);
void air_app_prepare_sleep(air_app_t *app);
void air_app_show_sleeping(air_app_t *app);
bool air_app_pack_ok(const air_app_t *app);
const air_pack_t *air_app_pack(const air_app_t *app);
