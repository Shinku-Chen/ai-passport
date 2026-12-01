// main/gal/gal_app.h —— 《魔法使之夜》移植的应用状态机。
//
// 按键语义（三键，横屏）：
//   启动/标题  上/下移动光标；短按确定进入；长按确定返回上一层
//   正文       短按确定/上/下：打字中先全显，否则先翻正文下一页、翻完再进下一句
//              长按确定 = 阅读菜单（选项页同样）；长按下 = 自动开/关
//              长按上 = 从当次起立即逐句快进，松手停（不补一次短按）
//   选项/列表  上/下移动光标；短按确定执行；长按确定返回
//   存档/读档  上/下选槽位（4 个/页，共 30），确定保存/读取，长按返回
//
// 语义来源：上游 engine.js 的 flag/条件/effect/clear_* 规则，以及 index.ux 的
// 音乐生命周期、目录 progression 规则、30 槽分页。任何条件与 effect 每句都求值，
// 快进不跳过分支判定。
#pragma once

#include "gal_graph.h"
#include "gal_key.h"
#include "gal_pack.h"
#include "gal_progress.h"
#include "gal_save.h"
#include "gal_settings.h"
#include "gal_ui.h"

#include <stdbool.h>
#include <stdint.h>

#define GAL_HISTORY_ROWS 32
#define GAL_SLOTS 30
#define GAL_SLOTS_PER_PAGE 4
#define GAL_NOTICE_MS 1800

typedef enum {
    GAL_SEL_NONE = 0,
    GAL_SEL_TITLE,
    GAL_SEL_MENU,
    GAL_SEL_SAVE,
    GAL_SEL_LOAD,
    GAL_SEL_SETTINGS,
    GAL_SEL_GALLERY,
    GAL_SEL_CG,
    GAL_SEL_MUSIC,
    GAL_SEL_STORY_SECTION,
    GAL_SEL_STORY_ENTRY,
    GAL_SEL_ABOUT,
    GAL_SEL_HISTORY,
} gal_sel_t;

typedef enum {
    GAL_LIST_MENU = 0,
    GAL_LIST_SETTINGS,
    GAL_LIST_SAVE,
    GAL_LIST_LOAD,
    GAL_LIST_GALLERY,
    GAL_LIST_CG,
    GAL_LIST_MUSIC,
    GAL_LIST_STORY,
    GAL_LIST_ENDING,
    GAL_LIST_HISTORY,
} gal_list_kind_t;

typedef struct {
    gal_ui_t ui;
    gal_pack_t pack;
    gal_settings_t settings;
    gal_progress_t progress;
    gal_save_t save;

    gal_vm_t vm;
    gal_clear_t clear;
    gal_loc_t loc;
    bool vm_ready;

    // 来源栈：每个二级/三级界面入栈，返回时按“来源 page + 列表种类 + 光标”
    // 精确恢复，避免单个 return_page 被覆盖后自循环。
    struct {
        uint8_t page;
        uint8_t list_kind;
        uint8_t sel_kind;
        uint8_t story_section;
        int16_t sel;
        int16_t sel_window;
    } nav[6];
    int nav_depth;
    bool music_preview;         // 音乐鉴赏里用户显式点的曲目（已受理）
    bool music_playing_announced; // 首个有效 sink 后才显示“播放”
    bool audio_fault;           // 音频 owner 失败已传播；阅读停止/标题静音
    bool text_unresolved;       // 当前正文是未解析 $ref/dummy，不允许当正文

    gal_page_t page;
    gal_page_t return_page;
    gal_sel_t sel_kind;
    gal_list_kind_t list_kind;

    int sel;
    int sel_window;
    int settings_sel;
    int slot_page;
    int cg_page;
    int story_section;          // 0..3
    int pending_slot;
    bool confirm_visible;
    int confirm_sel;
    bool overwrite_pending;

    uint32_t frame_offset;      // 当前句在本节点的帧下标
    int page_index;             // 当前句内的分页下标
    int page_count;
    char page_text[GAL_TEXT_CAP];
    char chapter_label[GAL_LABEL_CAP];
    char notice[GAL_LABEL_CAP];
    uint32_t notice_ms;

    bool fast_forward;
    uint32_t ff_accum_ms;
    bool ff_button_held;
    bool auto_mode;
    uint32_t auto_accum_ms;
    uint32_t auto_wait_ms;
    bool suppress_click[3];

    bool list_held;
    int list_repeat_dir;
    uint32_t list_repeat_ms;
    uint32_t list_hold_ms;      // time since press; accelerates list repeat after a short hold
    bool progress_dirty;
    uint32_t progress_accum_ms;

    uint32_t frames_shown;
    bool media_fault;       // 舞台/立绘解码失败：禁止推进，避免跳过未显示内容
    bool op_active;
    bool op_extra;          // 从阅览进入的 OP：播完/跳过回阅览列表同一行
    bool op_failed;
    uint16_t op_frame;
    uint32_t op_accum_ms;
    uint32_t op_elapsed_ms;
    uint32_t op_total_ms;
    gal_list_kind_t op_return_kind;
    gal_sel_t op_return_sel_kind;
    int op_return_sel;

    void *tx;                   // 有界 live 状态快照（init 时一次性分配）
    bool tx_live;               // 快照有效（分配失败时为 false，推进必须可见失败）

    int history_count;
    uint32_t history_off[GAL_HISTORY_ROWS];   // 正文池偏移
    uint16_t history_node[GAL_HISTORY_ROWS];

    int battery_percent;
    uint32_t battery_accum_ms;
    uint32_t idle_ms;
    char error_text[192];
} gal_app_t;

bool gal_app_init(gal_app_t *app);
void gal_app_key(gal_app_t *app, const gal_key_t *key);
void gal_app_tick(gal_app_t *app, uint32_t elapsed_ms);
uint32_t gal_app_idle_ms(const gal_app_t *app);
void gal_app_flush(gal_app_t *app);
void gal_app_show_sleeping(gal_app_t *app);

// 按键队列溢出后的有界恢复：停止快进并清掉按住类 latch（不伪造短按）。
void gal_app_force_stop_latches(gal_app_t *app);
bool gal_app_ok(const gal_app_t *app);
