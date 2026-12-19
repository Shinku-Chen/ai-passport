// main/air/air_app.h -- Hamidashi three-button reader application state machine.
#pragma once

#include "air_engine.h"
#include "air_op_dma.h"
#include "air_store.h"
#include "air_text.h"
#include "air_ui.h"

#include <stdbool.h>
#include <stdint.h>

#define AIR_HISTORY_LINES 16
#define AIR_APP_ROWS 8
#define AIR_MEMORY_COUNT_MAX 32

#ifndef HAMIDASHI_PKG
#define HAMIDASHI_PKG 0
#endif

typedef struct {
    uint8_t btn;
    uint8_t ev;
} air_key_t;

typedef enum {
    AIR_APP_TITLE = 0,
    AIR_APP_GAME,
    AIR_APP_CHOICE,
    AIR_APP_MENU,
    AIR_APP_SLOTS_SAVE,
    AIR_APP_SLOTS_LOAD,
    AIR_APP_SETTINGS,
    AIR_APP_HISTORY,
    AIR_APP_EXTRAS,
    AIR_APP_GALLERY,
    AIR_APP_GALLERY_CG,
    AIR_APP_MEMORIES,
    AIR_APP_DIRECTORY,
    AIR_APP_CHAPTERS,
    AIR_APP_ABOUT,
    AIR_APP_ENDING,
    AIR_APP_HANDOFF,
    AIR_APP_OP,
    AIR_APP_CONFIRM,
    AIR_APP_ERROR,
} air_app_page_t;

typedef enum {
    AIR_GAME_NORMAL = 0,
    AIR_GAME_CHAPTER,
    AIR_GAME_MEMORY,
} air_game_mode_t;

typedef struct air_app {
    air_pack_t pack;
    air_ui_t ui;
    air_store_t store;
    air_engine_t engine;
    bool engine_valid;
    bool pack_ok;
    bool drawn_valid;
    uint16_t drawn_picture;

    air_app_page_t page;
    air_app_page_t sub_return;
    air_app_page_t menu_return;
    air_app_page_t op_return;
    air_app_page_t confirm_return;
    air_app_page_t chapter_return;
    air_app_page_t ending_return;
    air_app_page_t settings_return;
    air_game_mode_t game_mode;

    int list_sel;
    int list_top;
    int list_count;
    air_ui_row_t rows[AIR_APP_ROWS];
    char row_text[AIR_APP_ROWS][64];
    char row_meta[AIR_APP_ROWS][40];
    char row_preview[AIR_APP_ROWS][96];

    int title_sel;
    int menu_sel;
    int settings_sel;
    int history_sel;
    int history_count;
    int history_head;
    char history_text[AIR_HISTORY_LINES][192];
    char history_speaker[AIR_HISTORY_LINES][32];
    int slot_sel;
    bool slot_save_mode;
    int pending_slot;
    int gallery_group;
    int gallery_variant;
    int chapter_sel;
    int chapter_route;
    int directory_sel;
    int memory_sel;
    int confirm_sel;
    int confirm_action;

    uint16_t pixels[AIR_SCREEN_W * AIR_CANVAS_H];
    char text[AIR_PAGE_TEXT_CAP];
    char speaker[64];
    char chapter[96];
    char page_text[AIR_PAGE_TEXT_CAP];
    uint32_t page_offsets[AIR_MAX_PAGES + 1];
    int page_count;
    int page_index;
    size_t typing_pos;
    bool typing;
    uint32_t type_accum;

    bool auto_mode;
    bool fast_forward;
    uint32_t auto_accum;
    uint32_t ff_accum;
    uint32_t idle_ms;
    uint32_t battery_ms;
    uint32_t notice_ms;
    uint32_t autosave_ms;
    int battery;
    uint16_t op_frame;
    uint32_t op_elapsed_ms;
    bool op_active;
    bool op_raw;
    bool op_fallback;
    air_op_dma_t op_dma;
    air_op_dma_io_t op_dma_io;
    char notice[48];
    uint16_t last_node;
    uint16_t last_frame;
    bool last_valid;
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
bool air_app_route_unlocked(const air_app_t *app, uint8_t route);
bool air_app_route_installed(const air_app_t *app, uint8_t route);
uint16_t air_app_entry_node(const air_app_t *app);
