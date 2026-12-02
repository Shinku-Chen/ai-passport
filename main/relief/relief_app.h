// main/relief/relief_app.h — Re:LieF ～献给亲爱的你～ reader application state.
//
// The pack/VM layer is purely offline: graph, text, images and both music tracks
// are compiled into the firmware. This layer owns page navigation, the three-key
// semantics, save slots, automatic progress and the permanent story record.
#pragma once

#include "gal_settings.h"
#include "gal_text.h"
#include "gal_ui.h"
#include "relief_pack.h"
#include "relief_vm.h"
#include "nvs.h"

#include <stdbool.h>
#include <stdint.h>

// Source slot file has 30 manual slots, four per page. We keep the count and
// render a moving window of it (the device has three keys, not a touch pager).
#define RELIEF_SAVE_SLOTS 30
#define RELIEF_SLOT_BYTES 512
#define RELIEF_PERM_BYTES 512
#define RELIEF_PREVIEW_MAX 96
#define RELIEF_WINDOW_SLOTS 4
#define RELIEF_WINDOW_LIST 4
#define RELIEF_WINDOW_HISTORY 3
#define RELIEF_WINDOW_CHAPTER 4
#define RELIEF_CG_REPEAT_MS 90u

// A failed text/image read freezes the story at the current frame. The menu is
// still reachable so the user can retry, load a slot or return to the title.
#define RELIEF_VIEW_OK 0
#define RELIEF_VIEW_TEXT_ERROR 1
#define RELIEF_VIEW_IMAGE_ERROR 2

typedef struct {
    uint8_t btn;   // bsp_btn_t
    uint8_t ev;    // bsp_btn_ev_t
} relief_key_t;

typedef enum {
    RELIEF_MENU_BACK = 0,
    RELIEF_MENU_SAVE,
    RELIEF_MENU_LOAD,
    RELIEF_MENU_HISTORY,
    RELIEF_MENU_SETTINGS,
    RELIEF_MENU_TITLE,
} relief_menu_action_t;

typedef enum {
    RELIEF_MODAL_NONE = 0,
    RELIEF_MODAL_OVERWRITE,
} relief_modal_t;

typedef struct {
    struct {
        char speaker[32];
        char text[256];
    } rows[RELIEF_HISTORY_MAX];
    int count;
    int head;                 // oldest row index
} relief_history_t;

typedef struct {
    bool used;
    bool corrupt;
    bool preview;
    uint16_t node;
    uint16_t page;
    uint32_t index;
} relief_slot_t;

typedef struct {
    gal_ui_t ui;
    relief_pack_t pack;         // 8 KiB bounded text cache lives here
    relief_vm_t vm;             // exact graph state + 24 history snapshots
    gal_settings_t settings;

    nvs_handle_t nvs;
    bool nvs_ok;
    bool pack_ok;             // script package validated
    bool images_ok;           // image package validated
    bool media_ok;            // audio worker available
    bool has_session;         // an automatic progress record is loadable

    bool auto_mode;
    bool fast_forward;
    uint8_t view_error;       // RELIEF_VIEW_*: a decode failure blocks advancing
    bool opening;             // story OP marker is playing
    bool gallery_op;          // independent Gallery -> OP playback
    bool gallery_op_error;    // last Gallery OP failed visibly
    uint32_t title_bg_image;  // cached decoded title image id
    bool title_bg_applied;    // current title art is already on screen
    uint32_t title_bg_decodes;    // diagnostics: title decode count
    uint32_t title_music_starts;  // diagnostics: title track starts
    bool suppress_click[3];   // long press of a key consumes its release click
    bool dirty_auto;

    gal_page_t page;
    gal_page_t return_page;
    relief_modal_t modal;
    int modal_action;
    int modal_slot;
    int title_sel;
    int menu_sel;
    int settings_sel;
    int slot_sel;
    int history_sel;
    int gallery_sel;
    int cg_mode;              // 0 = R18 source set, 1 = all-age source set
    int cg_group;
    int cg_variant;
    int cg_page;
    bool cg_repeat_active;
    uint8_t cg_repeat_btn;
    uint32_t cg_repeat_ms;
    int chapter_sel;
    int chapter_filter;       // 0 = source chapters, 1 = Extra memories
    int memory_first;         // first appended memory chapter record
    int music_sel;
    int bg_sel;
    int choice_sel;

    int page_first;           // first visible row for moving windows
    int text_page;
    int restore_text_page;    // -1 = normal page 0; >=0 = page requested by load/continue
    int page_count;
    uint32_t page_offsets[GAL_TEXT_MAX_PAGES + 1];

    uint32_t idle_ms;
    uint32_t auto_wait_ms;
    uint32_t notice_ms;
    uint32_t progress_wait_ms;
    uint32_t battery_wait_ms;
    int battery_percent;

    char notice[48];
    char error[64];
    char text[RELIEF_TEXT_MAX];
    char speaker[64];
    char page_text[GAL_TEXT_CAPACITY];
    char chapter[48];
    relief_history_t history;

    uint8_t save_buffer[RELIEF_SLOT_BYTES];
    uint8_t perm_buffer[RELIEF_PERM_BYTES];
    uint32_t last_visual;
    bool have_visual;
    uint16_t last_node;
    uint32_t last_index;
    uint32_t last_frame;
    bool typing_set;
    uint16_t typing_node;
    uint32_t typing_index;
    int typing_page;
    bool typing_large;
    size_t perm_len;
    relief_slot_t slots[RELIEF_SAVE_SLOTS];
} relief_app_t;

bool relief_app_init(relief_app_t *app);
// Returns true when the event was consumed. A false result means the LVGL lock
// was busy; the caller must retain the same key and retry (no drop, no tick).
bool relief_app_key(relief_app_t *app, const relief_key_t *key);
// Queue-overflow latch recovery: drop hold/latch state, never touch story/save.
void relief_app_input_recover(relief_app_t *app);
void relief_app_tick(relief_app_t *app, uint32_t elapsed_ms);
uint32_t relief_app_idle_ms(const relief_app_t *app);
void relief_app_flush(relief_app_t *app);
void relief_app_show_sleeping(relief_app_t *app);
