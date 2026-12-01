// main/yahbs_app.c —— 阅读器 UI/输入/事务编排。
#include "yahbs_app.h"

#include "bsp_audio.h"
#include "bsp_button.h"
#include "bsp_display.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "lvgl.h"
#include "yahbs_audio.h"
#include "yahbs_font.h"
#include "yahbs_image.h"
#include "yahbs_input.h"
#include "yahbs_rain.h"
#include "yahbs_pack.h"
#include "yahbs_save.h"
#include "yahbs_stage.h"
#include "yahbs_text.h"
#include "yahbs_vm.h"

#include <stdio.h>
#include <string.h>

extern const uint8_t _binary_yahbs_pack_start[];
extern const uint8_t _binary_yahbs_pack_end[];

static const char *TAG = "yahbs_app";

#define C_BG 0x0E0B09
#define C_PANEL 0x1B1512
#define C_PANEL2 0x271E19
#define C_INK 0xF3E7DA
#define C_MUTED 0xA79284
#define C_ACCENT 0xD97757
#define C_DANGER 0xE2604F
#define C_LOCK 0x453630
#define C_OK 0x8FBF7A

typedef enum {
    SCR_TITLE = 0,
    SCR_READ,
    SCR_CHOICE,
    SCR_INTRO,
    SCR_ENDING,
    SCR_MENU,
    SCR_HISTORY,
    SCR_SLOTS,
    SCR_GALLERY,
    SCR_CGVIEW,
    SCR_MUSIC,
    SCR_SETTINGS,
    SCR_ABOUT,
    SCR_GATE,
} screen_t;

typedef enum { GATE_NONE = 0, GATE_VM, GATE_APP_BACK, GATE_APP_TITLE,
               GATE_APP_INPUT } gate_src_t;

typedef struct {
    lv_obj_t *scr;
    lv_obj_t *stage;
    lv_obj_t *title_panel;
    lv_obj_t *title_rows[6];
    lv_obj_t *title_lbl[6];

    lv_obj_t *name_box, *name_lbl;
    lv_obj_t *text_panel, *text_lbl;

    lv_obj_t *intro, *intro_lbl[YAHBS_INTRO_MAX_LINES], *intro_hint;
    lv_obj_t *choice, *choice_title, *choice_rows[3], *choice_lbl[3];
    lv_obj_t *menu, *menu_rows[8], *menu_lbl[8];
    lv_obj_t *hist, *hist_meta, *hist_lbl;
    lv_obj_t *slots, *slots_title, *slot_rows[5], *slot_lbl[5];
    lv_obj_t *gal, *gal_name, *gal_cells[12], *gal_imgs[12];
    lv_obj_t *music, *music_rows[8], *music_lbl[8];
    lv_obj_t *set, *set_rows[4], *set_lbl[4];
    lv_obj_t *about, *about_lbl;
    lv_obj_t *gate, *gate_lbl, *gate_hint;
    lv_obj_t *ending, *ending_lbl, *ending_sub;
    lv_obj_t *banner, *banner_lbl;
    lv_obj_t *mode, *mode_lbl;
} ui_t;

static ui_t s_ui;
static screen_t s_screen = SCR_TITLE;
static screen_t s_prev = SCR_TITLE;
static screen_t s_slots_back = SCR_MENU;

static yahbs_vm_t s_vm;
static bool s_vm_started;

typedef enum { TX_NONE = 0, TX_VM, TX_LOAD } tx_kind_t;
typedef struct {
    bool active;
    tx_kind_t kind;
    yahbs_vm_t cand;
    screen_t back;
    screen_t old_screen;
    bool start_new;
    bool autosave_on_commit;
    bool fast;
    uint32_t deadline_ms;
    uint8_t font_px;
    uint8_t master;
    uint8_t token_count;
    uint32_t tokens[3];
    uint8_t token_ch[3];
    bool token_stop[3];
    bool rewind;
    uint8_t rewind_pos;
    yahbs_hist_t hist[YAHBS_HISTORY];
    uint8_t hist_count;
    uint8_t hist_head;
} tx_t;
static tx_t s_tx;
static bool s_input_fault;
static uint32_t s_title_bgm_token;
static bool title_audio_start(bool force);
static void ff_finish(void);
static uint8_t s_font_px = 16;
static uint8_t s_master = 70;
static uint16_t s_unlock[YAHBS_CG_BYTES];

static uint32_t s_now;
static bool s_ok_long;
static bool s_ok_suppress_click;
static bool s_auto;
static uint32_t s_auto_last_ms;
static bool s_ff_active;
static bool s_ff_stage_dirty;
static bool s_up_suppress_click;
static bool s_down_suppress_click;
static uint32_t s_last_autosave_ms;
static uint8_t s_mode_shown;
static uint32_t s_banner_until;
static bool s_inited;
static bool s_audio_ok;
static bool s_stage_visible;
static int s_stage_clip = YAHBS_STAGE_H;

#define YAHBS_READ_SNAPS 24
typedef struct {
    yahbs_save_t st;
    yahbs_hist_t hist[YAHBS_HISTORY];
    uint8_t hist_count;
    uint8_t hist_head;
} read_snap_t;
static read_snap_t s_read_snaps[YAHBS_READ_SNAPS];
static uint8_t s_read_snap_count;
static uint8_t s_read_snap_pos;

static uint8_t s_title_sel;
static uint8_t s_menu_sel;
static uint8_t s_choice_sel;
static uint8_t s_slot_sel;
static bool s_slot_save_mode;
static uint8_t s_gal_sel;
static uint8_t s_music_sel = 0, s_music_playing = 0xFF;
enum { MUSIC_IDLE = 0, MUSIC_ENTER_WAIT, MUSIC_STOP_WAIT, MUSIC_START_WAIT };
static uint8_t s_music_phase;
static uint8_t s_music_target;
static bool s_music_leave;
static bool s_music_stop_after_start;
static screen_t s_music_back;
static uint32_t s_music_token;
static uint32_t s_music_deadline;
static char s_music_error[96];
static bool s_music_scene_bgm;
static bool s_music_scene_rain;
static uint8_t s_music_pending_target = 0xFF;
static uint32_t s_music_entry_token[2];
static uint8_t s_music_entry_ch[2];
static uint8_t s_music_entry_count;
static uint8_t s_set_sel;
static int s_hist_pos;
static uint8_t s_cg_sel;
static int32_t s_cg_assets[YAHBS_CG_BYTES * 16];
static uint32_t s_cg_count;
static uint32_t s_bgm_assets[8];
static uint32_t s_bgm_count;
static lv_image_dsc_t s_thumb_dsc[12];
static const uint16_t *s_thumb_px[12];
static bool s_cg_view_active;
static bool s_quit_to_title;

static gate_src_t s_gate_src;
static screen_t s_gate_back;

#define TIMER_MS() ((uint32_t)(esp_timer_get_time() / 1000))

static uint32_t now_ms(void) { return TIMER_MS(); }

static int32_t s_name_rect[4];

static lv_obj_t *mk_box(lv_obj_t *parent, int x, int y, int w, int h, uint32_t color)
{
    lv_obj_t *o = lv_obj_create(parent);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_pos(o, x, y);
    lv_obj_set_size(o, w, h);
    lv_obj_set_style_radius(o, 0, 0);
    lv_obj_set_style_border_width(o, 0, 0);
    lv_obj_set_style_pad_all(o, 0, 0);
    lv_obj_set_style_bg_color(o, lv_color_hex(color), 0);
    lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
    return o;
}

static lv_obj_t *mk_transparent(lv_obj_t *parent, int x, int y, int w, int h)
{
    lv_obj_t *o = mk_box(parent, x, y, w, h, C_BG);
    lv_obj_set_style_bg_opa(o, LV_OPA_TRANSP, 0);
    return o;
}

static lv_obj_t *mk_label(lv_obj_t *parent, const char *text, const lv_font_t *font,
                          uint32_t color)
{
    lv_obj_t *l = lv_label_create(parent);
    lv_label_set_text(l, text);
    lv_obj_set_style_text_font(l, font, 0);
    lv_obj_set_style_text_color(l, lv_color_hex(color), 0);
    lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_LEFT, 0);
    return l;
}

static lv_obj_t *mk_root(void)
{
    lv_obj_t *o = lv_obj_create(s_ui.scr);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_pos(o, 0, 0);
    lv_obj_set_size(o, YAHBS_SCREEN_W, YAHBS_SCREEN_H);
    lv_obj_set_style_radius(o, 0, 0);
    lv_obj_set_style_border_width(o, 0, 0);
    lv_obj_set_style_pad_all(o, 0, 0);
    lv_obj_set_style_bg_color(o, lv_color_hex(C_BG), 0);
    lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
    lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN);
    return o;
}

static lv_obj_t *root_header(lv_obj_t *root, const char *text)
{
    lv_obj_t *bar = mk_box(root, 0, 0, 320, 26, C_PANEL2);
    lv_obj_set_style_border_width(bar, 1, 0);
    lv_obj_set_style_border_color(bar, lv_color_hex(C_ACCENT), 0);
    lv_obj_set_style_border_side(bar, LV_BORDER_SIDE_BOTTOM, 0);
    lv_obj_t *l = mk_label(bar, text, yahbs_font(16), C_INK);
    lv_obj_set_pos(l, 8, 2);
    return bar;
}

static void row_style(lv_obj_t *row, bool selected, bool enabled)
{
    lv_obj_set_style_bg_color(row, lv_color_hex(selected ? C_PANEL2 : C_PANEL), 0);
    lv_obj_set_style_border_width(row, selected ? 1 : 0, 0);
    lv_obj_set_style_border_color(row, lv_color_hex(C_ACCENT), 0);
    (void)enabled;
}

static lv_obj_t *mk_row(lv_obj_t *parent, int x, int y, int w, int h,
                        lv_obj_t **label_out, const char *text)
{
    lv_obj_t *row = mk_box(parent, x, y, w, h, C_PANEL);
    lv_obj_t *l = mk_label(row, text, yahbs_font(16), C_INK);
    lv_obj_set_pos(l, 6, 1);
    if (label_out) *label_out = l;
    return row;
}

static const char *chapter_name(uint8_t scene)
{
    static const char *names[] = {"序章 · 寒假", "第一章 · 不一样的日子",
                                  "第二章 · 信封", "第三章 · AI 娘紧急会议",
                                  "好结局 · 你好，Claude", "坏结局 · 信封堆"};
    return scene < 6 ? names[scene] : "?";
}

static const char *scene_pack_name(uint8_t scene)
{
    yahbs_scene_t sc;
    if (!yahbs_pack_scene(scene, &sc)) return "?";
    return yahbs_pack_str(sc.name_off, NULL);
}

static void banner(const char *text, uint32_t ms)
{
    if (!s_ui.banner) return;
    lv_label_set_text(s_ui.banner_lbl, text);
    lv_obj_remove_flag(s_ui.banner, LV_OBJ_FLAG_HIDDEN);
    s_banner_until = now_ms() + ms;
}

static void mode_indicator_update(void)
{
    if (!s_ui.mode) return;
    uint8_t want = 0;
    if (s_screen == SCR_READ) {
        if (s_ff_active) want = 1;
        else if (s_auto) want = 2;
    }
    if (want == s_mode_shown) return;
    s_mode_shown = want;
    if (!want) {
        lv_obj_add_flag(s_ui.mode, LV_OBJ_FLAG_HIDDEN);
        return;
    }
    lv_label_set_text(s_ui.mode_lbl, want == 1 ? "FF" : "AUTO");
    lv_obj_remove_flag(s_ui.mode, LV_OBJ_FLAG_HIDDEN);
}

static void set_stage_assets(int32_t bg, int32_t logo, uint32_t now, bool fade)
{
    yahbs_stage_t st;
    yahbs_stage_get(&st);
    st.bg = bg;
    st.logo = logo;
    st.rain = false;
    st.fig[0] = st.fig[1] = st.fig[2] = -1;
    char err[96] = {0};
    if (!yahbs_stage_begin(&st, fade ? 220 : 0, now, err, sizeof(err))) {
        ESP_LOGE(TAG, "stage: %s", err);
    }
}

static bool autosave_now(bool force)
{
    if (!s_vm_started || s_vm.phase != YAHBS_VM_ADVANCE) return false;
    uint32_t now = now_ms();
    if (!force && now - s_last_autosave_ms < 5000) return false;
    yahbs_save_t st;
    yahbs_vm_fill_save(&s_vm, &st);
    st.elapsed_ms = now;
    char err[96] = {0};
    if (!yahbs_save_write(YAHBS_AUTO_SLOT, &st, err, sizeof(err))) {
        banner("自动存档失败", 5000);
        ESP_LOGW(TAG, "autosave: %s", err);
        return false;
    }
    s_last_autosave_ms = now;
    return true;
}

// ------------------------------------------------------------------ build UI
static void build_ui(void)
{
    s_ui.scr = lv_obj_create(NULL);
    lv_obj_remove_flag(s_ui.scr, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_color(s_ui.scr, lv_color_hex(C_BG), 0);
    lv_obj_set_style_border_width(s_ui.scr, 0, 0);
    lv_obj_set_style_pad_all(s_ui.scr, 0, 0);
    lv_screen_load(s_ui.scr);

    s_ui.stage = mk_transparent(s_ui.scr, 0, 0, 320, 180);

    s_ui.name_box = mk_box(s_ui.scr, 4, 161, 80, 19, C_PANEL2);
    s_ui.name_lbl = mk_label(s_ui.name_box, "", yahbs_font(16), C_ACCENT);
    lv_label_set_long_mode(s_ui.name_lbl, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_set_pos(s_ui.name_lbl, 4, 0);

    s_ui.text_panel = mk_box(s_ui.scr, 0, 180, 320, 60, C_PANEL);
    s_ui.text_lbl = mk_label(s_ui.text_panel, "", yahbs_font(16), C_INK);
    lv_label_set_long_mode(s_ui.text_lbl, LV_LABEL_LONG_WRAP);
    lv_obj_remove_flag(s_ui.text_lbl, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_pad_all(s_ui.text_lbl, 0, 0);
    lv_obj_set_pos(s_ui.text_lbl, 6, 2);
    lv_obj_set_size(s_ui.text_lbl, 308, 57);

    // title menu: 2 columns x 3 rows inside the 60 px panel
    s_ui.title_panel = mk_box(s_ui.scr, 0, 180, 320, 60, C_BG);
    static const char *title_items[6] = {"开始游戏", "继续", "读取存档",
                                         "CG 鉴赏", "音乐鉴赏", "设置"};
    for (int i = 0; i < 6; i++) {
        int col = i % 2, row = i / 2;
        s_ui.title_rows[i] = mk_row(s_ui.title_panel, 5 + col * 158,
                                    row * 19, 152, 19,
                                    &s_ui.title_lbl[i], title_items[i]);
        lv_obj_set_style_text_font(s_ui.title_lbl[i], yahbs_font(16), 0);
        lv_obj_set_pos(s_ui.title_lbl[i], 5, 0);
    }

    s_ui.intro = mk_root();
    lv_obj_set_style_bg_color(s_ui.intro, lv_color_hex(0x000000), 0);
    for (int i = 0; i < YAHBS_INTRO_MAX_LINES; i++) {
        s_ui.intro_lbl[i] = mk_label(s_ui.intro, "", yahbs_font(16), 0xFFFFFF);
        lv_label_set_long_mode(s_ui.intro_lbl[i], LV_LABEL_LONG_WRAP);
        lv_obj_set_style_text_align(s_ui.intro_lbl[i], LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_set_width(s_ui.intro_lbl[i], 296);
        lv_obj_set_height(s_ui.intro_lbl[i], LV_SIZE_CONTENT);
        lv_obj_set_pos(s_ui.intro_lbl[i], 12, 22);
        lv_obj_add_flag(s_ui.intro_lbl[i], LV_OBJ_FLAG_HIDDEN);
    }
    s_ui.intro_hint = mk_label(s_ui.intro, "OK 继续", yahbs_font(16), C_MUTED);
    lv_obj_set_pos(s_ui.intro_hint, 240, 214);

    s_ui.choice = mk_root();
    lv_obj_set_size(s_ui.choice, 320, 144);
    lv_obj_set_pos(s_ui.choice, 0, 96);
    lv_obj_set_style_bg_color(s_ui.choice, lv_color_hex(C_PANEL), 0);
    lv_obj_set_style_border_width(s_ui.choice, 1, 0);
    lv_obj_set_style_border_color(s_ui.choice, lv_color_hex(C_ACCENT), 0);
    lv_obj_set_style_border_side(s_ui.choice, LV_BORDER_SIDE_TOP, 0);
    s_ui.choice_title = mk_label(s_ui.choice, "选择", yahbs_font(16), C_ACCENT);
    lv_obj_set_pos(s_ui.choice_title, 8, 3);
    for (int i = 0; i < 3; i++) {
        s_ui.choice_rows[i] = mk_row(s_ui.choice, 6, 26 + i * 37, 308, 33,
                                     &s_ui.choice_lbl[i], "");
        lv_obj_set_style_text_font(s_ui.choice_lbl[i], yahbs_font(16), 0);
        lv_label_set_long_mode(s_ui.choice_lbl[i], LV_LABEL_LONG_WRAP);
        lv_obj_set_size(s_ui.choice_lbl[i], 294, 30);
        lv_obj_set_pos(s_ui.choice_lbl[i], 6, 1);
    }

    s_ui.menu = mk_root();
    root_header(s_ui.menu, "菜单");
    static const char *menu_items[8] = {"返回阅读", "阅读记录", "存档", "读档",
                                        "CG 鉴赏", "音乐鉴赏", "设置", "返回标题"};
    for (int i = 0; i < 8; i++) {
        s_ui.menu_rows[i] = mk_row(s_ui.menu, 6, 30 + i * 25, 308, 24,
                                   &s_ui.menu_lbl[i], menu_items[i]);
        lv_obj_set_pos(s_ui.menu_lbl[i], 8, 2);
    }

    s_ui.hist = mk_root();
    root_header(s_ui.hist, "阅读记录");
    s_ui.hist_meta = mk_label(s_ui.hist, "", yahbs_font(16), C_MUTED);
    lv_obj_set_pos(s_ui.hist_meta, 8, 30);
    lv_obj_t *hwrap = mk_box(s_ui.hist, 0, 52, 320, 188, C_PANEL);
    s_ui.hist_lbl = mk_label(hwrap, "", yahbs_font(16), C_INK);
    lv_label_set_long_mode(s_ui.hist_lbl, LV_LABEL_LONG_WRAP);
    lv_obj_set_pos(s_ui.hist_lbl, 8, 4);
    lv_obj_set_size(s_ui.hist_lbl, 300, 176);
    lv_obj_add_flag(hwrap, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_scroll_dir(hwrap, LV_DIR_VER);
    lv_obj_set_style_pad_bottom(hwrap, 12, 0);

    s_ui.slots = mk_root();
    s_ui.slots_title = mk_label(s_ui.slots, "存档", yahbs_font(20), C_INK);
    lv_obj_set_pos(s_ui.slots_title, 8, 3);
    for (int i = 0; i < 5; i++) {
        s_ui.slot_rows[i] = mk_row(s_ui.slots, 6, 34 + i * 39, 308, 36,
                                   &s_ui.slot_lbl[i], "");
        lv_obj_set_pos(s_ui.slot_lbl[i], 8, 2);
    }

    s_ui.gal = mk_root();
    root_header(s_ui.gal, "CG 鉴赏");
    for (int i = 0; i < 12; i++) {
        int col = i % 4, row = i / 4;
        s_ui.gal_cells[i] = mk_box(s_ui.gal, 6 + col * 79, 30 + row * 50, 73, 42,
                                   C_LOCK);
        lv_obj_set_style_border_width(s_ui.gal_cells[i], 1, 0);
        lv_obj_set_style_border_color(s_ui.gal_cells[i], lv_color_hex(C_PANEL2), 0);
        s_ui.gal_imgs[i] = lv_image_create(s_ui.gal_cells[i]);
        lv_obj_set_pos(s_ui.gal_imgs[i], 4, 3);
        lv_obj_add_flag(s_ui.gal_imgs[i], LV_OBJ_FLAG_HIDDEN);
    }
    s_ui.gal_name = mk_label(s_ui.gal, "", yahbs_font(16), C_ACCENT);
    lv_obj_set_pos(s_ui.gal_name, 8, 220);

    s_ui.music = mk_root();
    root_header(s_ui.music, "音乐鉴赏");
    for (int i = 0; i < 8; i++) {
        s_ui.music_rows[i] = mk_row(s_ui.music, 6, 30 + i * 24, 308, 23,
                                    &s_ui.music_lbl[i], "");
        lv_obj_set_pos(s_ui.music_lbl[i], 8, 2);
        lv_obj_add_flag(s_ui.music_rows[i], LV_OBJ_FLAG_HIDDEN);
    }

    s_ui.set = mk_root();
    root_header(s_ui.set, "设置");
    for (int i = 0; i < 4; i++) {
        s_ui.set_rows[i] = mk_row(s_ui.set, 6, 40 + i * 40, 308, 34,
                                  &s_ui.set_lbl[i], "");
        lv_obj_set_pos(s_ui.set_lbl[i], 8, 6);
    }

    s_ui.about = mk_root();
    root_header(s_ui.about, "版本信息");
    s_ui.about_lbl = mk_label(s_ui.about, "", yahbs_font(16), C_INK);
    lv_label_set_long_mode(s_ui.about_lbl, LV_LABEL_LONG_WRAP);
    lv_obj_set_pos(s_ui.about_lbl, 8, 36);
    lv_obj_set_size(s_ui.about_lbl, 304, 196);

    s_ui.gate = mk_root();
    lv_obj_set_style_bg_color(s_ui.gate, lv_color_hex(0x1A0E0B), 0);
    lv_obj_t *gp = mk_box(s_ui.gate, 8, 36, 304, 176, C_PANEL);
    lv_obj_set_style_border_width(gp, 2, 0);
    lv_obj_set_style_border_color(gp, lv_color_hex(C_DANGER), 0);
    s_ui.gate_lbl = mk_label(gp, "", yahbs_font(16), C_INK);
    lv_label_set_long_mode(s_ui.gate_lbl, LV_LABEL_LONG_WRAP);
    lv_obj_set_pos(s_ui.gate_lbl, 8, 8);
    lv_obj_set_size(s_ui.gate_lbl, 276, 138);
    s_ui.gate_hint = mk_label(gp, "OK 返回", yahbs_font(16), C_ACCENT);
    lv_obj_set_pos(s_ui.gate_hint, 8, 150);

    s_ui.ending = mk_root();
    s_ui.ending_lbl = mk_label(s_ui.ending, "", yahbs_font(20), C_ACCENT);
    lv_obj_set_style_text_align(s_ui.ending_lbl, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_pos(s_ui.ending_lbl, 10, 72);
    lv_obj_set_size(s_ui.ending_lbl, 300, 40);
    s_ui.ending_sub = mk_label(s_ui.ending, "", yahbs_font(16), C_INK);
    lv_obj_set_style_text_align(s_ui.ending_sub, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_pos(s_ui.ending_sub, 10, 118);
    lv_obj_set_size(s_ui.ending_sub, 300, 60);

    s_ui.banner = mk_box(s_ui.scr, 30, 208, 260, 22, C_DANGER);
    lv_obj_add_flag(s_ui.banner, LV_OBJ_FLAG_HIDDEN);
    s_ui.banner_lbl = mk_label(s_ui.banner, "", yahbs_font(16), 0xFFFFFF);
    lv_obj_set_pos(s_ui.banner_lbl, 5, 2);

    s_ui.mode = mk_box(s_ui.scr, 4, 4, 48, 18, C_ACCENT);
    lv_obj_set_style_radius(s_ui.mode, 3, 0);
    lv_obj_add_flag(s_ui.mode, LV_OBJ_FLAG_HIDDEN);
    s_ui.mode_lbl = mk_label(s_ui.mode, "", yahbs_font(13), 0xFFFFFF);
    lv_obj_set_pos(s_ui.mode_lbl, 4, 2);
}

// ------------------------------------------------------------------ refresh
static void refresh_title(void)
{
    bool cont = yahbs_save_exists(YAHBS_AUTO_SLOT);
    for (int i = 0; i < 6; i++) {
        row_style(s_ui.title_rows[i], i == s_title_sel, true);
        lv_obj_set_style_text_color(s_ui.title_lbl[i],
                                    lv_color_hex(i == 1 && !cont ? C_LOCK : C_INK), 0);
    }
}

static void refresh_read(void)
{
    if (s_screen == SCR_CGVIEW) {
        lv_obj_add_flag(s_ui.name_box, LV_OBJ_FLAG_HIDDEN);
        lv_obj_remove_flag(s_ui.text_panel, LV_OBJ_FLAG_HIDDEN);
        lv_label_set_text(s_ui.text_lbl, "");
        return;
    }
    lv_obj_remove_flag(s_ui.text_panel, LV_OBJ_FLAG_HIDDEN);
    lv_obj_set_style_text_font(s_ui.text_lbl, yahbs_font(s_vm.font_px), 0);
    char pagebuf[YAHBS_TEXT_MAX + 8];
    if (s_vm_started && s_vm.pages.page_count > 0 &&
        yahbs_text_page_copy(s_vm.text, &s_vm.pages, s_vm.page, pagebuf,
                             sizeof(pagebuf))) {
        lv_label_set_text(s_ui.text_lbl, pagebuf);
    } else {
        lv_label_set_text(s_ui.text_lbl, "");
    }
    lv_obj_scroll_to_y(s_ui.text_lbl, 0, LV_ANIM_OFF);
    if (s_vm_started && s_vm.speaker[0]) {
        lv_obj_remove_flag(s_ui.name_box, LV_OBJ_FLAG_HIDDEN);
        lv_obj_set_style_text_font(s_ui.name_lbl, yahbs_font(s_vm.font_px), 0);
        lv_label_set_text(s_ui.name_lbl, s_vm.speaker);
        uint32_t miss = 0;
        int w = yahbs_text_width(s_vm.speaker, strlen(s_vm.speaker), &s_vm.metrics,
                                 &miss);
        if (w < 16) w = 16;
        int boxw = w + 10;
        if (boxw > YAHBS_SCREEN_W - 8) boxw = YAHBS_SCREEN_W - 8;
        int h = s_vm.metrics.line_height + 1;
        lv_obj_set_size(s_ui.name_box, boxw, h);
        lv_obj_set_pos(s_ui.name_box, 4, 180 - h);
        lv_obj_set_pos(s_ui.name_lbl, 5, 0);
        lv_obj_set_size(s_ui.name_lbl, boxw - 10, h);
        s_name_rect[0] = 4; s_name_rect[1] = 180 - h;
        s_name_rect[2] = boxw; s_name_rect[3] = h;
        yahbs_stage_set_skip_rect(4, 180 - h, boxw, h);
    } else {
        lv_obj_add_flag(s_ui.name_box, LV_OBJ_FLAG_HIDDEN);
        s_name_rect[2] = 0;
        yahbs_stage_set_skip_rect(0, 0, 0, 0);
    }
}

static void refresh_choice(void)
{
    for (int i = 0; i < 3; i++) {
        if (i < s_vm.choice_count) {
            yahbs_choice_t c;
            if (yahbs_pack_choice(s_vm.choice_first + i, &c)) {
                const char *txt = yahbs_pack_str(c.text_off, NULL);
                lv_label_set_text(s_ui.choice_lbl[i], txt ? txt : "?");
            }
            lv_obj_remove_flag(s_ui.choice_rows[i], LV_OBJ_FLAG_HIDDEN);
            row_style(s_ui.choice_rows[i], i == s_choice_sel, true);
            lv_obj_set_style_text_color(s_ui.choice_lbl[i],
                                        lv_color_hex(i == s_choice_sel ? C_ACCENT : C_INK), 0);
        } else {
            lv_obj_add_flag(s_ui.choice_rows[i], LV_OBJ_FLAG_HIDDEN);
        }
    }
}

static char s_intro_text[YAHBS_TEXT_MAX + 1];
static uint32_t s_intro_layout_key;
static bool s_intro_layout_valid;

static void refresh_intro_layout(void)
{
    uint32_t key = s_vm.intro_start_ms ^ ((uint32_t)s_vm.scene << 24) ^
                   (s_vm.pc << 8) ^ s_vm.intro_lines ^
                   ((uint32_t)s_vm.intro_font << 20);
    if (s_intro_layout_valid && key == s_intro_layout_key) return;
    s_intro_layout_key = key;
    s_intro_layout_valid = true;

    memcpy(s_intro_text, s_vm.intro, sizeof(s_vm.intro));
    s_intro_text[sizeof(s_vm.intro)] = 0;
    char *starts[YAHBS_INTRO_MAX_LINES];
    for (int i = 0; i < YAHBS_INTRO_MAX_LINES; i++) starts[i] = NULL;
    starts[0] = s_intro_text;
    int line = 0;
    for (char *p = s_intro_text; *p && line < YAHBS_INTRO_MAX_LINES - 1; p++) {
        if (*p != '|') continue;
        if (p > s_intro_text && p[-1] == '\\') continue;  // escaped separator
        *p = 0;
        starts[++line] = p + 1;
    }
    const lv_font_t *font = yahbs_font(s_vm.intro_font);
    for (int i = 0; i < YAHBS_INTRO_MAX_LINES; i++) {
        lv_obj_t *l = s_ui.intro_lbl[i];
        if (i < s_vm.intro_lines && starts[i]) {
            lv_obj_remove_flag(l, LV_OBJ_FLAG_HIDDEN);
            lv_obj_set_style_text_font(l, font, 0);
            lv_label_set_text(l, starts[i][0] ? starts[i] : " ");
            lv_obj_set_width(l, 296);
            lv_obj_set_height(l, LV_SIZE_CONTENT);
        } else {
            lv_obj_add_flag(l, LV_OBJ_FLAG_HIDDEN);
        }
    }
    lv_obj_update_layout(s_ui.intro);
    int y = 22;
    for (int i = 0; i < s_vm.intro_lines; i++) {
        lv_obj_t *l = s_ui.intro_lbl[i];
        lv_obj_set_pos(l, 12, y);
        int h = (int)lv_obj_get_height(l);
        if (h <= 0) h = font->line_height;
        y += h + 2;
    }
}

static void refresh_intro(void)
{
    refresh_intro_layout();
    uint32_t now = now_ms();
    for (uint8_t i = 0; i < s_vm.intro_lines && i < YAHBS_INTRO_MAX_LINES; i++) {
        uint8_t a = yahbs_vm_intro_line_alpha(&s_vm, i, now);
        lv_obj_set_style_text_opa(s_ui.intro_lbl[i], (lv_opa_t)a, 0);
    }
    const char *hint = "OK 继续";
    if (s_vm.intro_user && !s_vm.intro_user_revealed) hint = "OK 显示全部";
    else if (yahbs_vm_intro_blocking(&s_vm, now)) hint = "OK 跳过";
    lv_label_set_text(s_ui.intro_hint, hint);
}

static void refresh_menu(void)
{
    for (int i = 0; i < 8; i++) {
        row_style(s_ui.menu_rows[i], i == s_menu_sel, true);
        lv_obj_set_style_text_color(s_ui.menu_lbl[i],
                                    lv_color_hex(i == s_menu_sel ? C_ACCENT : C_INK), 0);
    }
}

static void refresh_history(void)
{
    if (s_vm.hist_count == 0) {
        lv_label_set_text(s_ui.hist_lbl, "还没有阅读记录。");
        lv_label_set_text(s_ui.hist_meta, "");
        return;
    }
    if (s_hist_pos < 0) s_hist_pos = 0;
    if (s_hist_pos >= s_vm.hist_count) s_hist_pos = s_vm.hist_count - 1;
    int idx = (s_vm.hist_head - 1 - s_hist_pos + YAHBS_HISTORY) % YAHBS_HISTORY;
    yahbs_hist_t h = s_vm.hist[idx];
    yahbs_instr_t in;
    char text[YAHBS_TEXT_MAX + 32];
    if (yahbs_pack_instr(h.scene, h.pc, &in) && in.op == YAHBS_OP_SAY) {
        const char *sp = yahbs_pack_str(in.a, NULL);
        const char *tx = yahbs_pack_str(in.b, NULL);
        snprintf(text, sizeof(text), "%s%s%s", sp && sp[0] ? sp : "",
                 sp && sp[0] ? "：\n" : "", tx ? tx : "");
    } else {
        snprintf(text, sizeof(text), "（记录损坏）");
    }
    lv_label_set_text(s_ui.hist_lbl, text);
    char meta[64];
    snprintf(meta, sizeof(meta), "%d / %u", s_hist_pos + 1, s_vm.hist_count);
    lv_label_set_text(s_ui.hist_meta, meta);
}

static void refresh_slots(void)
{
    lv_label_set_text(s_ui.slots_title, s_slot_save_mode ? "存档" : "读取存档");
    for (int i = 0; i < 5; i++) {
        char text[80];
        yahbs_save_t st;
        char err[64];
        if (i == YAHBS_AUTO_SLOT) {
            if (yahbs_save_read(i, &st, err, sizeof(err))) {
                snprintf(text, sizeof(text), "自动存档 · %s · 第%u页", chapter_name(st.scene),
                         (unsigned)st.page + 1);
            } else {
                snprintf(text, sizeof(text), "自动存档 · 空");
            }
        } else if (yahbs_save_read(i, &st, err, sizeof(err))) {
            snprintf(text, sizeof(text), "存档 %d · %s · 第%u页", i + 1,
                     chapter_name(st.scene), (unsigned)st.page + 1);
        } else {
            snprintf(text, sizeof(text), "存档 %d · 空", i + 1);
        }
        lv_label_set_text(s_ui.slot_lbl[i], text);
        row_style(s_ui.slot_rows[i], i == s_slot_sel, true);
        lv_obj_set_style_text_color(s_ui.slot_lbl[i],
                                    lv_color_hex(i == s_slot_sel ? C_ACCENT : C_INK), 0);
    }
}

static void refresh_gallery(void)
{
    for (uint32_t i = 0; i < s_cg_count && i < 12; i++) {
        bool unlocked = (s_unlock[i / 16] & (uint16_t)(1u << (i % 16))) != 0;
        if (unlocked && s_thumb_px[i]) {
            lv_obj_remove_flag(s_ui.gal_imgs[i], LV_OBJ_FLAG_HIDDEN);
            lv_image_set_src(s_ui.gal_imgs[i], &s_thumb_dsc[i]);
        } else {
            lv_obj_add_flag(s_ui.gal_imgs[i], LV_OBJ_FLAG_HIDDEN);
        }
        lv_obj_set_style_border_width(s_ui.gal_cells[i], i == s_gal_sel ? 2 : 1, 0);
        lv_obj_set_style_border_color(s_ui.gal_cells[i],
                                      lv_color_hex(i == s_gal_sel ? C_ACCENT : C_PANEL2), 0);
    }
    if (s_cg_count == 0) {
        lv_label_set_text(s_ui.gal_name, "没有可鉴赏的 CG");
        return;
    }
    yahbs_cg_t cg;
    if (s_gal_sel < s_cg_count && yahbs_pack_cg(s_gal_sel, &cg)) {
        bool unlocked = (s_unlock[s_gal_sel / 16] &
                         (uint16_t)(1u << (s_gal_sel % 16))) != 0;
        const char *name = yahbs_pack_str(cg.name_off, NULL);
        const char *series = yahbs_pack_str(cg.series_off, NULL);
        char buf[80];
        snprintf(buf, sizeof(buf), "%s · %s", unlocked ? (name ? name : "?") : "未解锁",
                 series ? series : "");
        lv_label_set_text(s_ui.gal_name, buf);
    }
}

static void refresh_music(void)
{
    for (uint32_t i = 0; i < s_bgm_count && i < 8; i++) {
        yahbs_asset_t a;
        if (!yahbs_pack_asset(s_bgm_assets[i], &a)) continue;
        const char *name = yahbs_pack_str(a.name_off, NULL);
        char buf[48];
        snprintf(buf, sizeof(buf), "%s %s", i == s_music_playing ? ">" : " ",
                 name ? name : "?");
        lv_label_set_text(s_ui.music_lbl[i], buf);
        lv_obj_remove_flag(s_ui.music_rows[i], LV_OBJ_FLAG_HIDDEN);
        row_style(s_ui.music_rows[i], i == s_music_sel, true);
        lv_obj_set_style_text_color(s_ui.music_lbl[i],
                                    lv_color_hex(i == s_music_sel ? C_ACCENT : C_INK), 0);
    }
}

static void refresh_settings(void)
{
    char buf[48];
    snprintf(buf, sizeof(buf), "字号：%dpx（OK 切换）", s_font_px);
    lv_label_set_text(s_ui.set_lbl[0], buf);
    snprintf(buf, sizeof(buf), "音量：%d%%（OK 调整）", s_master);
    lv_label_set_text(s_ui.set_lbl[1], buf);
    lv_label_set_text(s_ui.set_lbl[2], "版本信息");
    lv_label_set_text(s_ui.set_lbl[3], "返回");
    for (int i = 0; i < 4; i++) {
        row_style(s_ui.set_rows[i], i == s_set_sel, true);
        lv_obj_set_style_text_color(s_ui.set_lbl[i],
                                    lv_color_hex(i == s_set_sel ? C_ACCENT : C_INK), 0);
    }
}

static void refresh_about(void)
{
    const char *src = NULL;
    yahbs_pack_meta(3, &src);
    uint32_t id = yahbs_pack_build_id();
    const uint8_t *d = yahbs_pack_digest();
    char buf[400];
    snprintf(buf, sizeof(buf),
             "Your account has been suspended\n"
             "AI 娘同人视觉小说 · 简体中文离线移植\n\n"
             "资源包 build %08X\n"
             "源清单摘要 %02X%02X%02X%02X…\n"
             "包大小 %u 字节\n\n"
             "引擎语义参考 OpenWebGAL/WebGAL（只解析本作实际用到的指令）。\n"
             "中文字体 Noto Sans SC（SIL OFL 1.1），按剧本+界面字符子集化。\n"
             "本移植不包含 en/ 与 zh_TW/ 剧本。",
             (unsigned)id, d[0], d[1], d[2], d[3],
             (unsigned)(_binary_yahbs_pack_end - _binary_yahbs_pack_start));
    lv_label_set_text(s_ui.about_lbl, buf);
}

static void hide_all_roots(void)
{
    lv_obj_add_flag(s_ui.intro, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(s_ui.choice, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(s_ui.menu, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(s_ui.hist, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(s_ui.slots, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(s_ui.gal, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(s_ui.music, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(s_ui.set, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(s_ui.about, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(s_ui.gate, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(s_ui.ending, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(s_ui.title_panel, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(s_ui.text_panel, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(s_ui.name_box, LV_OBJ_FLAG_HIDDEN);
}

static void refresh(void)
{
    hide_all_roots();
    s_stage_visible = false;
    s_stage_clip = YAHBS_STAGE_H;
    switch (s_screen) {
    case SCR_TITLE:
        s_stage_visible = true;
        lv_obj_remove_flag(s_ui.title_panel, LV_OBJ_FLAG_HIDDEN);
        refresh_title();
        break;
    case SCR_READ:
        s_stage_visible = true;
        lv_obj_remove_flag(s_ui.text_panel, LV_OBJ_FLAG_HIDDEN);
        refresh_read();
        break;
    case SCR_CGVIEW:
        s_stage_visible = true;
        s_cg_view_active = true;
        lv_obj_remove_flag(s_ui.text_panel, LV_OBJ_FLAG_HIDDEN);
        lv_label_set_text(s_ui.text_lbl, "");
        if (s_cg_sel < s_cg_count) {
            yahbs_cg_t cg;
            if (yahbs_pack_cg(s_cg_sel, &cg)) {
                const char *name = yahbs_pack_str(cg.name_off, NULL);
                lv_obj_set_style_text_font(s_ui.text_lbl, yahbs_font(20), 0);
                lv_label_set_text(s_ui.text_lbl, name ? name : "");
            }
        }
        break;
    case SCR_CHOICE:
        s_stage_visible = true;
        s_stage_clip = 96;
        lv_obj_remove_flag(s_ui.choice, LV_OBJ_FLAG_HIDDEN);
        refresh_choice();
        break;
    case SCR_INTRO:
        lv_obj_remove_flag(s_ui.intro, LV_OBJ_FLAG_HIDDEN);
        refresh_intro();
        break;
    case SCR_ENDING:
        lv_obj_remove_flag(s_ui.ending, LV_OBJ_FLAG_HIDDEN);
        break;
    case SCR_MENU:
        lv_obj_remove_flag(s_ui.menu, LV_OBJ_FLAG_HIDDEN);
        refresh_menu();
        break;
    case SCR_HISTORY:
        lv_obj_remove_flag(s_ui.hist, LV_OBJ_FLAG_HIDDEN);
        refresh_history();
        break;
    case SCR_SLOTS:
        lv_obj_remove_flag(s_ui.slots, LV_OBJ_FLAG_HIDDEN);
        refresh_slots();
        break;
    case SCR_GALLERY:
        lv_obj_remove_flag(s_ui.gal, LV_OBJ_FLAG_HIDDEN);
        refresh_gallery();
        break;
    case SCR_MUSIC:
        lv_obj_remove_flag(s_ui.music, LV_OBJ_FLAG_HIDDEN);
        refresh_music();
        break;
    case SCR_SETTINGS:
        lv_obj_remove_flag(s_ui.set, LV_OBJ_FLAG_HIDDEN);
        refresh_settings();
        break;
    case SCR_ABOUT:
        lv_obj_remove_flag(s_ui.about, LV_OBJ_FLAG_HIDDEN);
        refresh_about();
        break;
    case SCR_GATE:
        lv_obj_remove_flag(s_ui.gate, LV_OBJ_FLAG_HIDDEN);
        break;
    }
    yahbs_stage_set_visible(s_stage_visible);
    if (s_name_rect[2] > 0 && s_screen == SCR_READ) {
        yahbs_stage_set_skip_rect(s_name_rect[0], s_name_rect[1],
                                  s_name_rect[2], s_name_rect[3]);
    } else {
        yahbs_stage_set_skip_rect(0, 0, 0, 0);
    }
    if (s_ui.stage) lv_obj_invalidate(s_ui.stage);
    lv_obj_invalidate(s_ui.scr);
    mode_indicator_update();
}

static void restore_story_stage(void)
{
    if (!s_vm_started) return;
    yahbs_stage_t ns = s_vm.stage;
    ns.visible = true;
    ns.logo = -1;
    char err[64] = {0};
    (void)yahbs_stage_begin(&ns, 0, now_ms(), err, sizeof(err));
}

static bool is_overlay(screen_t s)
{
    return s == SCR_MENU || s == SCR_HISTORY || s == SCR_SLOTS ||
           s == SCR_GALLERY || s == SCR_CGVIEW || s == SCR_MUSIC ||
           s == SCR_SETTINGS || s == SCR_ABOUT;
}

static void read_snaps_clear(void)
{
    s_read_snap_count = 0;
    s_read_snap_pos = 0;
}

static void read_snaps_push(void)
{
    if (!s_vm_started || s_vm.phase != YAHBS_VM_ADVANCE) return;
    if (s_read_snap_pos + 1 < s_read_snap_count)
        s_read_snap_count = (uint8_t)(s_read_snap_pos + 1);
    if (s_read_snap_count >= YAHBS_READ_SNAPS) {
        memmove(&s_read_snaps[0], &s_read_snaps[1],
                sizeof(s_read_snaps[0]) * (YAHBS_READ_SNAPS - 1));
        s_read_snap_count = YAHBS_READ_SNAPS - 1;
        if (s_read_snap_pos > 0) s_read_snap_pos--;
    }
    read_snap_t *snap = &s_read_snaps[s_read_snap_count];
    if (!yahbs_vm_fill_save(&s_vm, &snap->st)) return;
    memcpy(snap->hist, s_vm.hist, sizeof(snap->hist));
    snap->hist_count = s_vm.hist_count;
    snap->hist_head = s_vm.hist_head;
    s_read_snap_pos = s_read_snap_count++;
}

static void set_screen(screen_t s)
{
    screen_t prev = s_screen;
    if (s != SCR_READ) s_ff_active = false;
    if (s == SCR_TITLE && yahbs_pack_ready()) {
        uint32_t title = 0, logo = 0;
        if (yahbs_pack_find_asset("title.webp", &title)) {
            yahbs_pack_find_asset("logo:mark", &logo);
            set_stage_assets((int32_t)title, logo ? (int32_t)logo : -1,
                             now_ms(), 0);
        }
    }
    if (s == SCR_READ && is_overlay(prev) && s_vm_started &&
        s_vm.phase != YAHBS_VM_TWEEN) {
        restore_story_stage();
    }
    s_screen = s;
    s_cg_view_active = s == SCR_CGVIEW;
    refresh();
}
// __YAHBS_APP_PART2__

static void show_gate(const char *msg, gate_src_t src, screen_t back)
{
    s_gate_src = src;
    s_gate_back = back;
    s_auto = false;
    s_ff_active = false;
    lv_label_set_text(s_ui.gate_lbl, msg ? msg : "未知故障");
    set_screen(SCR_GATE);
}

static void apply_phase_screen(uint32_t now)
{
    if (!s_vm_started) return;
    switch (s_vm.phase) {
    case YAHBS_VM_CHOICE:
        s_choice_sel = 0;
        set_screen(SCR_CHOICE);
        break;
    case YAHBS_VM_INTRO:
        set_screen(SCR_INTRO);
        break;
    case YAHBS_VM_GATE:
        show_gate(s_vm.gate, GATE_VM, s_screen);
        break;
    case YAHBS_VM_END:
        s_auto = false;
        s_ff_active = false;
        lv_label_set_text(s_ui.ending_lbl,
                          yahbs_vm_is_good_end(&s_vm) ? "TRUE END" : "BAD END");
        lv_label_set_text(s_ui.ending_sub,
                          yahbs_vm_is_good_end(&s_vm) ? "你好，Claude" : "信封堆");
        set_screen(SCR_ENDING);
        break;
    default:
        if (s_screen == SCR_READ) refresh_read();
        else set_screen(SCR_READ);
        break;
    }
    (void)now;
}

static void tx_start(tx_kind_t kind, screen_t back)
{
    screen_t old = s_screen;
    memset(&s_tx, 0, sizeof(s_tx));
    s_tx.active = true;
    s_tx.kind = kind;
    s_tx.cand = s_vm;
    s_tx.back = back;
    s_tx.old_screen = old;
    s_tx.start_new = !s_vm_started;
    s_tx.deadline_ms = now_ms() + 5000u;
    s_tx.font_px = s_font_px;
    s_tx.master = s_master;
}

static bool tx_restore_audio(void)
{
    if (!s_audio_ok || !yahbs_audio_ready()) return false;
    yahbs_audio_cmd_t cmd[3];
    int n = 0;
    cmd[n++] = (yahbs_audio_cmd_t){
        .kind = s_vm.bgm >= 0 ? YAHBS_AUDIO_CMD_PLAY : YAHBS_AUDIO_CMD_STOP,
        .ch = YAHBS_AUDIO_CH_BGM, .volume = 100, .fade_ms = 300,
        .asset = s_vm.bgm};
    uint32_t rain = 0;
    bool have_rain = s_vm_started && s_vm.stage.rain &&
                     yahbs_pack_find_asset("rain.mp3", &rain);
    cmd[n++] = (yahbs_audio_cmd_t){
        .kind = have_rain ? YAHBS_AUDIO_CMD_PLAY : YAHBS_AUDIO_CMD_STOP,
        .ch = YAHBS_AUDIO_CH_AMB, .volume = 60, .fade_ms = 300,
        .asset = have_rain ? (int32_t)rain : -1};
    cmd[n++] = (yahbs_audio_cmd_t){.kind = YAHBS_AUDIO_CMD_STOP,
                                   .ch = YAHBS_AUDIO_CH_SE, .fade_ms = 300};
    uint32_t tokens[3] = {0};
    return yahbs_audio_submit(cmd, n, tokens);
}

static bool tx_cancel_audio(void)
{
    uint32_t tokens[4];
    uint8_t chs[4];
    int n = 0;
    if (s_tx.kind == TX_VM) {
        if (s_tx.cand.audio_pending) {
            tokens[n] = s_tx.cand.audio_token;
            chs[n] = s_tx.cand.audio_ch;
            n++;
        }
    } else {
        for (int i = 0; i < s_tx.token_count && n < 4; i++) {
            tokens[n] = s_tx.tokens[i];
            chs[n] = s_tx.token_ch[i];
            n++;
        }
    }
    if (n == 0) return false;
    (void)yahbs_audio_cancel(tokens, chs, n);
    return true;
}

static void tx_fail(const char *msg)
{
    if (!s_tx.active) return;
    screen_t back = s_tx.old_screen;
    bool touched = tx_cancel_audio();
    bool restored = !touched || tx_restore_audio();
    s_tx.active = false;
    s_auto = false;
    if (!s_vm_started) (void)title_audio_start(true);
    char full[256];
    snprintf(full, sizeof(full), "%s%s",
             msg && msg[0] ? msg : "事务准备失败",
             restored ? "" : " (audio restore enqueue failed)");
    show_gate(full, GATE_APP_BACK, back);
}

static bool tx_commit(void)
{
    char err[96] = {0};
    bool rewind = s_tx.rewind;
    bool fast = s_tx.fast;
    yahbs_stage_t cur;
    yahbs_stage_get(&cur);
    bool stage_changed = !yahbs_stage_same(&s_tx.cand.stage, &cur);
    if (stage_changed &&
        !yahbs_stage_validate(&s_tx.cand.stage, err, sizeof(err))) {
        tx_fail(err);
        return false;
    }
    if (memcmp(s_tx.cand.unlock, s_vm.unlock, sizeof(s_vm.unlock)) != 0 &&
        !yahbs_unlock_save(s_tx.cand.unlock)) {
        tx_fail("鉴赏解锁写入 NVS 失败");
        return false;
    }
    if (stage_changed &&
        !yahbs_stage_commit(&s_tx.cand.stage, s_tx.cand.stage_fade_ms,
                            now_ms(), err, sizeof(err))) {
        tx_fail(err);
        return false;
    }
    // A 0 ms commit leaves the stage not busy, so app_tick does not
    // schedule the busy/rain repaint.  A same-screen READ commit only
    // refreshes text, so invalidate the stage once here or the new sprite
    // state never reaches the panel.
    if (stage_changed) {
        if (fast) s_ff_stage_dirty = true;
        else if (s_ui.stage) lv_obj_invalidate(s_ui.stage);
    }
    s_vm = s_tx.cand;
    if (rewind) {
        s_read_snap_pos = s_tx.rewind_pos;
        memcpy(s_vm.hist, s_tx.hist, sizeof(s_vm.hist));
        s_vm.hist_count = s_tx.hist_count;
        s_vm.hist_head = s_tx.hist_head;
    } else if (s_tx.start_new || s_tx.kind == TX_LOAD) {
        read_snaps_clear();
    }
    s_vm_started = true;
    s_font_px = s_tx.font_px;
    s_master = s_tx.master;
    bool autosave = s_tx.autosave_on_commit;
    if (s_tx.kind == TX_LOAD || s_tx.start_new) s_title_bgm_token = 0;
    s_tx.active = false;
    yahbs_audio_set_master(s_master);
    apply_phase_screen(now_ms());
    if (!fast && !rewind && s_vm.phase == YAHBS_VM_ADVANCE &&
        s_screen == SCR_READ)
        read_snaps_push();
    if (s_auto) s_auto_last_ms = now_ms();
    if (!fast && s_vm.phase == YAHBS_VM_ADVANCE) autosave_now(autosave);
    return true;
}

static bool tx_poll(uint32_t now)
{
    if (!s_tx.active) return false;
    if (now > s_tx.deadline_ms) {
        tx_fail("音频准备超时，保留原存档与正文");
        return true;
    }
    if (s_tx.kind == TX_VM) {
        char err[96] = {0};
        bool ok = yahbs_vm_tick(&s_tx.cand, now, err, sizeof(err));
        if (s_tx.cand.phase == YAHBS_VM_GATE) {
            tx_fail(s_tx.cand.gate[0] ? s_tx.cand.gate : "剧情事务失败");
            return true;
        }
        if (!ok) {
            tx_fail(err);
            return true;
        }
        if (s_tx.cand.phase == YAHBS_VM_AUDIO_WAIT) return true;
        if (s_tx.cand.phase == YAHBS_VM_TWEEN &&
            memcmp(&s_tx.cand, &s_vm, sizeof(s_vm)) == 0) {
            s_tx.active = false;
            return true;
        }
        tx_commit();
        return true;
    }
    for (int i = 0; i < s_tx.token_count; i++) {
        char err[96] = {0};
        int r = yahbs_audio_req_poll(s_tx.token_ch[i], s_tx.tokens[i],
                                     s_tx.token_stop[i], err, sizeof(err));
        if (r < 0) {
            tx_fail(err);
            return true;
        }
        if (r == 0) return true;
    }
    tx_commit();
    return true;
}

static bool tx_load_audio(void)
{
    yahbs_audio_cmd_t cmd[3];
    int n = 0;
    int bi = n++;
    cmd[bi] = (yahbs_audio_cmd_t){
        .kind = s_tx.cand.bgm >= 0 ? YAHBS_AUDIO_CMD_PLAY : YAHBS_AUDIO_CMD_STOP,
        .ch = YAHBS_AUDIO_CH_BGM, .volume = 100, .fade_ms = 600,
        .asset = s_tx.cand.bgm};
    int ai = n++;
    uint32_t rain = 0;
    bool have_rain = s_tx.cand.stage.rain &&
                     yahbs_pack_find_asset("rain.mp3", &rain);
    cmd[ai] = (yahbs_audio_cmd_t){
        .kind = have_rain ? YAHBS_AUDIO_CMD_PLAY : YAHBS_AUDIO_CMD_STOP,
        .ch = YAHBS_AUDIO_CH_AMB, .volume = 60, .fade_ms = 300,
        .asset = have_rain ? (int32_t)rain : -1};
    int si = n++;
    cmd[si] = (yahbs_audio_cmd_t){.kind = YAHBS_AUDIO_CMD_STOP,
                                  .ch = YAHBS_AUDIO_CH_SE, .fade_ms = 300};
    uint32_t tokens[3] = {0};
    if (!yahbs_audio_submit(cmd, n, tokens)) return false;
    s_tx.token_count = (uint8_t)n;
    for (int i = 0; i < n; i++) {
        s_tx.tokens[i] = tokens[i];
        s_tx.token_ch[i] = cmd[i].ch;
        s_tx.token_stop[i] = cmd[i].kind == YAHBS_AUDIO_CMD_STOP;
    }
    return true;
}

static void api_call_check(bool ok, const char *what)
{
    if (ok) return;
    char buf[160];
    snprintf(buf, sizeof(buf), "%s 失败：%s", what,
             s_vm.gate[0] ? s_vm.gate : "资源/分页校验未通过");
    show_gate(buf, GATE_APP_BACK, s_screen);
}

static bool title_audio_start(bool force)
{
    if (!s_audio_ok) {
        banner("音频初始化失败：标题 BGM 无法起播", 6000);
        return false;
    }
    uint32_t asset = 0;
    yahbs_asset_t a;
    if (!yahbs_pack_find_asset("title.mp3", &asset) ||
        !yahbs_pack_asset(asset, &a) || a.kind != YAHBS_KIND_BGM) {
        banner("资源包缺少标题 BGM title.mp3", 6000);
        return false;
    }
    if (!force && s_title_bgm_token &&
        yahbs_audio_gen(YAHBS_AUDIO_CH_BGM) == s_title_bgm_token) {
        return true;
    }
    if (!yahbs_audio_play_bgm((int32_t)asset, 600, 100)) {
        banner("标题 BGM 请求入队失败", 6000);
        return false;
    }
    s_title_bgm_token = yahbs_audio_gen(YAHBS_AUDIO_CH_BGM);
    return true;
}

static void title_audio_stop(void)
{
    s_title_bgm_token = 0;
}

static void start_game(void)
{
    if (s_tx.active) return;
    if (!s_audio_ok) {
        show_gate("音频初始化失败，不能开始剧情。",
                  GATE_APP_BACK, SCR_TITLE);
        return;
    }
    if (!yahbs_audio_stop_bgm(300)) {
        show_gate("标题 BGM 停止请求入队失败。",
                  GATE_APP_BACK, SCR_TITLE);
        return;
    }
    title_audio_stop();
    tx_start(TX_VM, SCR_TITLE);
    yahbs_metrics_t met;
    yahbs_font_metrics(s_font_px, &met);
    yahbs_vm_init(&s_tx.cand, &met, s_font_px, s_master, 308, 57);
    s_tx.font_px = s_font_px;
    s_tx.master = s_master;
    s_tx.autosave_on_commit = false;
    char err[96] = {0};
    if (!yahbs_vm_begin(&s_tx.cand, now_ms(), err, sizeof(err))) {
        tx_fail(s_tx.cand.gate[0] ? s_tx.cand.gate : err);
        return;
    }
    s_tx.cand.stage.logo = -1;
    s_tx.cand.stage.rain = false;
    s_tx.cand.stage.fig[0] = s_tx.cand.stage.fig[1] = s_tx.cand.stage.fig[2] = -1;
    s_tx.cand.stage_fade_ms = 0;
    s_auto = false;
    tx_poll(now_ms());
}

static void load_begin_ex(yahbs_save_t *st, screen_t back, bool autosave,
                          bool rewind, uint8_t rewind_pos)
{
    if (s_tx.active) return;
    s_auto = false;
    s_ff_active = false;
    tx_start(TX_LOAD, back);
    s_tx.rewind = rewind;
    s_tx.rewind_pos = rewind_pos;
    s_tx.font_px = st->font_px == 20 ? 20 : 16;
    s_tx.master = st->master;
    s_tx.autosave_on_commit = autosave;
    yahbs_metrics_t met;
    yahbs_font_metrics(s_tx.font_px, &met);
    char err[96] = {0};
    if (!yahbs_vm_load(&s_tx.cand, st, &met, now_ms(), err, sizeof(err))) {
        tx_fail(err);
        return;
    }
    if (rewind && rewind_pos < s_read_snap_count) {
        const read_snap_t *snap = &s_read_snaps[rewind_pos];
        memcpy(s_tx.hist, snap->hist, sizeof(s_tx.hist));
        s_tx.hist_count = snap->hist_count;
        s_tx.hist_head = snap->hist_head;
    }
    if (!tx_load_audio()) {
        tx_fail("载入存档的音频命令无法原子入队");
        return;
    }
    s_auto = false;
    tx_poll(now_ms());
}

static void load_begin(yahbs_save_t *st, screen_t back, bool autosave)
{
    load_begin_ex(st, back, autosave, false, 0);
}

static void title_load_continue(void)
{
    yahbs_save_t st;
    char err[96] = {0};
    if (!yahbs_save_read(YAHBS_AUTO_SLOT, &st, err, sizeof(err))) {
        banner("没有可继续的存档", 2500);
        return;
    }
    load_begin(&st, SCR_TITLE, true);
}

static void load_slot(int slot)
{
    yahbs_save_t st;
    char err[96] = {0};
    if (!yahbs_save_read(slot, &st, err, sizeof(err))) {
        show_gate(err, GATE_APP_BACK, SCR_SLOTS);
        return;
    }
    load_begin(&st, SCR_SLOTS, false);
}

static void save_slot(int slot)
{
    if (!s_vm_started || s_vm.phase != YAHBS_VM_ADVANCE) {
        show_gate("当前场景不能存档：请先回到可阅读的对白。", GATE_APP_BACK, SCR_SLOTS);
        return;
    }
    yahbs_save_t st;
    yahbs_vm_fill_save(&s_vm, &st);
    st.elapsed_ms = now_ms();
    char err[96] = {0};
    if (!yahbs_save_write(slot, &st, err, sizeof(err))) {
        show_gate(err, GATE_APP_BACK, SCR_SLOTS);
        return;
    }
    refresh_slots();
    banner("已保存", 1500);
}

static void open_slots(bool save_mode, screen_t back)
{
    s_slot_save_mode = save_mode;
    s_slots_back = back;
    s_slot_sel = 0;
    set_screen(SCR_SLOTS);
}

static void build_gallery_cache(void)
{
    s_cg_count = yahbs_pack_cg_count();
    if (s_cg_count > 12) s_cg_count = 12;
    for (uint32_t i = 0; i < s_cg_count; i++) {
        yahbs_cg_t cg;
        if (!yahbs_pack_cg(i, &cg)) continue;
        s_cg_assets[i] = (int32_t)cg.asset;
        yahbs_asset_t a;
        if (!yahbs_pack_asset(cg.asset, &a)) continue;
        const char *name = yahbs_pack_str(a.name_off, NULL);
        char thumbname[64];
        snprintf(thumbname, sizeof(thumbname), "thumb:%s", name ? name : "");
        uint32_t tid = 0;
        const uint16_t *px = NULL;
        yahbs_asset_t ta;
        if (yahbs_pack_find_asset(thumbname, &tid) && yahbs_pack_asset(tid, &ta) &&
            yahbs_thumb_view(&ta, &px)) {
            s_thumb_px[i] = px;
            memset(&s_thumb_dsc[i], 0, sizeof(s_thumb_dsc[i]));
            s_thumb_dsc[i].header.magic = LV_IMAGE_HEADER_MAGIC;
            s_thumb_dsc[i].header.cf = LV_COLOR_FORMAT_RGB565;
            s_thumb_dsc[i].header.w = ta.w;
            s_thumb_dsc[i].header.h = ta.h;
            s_thumb_dsc[i].header.stride = ta.w * 2;
            s_thumb_dsc[i].data_size = ta.data_len;
            s_thumb_dsc[i].data = (const uint8_t *)px;
        }
    }
}

static void open_gallery(void)
{
    yahbs_unlock_load(s_unlock);
    if (s_vm_started) memcpy(s_unlock, s_vm.unlock, sizeof(s_unlock));
    build_gallery_cache();
    s_gal_sel = 0;
    set_screen(SCR_GALLERY);
}

static void open_cg_view(int idx)
{
    if (idx < 0 || idx >= (int)s_cg_count) return;
    s_cg_sel = (uint8_t)idx;
    if (!(s_unlock[idx / 16] & (uint16_t)(1u << (idx % 16)))) {
        banner("该 CG 尚未解锁", 1500);
        return;
    }
    set_stage_assets(s_cg_assets[idx], -1, now_ms(), false);
    set_screen(SCR_CGVIEW);
}

static void cg_step(int dir)
{
    for (uint32_t n = 1; n <= s_cg_count; n++) {
        int idx = (s_cg_sel + dir * (int)n + 12) % 12;
        if (idx < (int)s_cg_count &&
            (s_unlock[idx / 16] & (uint16_t)(1u << (idx % 16)))) {
            open_cg_view(idx);
            return;
        }
    }
}

static void music_fail(const char *why)
{
    s_music_phase = MUSIC_IDLE;
    s_music_target = 0xFF;
    s_music_leave = false;
    s_music_stop_after_start = false;
    s_music_token = 0;
    s_music_entry_count = 0;
    s_music_pending_target = 0xFF;
    snprintf(s_music_error, sizeof(s_music_error), "%s",
             why && why[0] ? why : "音乐试听失败");
    if (s_screen == SCR_MUSIC) {
        show_gate(s_music_error, GATE_APP_BACK, SCR_MUSIC);
    } else {
        banner(s_music_error, 5000);
    }
}

static bool music_enqueue_stop(uint8_t target, bool leave, screen_t back)
{
    if (!yahbs_audio_ready() || !yahbs_audio_can_enqueue(1) ||
        !yahbs_audio_stop_amb(200)) {
        music_fail("停止试听：音频命令入队失败");
        return false;
    }
    s_music_token = yahbs_audio_gen(YAHBS_AUDIO_CH_AMB);
    if (!s_music_token) {
        music_fail("停止试听：没有有效音频代");
        return false;
    }
    s_music_phase = MUSIC_STOP_WAIT;
    s_music_target = target;
    s_music_leave = leave;
    s_music_back = back;
    s_music_deadline = now_ms() + 2500u;
    banner("停止试听…", 1200);
    return true;
}

static bool music_enqueue_start(uint8_t target)
{
    uint32_t asset = s_bgm_assets[target];
    if (!yahbs_audio_ready() || !yahbs_audio_can_enqueue(1) ||
        !yahbs_audio_play_amb((int32_t)asset, 100, 200)) {
        music_fail("启动试听：音频命令入队失败");
        return false;
    }
    s_music_token = yahbs_audio_gen(YAHBS_AUDIO_CH_AMB);
    if (!s_music_token) {
        music_fail("启动试听：没有有效音频代");
        return false;
    }
    s_music_phase = MUSIC_START_WAIT;
    s_music_target = target;
    s_music_stop_after_start = false;
    s_music_deadline = now_ms() + 2500u;
    banner("启动试听…", 1200);
    return true;
}

// The gallery owns the audible foreground while it is open.  Suspend the
// title/story BGM and rain ambience before previewing a track, otherwise the
// old BGM keeps playing underneath the selected preview on its own channel.
// Entry is a transaction: wait for both STOP ACKs before the gallery may start
// a track, so there is never more than one active foreground source.
static bool music_suspend_scene_audio(void)
{
    s_music_scene_bgm = false;
    s_music_scene_rain = false;
    s_music_entry_count = 0;
    s_music_pending_target = 0xFF;
    s_music_leave = false;
    s_music_stop_after_start = false;
    s_music_target = 0xFF;
    if (!yahbs_audio_ready()) return true;   // preview reports its own error
    if (!s_vm_started) {
        s_music_scene_bgm = true;
    } else {
        s_music_scene_bgm = s_vm.bgm >= 0;
        s_music_scene_rain = s_vm.stage.rain;
    }
    if (!yahbs_audio_can_enqueue(2)) return false;
    if (!yahbs_audio_stop_bgm(0)) return false;
    uint32_t bgm_token = yahbs_audio_gen(YAHBS_AUDIO_CH_BGM);
    if (!bgm_token) return false;
    s_music_entry_ch[s_music_entry_count] = YAHBS_AUDIO_CH_BGM;
    s_music_entry_token[s_music_entry_count++] = bgm_token;
    if (!yahbs_audio_stop_amb(0)) return false;
    uint32_t amb_token = yahbs_audio_gen(YAHBS_AUDIO_CH_AMB);
    if (!amb_token) return false;
    s_music_entry_ch[s_music_entry_count] = YAHBS_AUDIO_CH_AMB;
    s_music_entry_token[s_music_entry_count++] = amb_token;
    s_music_phase = MUSIC_ENTER_WAIT;
    s_music_deadline = now_ms() + 2500u;
    return true;
}

static void music_restore_scene_audio(screen_t back)
{
    s_music_pending_target = 0xFF;
    s_music_entry_count = 0;
    if (!yahbs_audio_ready()) return;
    if (back == SCR_TITLE) {
        (void)title_audio_start(true);
        s_music_scene_bgm = false;
        s_music_scene_rain = false;
        return;
    }
    if (!s_vm_started) return;
    if (s_music_scene_bgm && s_vm.bgm >= 0 &&
        !yahbs_audio_play_bgm(s_vm.bgm, 600, 100)) {
        banner("恢复剧情 BGM 失败", 4000);
    }
    if (s_music_scene_rain && s_vm.stage.rain) {
        uint32_t rain = 0;
        if (!yahbs_pack_find_asset("rain.mp3", &rain) ||
            !yahbs_audio_play_amb((int32_t)rain, 60, 300)) {
            banner("恢复雨声失败", 4000);
        }
    }
    s_music_scene_bgm = false;
    s_music_scene_rain = false;
}

// The music preview uses the ambience channel.  A switch is a transaction:
// stop the old generation, wait for its STOP ACK, then start exactly one new
// generation.  A failed stop never starts the replacement.
static void music_tick(void)
{
    if (s_music_phase == MUSIC_IDLE) return;
    char err[96] = {0};
    uint32_t now = now_ms();
    if ((int32_t)(now - s_music_deadline) >= 0) {
        music_fail(s_music_phase == MUSIC_ENTER_WAIT
                       ? "等待当前音频停止超时，取消试听"
                       : (s_music_phase == MUSIC_STOP_WAIT
                              ? "停止试听超时，取消启动新曲"
                              : "启动试听超时"));
        return;
    }
    if (s_music_phase == MUSIC_ENTER_WAIT) {
        for (uint8_t i = 0; i < s_music_entry_count; i++) {
            int r = yahbs_audio_req_poll(s_music_entry_ch[i],
                                         s_music_entry_token[i], true, err,
                                         sizeof(err));
            if (r == 0) return;
            if (r < 0) {
                music_fail(err[0] ? err : "暂停当前音频失败，取消试听");
                return;
            }
        }
        s_music_entry_count = 0;
        s_music_playing = 0xFF;
        s_music_phase = MUSIC_IDLE;
        if (s_music_leave) {
            screen_t back = s_music_back;
            s_music_leave = false;
            set_screen(back);
            music_restore_scene_audio(back);
            return;
        }
        if (s_music_pending_target != 0xFF) {
            uint8_t target = s_music_pending_target;
            s_music_pending_target = 0xFF;
            (void)music_enqueue_start(target);
        }
        return;
    }
    if (s_music_phase == MUSIC_STOP_WAIT) {
        int r = yahbs_audio_req_poll(YAHBS_AUDIO_CH_AMB, s_music_token, true,
                                     err, sizeof(err));
        if (r == 0) return;
        if (r < 0) {
            music_fail(err[0] ? err : "停止试听失败，取消启动新曲");
            return;
        }
        s_music_playing = 0xFF;
        s_music_phase = MUSIC_IDLE;
        if (s_music_leave) {
            screen_t back = s_music_back;
            s_music_leave = false;
            s_music_target = 0xFF;
            set_screen(back);
            music_restore_scene_audio(back);
            return;
        }
        if (s_music_target != 0xFF) {
            uint8_t target = s_music_target;
            if (!music_enqueue_start(target)) return;
        }
        return;
    }
    if (s_music_phase == MUSIC_START_WAIT) {
        int r = yahbs_audio_req_poll(YAHBS_AUDIO_CH_AMB, s_music_token, false,
                                     err, sizeof(err));
        if (r == 0) return;
        if (r < 0) {
            music_fail(err[0] ? err : "启动试听失败");
            return;
        }
        s_music_playing = s_music_target;
        s_music_phase = MUSIC_IDLE;
        if (s_music_leave) {
            // The new start won the race with leave; stop it before leaving.
            s_music_target = 0xFF;
            (void)music_enqueue_stop(0xFF, true, s_music_back);
        } else if (s_music_stop_after_start) {
            s_music_stop_after_start = false;
            s_music_target = 0xFF;
            (void)music_enqueue_stop(0xFF, false, s_screen);
        }
    }
}

static void music_stop_preview(void)
{
    if (s_music_phase == MUSIC_ENTER_WAIT) {
        s_music_phase = MUSIC_IDLE;
        s_music_entry_count = 0;
        s_music_pending_target = 0xFF;
        s_music_leave = false;
        return;
    }
    if (s_music_phase == MUSIC_STOP_WAIT) {
        s_music_target = 0xFF;
        s_music_leave = false;
        return;
    }
    if (s_music_phase == MUSIC_START_WAIT) {
        s_music_stop_after_start = true;
        s_music_target = 0xFF;
        s_music_leave = false;
        return;
    }
    if (s_music_playing != 0xFF) {
        (void)music_enqueue_stop(0xFF, false, s_screen);
    }
}

static void open_music(void)
{
    s_bgm_count = 0;
    for (uint32_t i = 0; i < yahbs_pack_asset_count() && s_bgm_count < 8; i++) {
        yahbs_asset_t a;
        if (yahbs_pack_asset(i, &a) && a.kind == YAHBS_KIND_BGM) {
            s_bgm_assets[s_bgm_count++] = i;
        }
    }
    s_music_sel = 0;
    if (s_music_phase == MUSIC_IDLE && s_music_playing != 0xFF) {
        for (uint8_t i = 0; i < s_bgm_count; i++)
            if (i == s_music_playing) s_music_sel = i;
    }
    bool entry_ok = true;
    if (s_music_phase == MUSIC_IDLE && s_music_playing == 0xFF)
        entry_ok = music_suspend_scene_audio();
    set_screen(SCR_MUSIC);
    if (!entry_ok) music_fail("进入音乐鉴赏：音频暂停失败");
}

static void music_toggle(void)
{
    if (s_music_sel >= s_bgm_count) return;
    if (s_music_phase == MUSIC_ENTER_WAIT) {
        s_music_pending_target = s_music_sel;
        banner("准备试听…", 800);
        refresh_music();
        return;
    }
    if (s_music_phase != MUSIC_IDLE) {
        if (s_music_phase == MUSIC_STOP_WAIT) s_music_target = s_music_sel;
        else banner("试听切换中，请稍候", 1200);
        refresh_music();
        return;
    }
    if (s_music_playing == s_music_sel) {
        (void)music_enqueue_stop(0xFF, false, SCR_MUSIC);
    } else if (s_music_playing == 0xFF) {
        (void)music_enqueue_start(s_music_sel);
    } else {
        (void)music_enqueue_stop(s_music_sel, false, SCR_MUSIC);
    }
    refresh_music();
}

static void apply_font(uint8_t px)
{
    if (px != 16 && px != 20) return;
    char err[96] = {0};
    yahbs_metrics_t met;
    yahbs_font_metrics(px, &met);
    if (s_vm_started && !yahbs_vm_set_font(&s_vm, &met, px, err, sizeof(err))) {
        show_gate(err, GATE_APP_BACK, SCR_SETTINGS);
        return;
    }
    s_font_px = px;
    if (s_vm_started) s_vm.font_px = px;
    if (!yahbs_settings_store(s_font_px, s_master)) {
        banner("字号设置写入 NVS 失败", 5000);
    }
    refresh();
}

static void cycle_volume(void)
{
    static const uint8_t levels[] = {0, 25, 50, 75, 100};
    int cur = 0;
    for (int i = 0; i < 5; i++) if (levels[i] == s_master) cur = i;
    s_master = levels[(cur + 1) % 5];
    if (s_vm_started) s_vm.master = s_master;
    yahbs_audio_set_master(s_master);
    if (!yahbs_settings_store(s_font_px, s_master)) {
        banner("音量设置写入 NVS 失败", 5000);
    }
    refresh_settings();
}

static void enter_menu(void)
{
    if (!s_vm_started) return;
    if (s_ff_active || s_ff_stage_dirty) ff_finish();
    autosave_now(true);
    s_prev = SCR_READ;
    s_menu_sel = 0;
    s_auto = false;
    s_ff_active = false;
    set_screen(SCR_MENU);
}

static void return_to_title(void)
{
    if (s_ff_active || s_ff_stage_dirty) ff_finish();
    if (s_tx.active) (void)tx_cancel_audio();
    s_tx.active = false;
    autosave_now(true);
    music_stop_preview();
    s_music_scene_bgm = false;
    s_music_scene_rain = false;
    s_vm_started = false;
    s_auto = false;
    s_ff_active = false;
    read_snaps_clear();
    yahbs_audio_stop_bgm(500);
    yahbs_audio_stop_amb(300);
    yahbs_audio_stop_se(200);
    title_audio_stop();
    uint32_t title = 0, logo = 0;
    if (yahbs_pack_find_asset("title.webp", &title)) {
        yahbs_pack_find_asset("logo:mark", &logo);
        set_stage_assets((int32_t)title, logo ? (int32_t)logo : -1, now_ms(), 0);
    }
    s_title_sel = 0;
    set_screen(SCR_TITLE);
    (void)title_audio_start(true);
}

static void read_advance(void)
{
    if (!s_vm_started || s_tx.active) return;
    tx_start(TX_VM, s_screen);
    s_tx.autosave_on_commit = false;
    char err[96] = {0};
    bool ok;
    uint32_t now = now_ms();
    if (s_vm.phase == YAHBS_VM_ADVANCE) {
        ok = yahbs_vm_advance(&s_tx.cand, now, err, sizeof(err));
    } else if (s_vm.phase == YAHBS_VM_INTRO) {
        ok = yahbs_vm_intro_ok(&s_tx.cand, now, err, sizeof(err));
    } else {
        s_tx.active = false;
        return;
    }
    if (!ok) {
        tx_fail(s_tx.cand.gate[0] ? s_tx.cand.gate : err);
        return;
    }
    tx_poll(now);
}

static void read_previous(void)
{
    if (!s_vm_started || s_tx.active || s_screen != SCR_READ ||
        s_vm.phase != YAHBS_VM_ADVANCE) return;
    s_auto = false;
    s_ff_active = false;
    if (s_read_snap_pos == 0 || s_read_snap_count == 0) {
        banner("已经是开头", 1200);
        return;
    }
    uint8_t target = (uint8_t)(s_read_snap_pos - 1);
    const read_snap_t *snap = &s_read_snaps[target];
    load_begin_ex(&snap->st, SCR_READ, false, true, target);
}

static void read_next(void)
{
    if (!s_vm_started || s_tx.active || s_screen != SCR_READ ||
        s_vm.phase != YAHBS_VM_ADVANCE) return;
    s_auto = false;
    s_ff_active = false;
    if (s_read_snap_pos + 1 < s_read_snap_count) {
        uint8_t target = (uint8_t)(s_read_snap_pos + 1);
        const read_snap_t *snap = &s_read_snaps[target];
        load_begin_ex(&snap->st, SCR_READ, false, true, target);
        return;
    }
    read_advance();
}

static void sync_ff_audio(void)
{
    if (!s_audio_ok || !yahbs_audio_ready()) return;
    if (s_vm.bgm >= 0) (void)yahbs_audio_play_bgm(s_vm.bgm, 300, 100);
    else (void)yahbs_audio_stop_bgm(200);
    if (s_vm.stage.rain) {
        uint32_t rain = 0;
        if (yahbs_pack_find_asset("rain.mp3", &rain))
            (void)yahbs_audio_play_amb((int32_t)rain, 60, 200);
    } else {
        (void)yahbs_audio_stop_amb(200);
    }
    (void)yahbs_audio_stop_se(150);
}

static void ff_finish(void)
{
    if (!s_ff_active && !s_ff_stage_dirty) return;
    s_ff_active = false;
    char err[96] = {0};
    if (s_ff_stage_dirty) {
        (void)yahbs_stage_commit(&s_vm.stage, 0, now_ms(), err, sizeof(err));
        s_ff_stage_dirty = false;
        if (s_ui.stage) lv_obj_invalidate(s_ui.stage);
    }
    sync_ff_audio();
    refresh();
    if (s_screen == SCR_READ && s_vm.phase == YAHBS_VM_ADVANCE) {
        read_snaps_push();
        autosave_now(true);
    }
    mode_indicator_update();
}

static void ff_tick(uint32_t now)
{
    if (!s_ff_active || s_tx.active || s_screen != SCR_READ ||
        s_vm.phase != YAHBS_VM_ADVANCE) return;
    uint32_t start = now_ms();
    int steps = 0;
    while (s_ff_active && !s_tx.active && s_screen == SCR_READ &&
           s_vm.phase == YAHBS_VM_ADVANCE) {
        // Let the main loop consume RELEASE/other keys before another line.
        if (yahbs_input_count() > 0) break;
        tx_start(TX_VM, s_screen);
        s_tx.fast = true;
        s_tx.autosave_on_commit = false;
        char err[96] = {0};
        if (!yahbs_vm_fast_advance(&s_tx.cand, now_ms(), err, sizeof(err))) {
            tx_fail(s_tx.cand.gate[0] ? s_tx.cand.gate : err);
            break;
        }
        if (!tx_commit()) break;
        steps++;
        if (steps >= 16 || (now_ms() - start) >= 4) break;
    }
    if (s_screen != SCR_READ || s_vm.phase != YAHBS_VM_ADVANCE) ff_finish();
}

static void title_ok(void)
{
    switch (s_title_sel) {
    case 0:
        start_game();
        break;
    case 1:
        title_load_continue();
        break;
    case 2:
        open_slots(false, SCR_TITLE);
        break;
    case 3:
        open_gallery();
        break;
    case 4:
        open_music();
        break;
    case 5:
        s_prev = SCR_TITLE;
        s_set_sel = 0;
        set_screen(SCR_SETTINGS);
        break;
    default:
        break;
    }
}

static void title_key(uint8_t btn, uint8_t ev)
{
    if (ev != YAHBS_EV_CLICK) return;
    if (btn == 0) s_title_sel = (uint8_t)((s_title_sel + 5) % 6);
    else if (btn == 1) s_title_sel = (uint8_t)((s_title_sel + 1) % 6);
    else if (btn == 2) title_ok();
    refresh_title();
}

static void read_key(uint8_t btn, uint8_t ev)
{
    if (btn == 0 && ev == YAHBS_EV_LONG) {
        s_ff_active = true;
        s_ff_stage_dirty = false;
        s_auto = false;
        mode_indicator_update();
        return;
    }
    if (btn == 1 && ev == YAHBS_EV_LONG) {
        s_auto = !s_auto;
        s_ff_active = false;
        s_auto_last_ms = now_ms();
        mode_indicator_update();
        return;
    }
    if (btn == 0 && ev == YAHBS_EV_CLICK) {
        s_auto = false;
        mode_indicator_update();
        read_previous();
        return;
    }
    if (btn == 1 && ev == YAHBS_EV_CLICK) {
        s_auto = false;
        mode_indicator_update();
        read_next();
        return;
    }
    if (btn == 2 && ev == YAHBS_EV_CLICK) {
        if (s_ok_suppress_click) return;
        s_auto = false;
        mode_indicator_update();
        read_advance();
    }
}

static void choice_key(uint8_t btn, uint8_t ev)
{
    if (ev != YAHBS_EV_CLICK || s_tx.active) return;
    if (btn == 0) s_choice_sel = (uint8_t)((s_choice_sel + s_vm.choice_count - 1) %
                                            s_vm.choice_count);
    else if (btn == 1) s_choice_sel = (uint8_t)((s_choice_sel + 1) % s_vm.choice_count);
    else if (btn == 2) {
        tx_start(TX_VM, SCR_CHOICE);
        char err[96] = {0};
        uint32_t now = now_ms();
        if (!yahbs_vm_choose(&s_tx.cand, s_choice_sel, now, err, sizeof(err))) {
            if (s_tx.cand.phase == YAHBS_VM_CHOICE) {
                screen_t back = SCR_CHOICE;
                char msg[192];
                snprintf(msg, sizeof(msg), "%s", s_tx.cand.gate);
                (void)tx_cancel_audio();
                s_tx.active = false;
                show_gate(msg, GATE_APP_BACK, back);
                return;
            }
            tx_fail(s_tx.cand.gate[0] ? s_tx.cand.gate : err);
            return;
        }
        tx_poll(now);
        return;
    }
    refresh_choice();
}

static void menu_key(uint8_t btn, uint8_t ev)
{
    if (ev == YAHBS_EV_LONG && btn == 2) {
        set_screen(SCR_READ);
        return;
    }
    if (ev != YAHBS_EV_CLICK) return;
    if (btn == 0) s_menu_sel = (uint8_t)((s_menu_sel + 7) % 8);
    else if (btn == 1) s_menu_sel = (uint8_t)((s_menu_sel + 1) % 8);
    else if (btn == 2) {
        switch (s_menu_sel) {
        case 0: set_screen(SCR_READ); break;
        case 1: s_hist_pos = 0; set_screen(SCR_HISTORY); break;
        case 2: open_slots(true, SCR_MENU); break;
        case 3: open_slots(false, SCR_MENU); break;
        case 4: open_gallery(); break;
        case 5: open_music(); break;
        case 6: s_prev = SCR_MENU; s_set_sel = 0; set_screen(SCR_SETTINGS); break;
        case 7: return_to_title(); break;
        default: break;
        }
    }
    refresh_menu();
}
static void history_key(uint8_t btn, uint8_t ev)
{
    if (ev == YAHBS_EV_LONG && btn == 2) {
        set_screen(SCR_MENU);
        return;
    }
    if (ev != YAHBS_EV_CLICK) return;
    if (btn == 0) s_hist_pos++;
    else if (btn == 1) s_hist_pos--;
    else if (btn == 2) {
        set_screen(SCR_MENU);
        return;
    }
    refresh_history();
}

static void slots_key(uint8_t btn, uint8_t ev)
{
    if (ev == YAHBS_EV_LONG && btn == 2) {
        set_screen(s_slots_back);
        return;
    }
    if (ev != YAHBS_EV_CLICK) return;
    if (btn == 0) s_slot_sel = (uint8_t)((s_slot_sel + 4) % 5);
    else if (btn == 1) s_slot_sel = (uint8_t)((s_slot_sel + 1) % 5);
    else if (btn == 2) {
        if (s_slot_save_mode) save_slot(s_slot_sel);
        else if (yahbs_save_exists(s_slot_sel)) load_slot(s_slot_sel);
        else banner("空存档", 1200);
    }
    refresh_slots();
}

static void gallery_key(uint8_t btn, uint8_t ev)
{
    if (ev == YAHBS_EV_LONG && btn == 2) {
        set_screen(s_vm_started ? SCR_MENU : SCR_TITLE);
        if (!s_vm_started) (void)title_audio_start(false);
        return;
    }
    if (ev != YAHBS_EV_CLICK) return;
    if (btn == 0) s_gal_sel = (uint8_t)((s_gal_sel + s_cg_count - 1) % s_cg_count);
    else if (btn == 1) s_gal_sel = (uint8_t)((s_gal_sel + 1) % s_cg_count);
    else if (btn == 2) open_cg_view(s_gal_sel);
    refresh_gallery();
}

static void cgview_key(uint8_t btn, uint8_t ev)
{
    if (ev == YAHBS_EV_LONG && btn == 2) {
        set_screen(SCR_GALLERY);
        return;
    }
    if (ev != YAHBS_EV_CLICK) return;
    if (btn == 0) cg_step(-1);
    else if (btn == 1) cg_step(1);
    else if (btn == 2) set_screen(SCR_GALLERY);
}

static void music_key(uint8_t btn, uint8_t ev)
{
    if (ev == YAHBS_EV_LONG && btn == 2) {
        screen_t back = s_vm_started ? SCR_MENU : SCR_TITLE;
        if (s_music_phase != MUSIC_IDLE) {
            s_music_leave = true;
            s_music_back = back;
            if (s_music_phase == MUSIC_STOP_WAIT) s_music_target = 0xFF;
            banner("停止试听后返回…", 1200);
            return;
        }
        if (s_music_playing != 0xFF) {
            (void)music_enqueue_stop(0xFF, true, back);
        } else {
            set_screen(back);
            music_restore_scene_audio(back);
        }
        return;
    }
    if (ev != YAHBS_EV_CLICK) return;
    if (btn == 0) s_music_sel = (uint8_t)((s_music_sel + s_bgm_count - 1) % s_bgm_count);
    else if (btn == 1) s_music_sel = (uint8_t)((s_music_sel + 1) % s_bgm_count);
    else if (btn == 2) music_toggle();
    refresh_music();
}

static void settings_key(uint8_t btn, uint8_t ev)
{
    if (ev == YAHBS_EV_LONG && btn == 2) {
        set_screen(s_prev);
        return;
    }
    if (ev != YAHBS_EV_CLICK) return;
    if (btn == 0) s_set_sel = (uint8_t)((s_set_sel + 3) % 4);
    else if (btn == 1) s_set_sel = (uint8_t)((s_set_sel + 1) % 4);
    else if (btn == 2) {
        if (s_set_sel == 0) apply_font(s_font_px == 16 ? 20 : 16);
        else if (s_set_sel == 1) cycle_volume();
        else if (s_set_sel == 2) set_screen(SCR_ABOUT);
        else set_screen(s_prev);
    }
    refresh_settings();
}

static void about_key(uint8_t btn, uint8_t ev)
{
    (void)btn;
    if (ev == YAHBS_EV_CLICK || ev == YAHBS_EV_LONG) set_screen(SCR_SETTINGS);
}

static void ending_key(uint8_t btn, uint8_t ev)
{
    (void)btn;
    if (ev == YAHBS_EV_CLICK || ev == YAHBS_EV_LONG) return_to_title();
}

static void gate_key(uint8_t btn, uint8_t ev)
{
    if (btn != 2 || ev != YAHBS_EV_CLICK) return;
    if (s_gate_src == GATE_VM) {
        bool to_title = false;
        char err[96] = {0};
        yahbs_vm_gate_ok(&s_vm, &to_title, now_ms(), err, sizeof(err));
        if (to_title) {
            return_to_title();
        } else {
            apply_phase_screen(now_ms());
        }
    } else if (s_gate_src == GATE_APP_TITLE) {
        if (!yahbs_pack_ready()) return;
        return_to_title();
    } else if (s_gate_src == GATE_APP_INPUT) {
        s_input_fault = false;
        yahbs_input_reset();
        set_screen(s_gate_back);
    } else {
        set_screen(s_gate_back);
    }
}

static void intro_screen_key(uint8_t btn, uint8_t ev)
{
    if (btn != 2 || s_tx.active) return;
    if (ev != YAHBS_EV_CLICK && ev != YAHBS_EV_LONG) return;
    tx_start(TX_VM, SCR_INTRO);
    char err[96] = {0};
    uint32_t now = now_ms();
    if (!yahbs_vm_intro_ok(&s_tx.cand, now, err, sizeof(err))) {
        tx_fail(s_tx.cand.gate[0] ? s_tx.cand.gate : err);
        return;
    }
    tx_poll(now);
}

static void handle_key(uint8_t btn, uint8_t ev)
{
    if (ev == YAHBS_EV_PRESS) {
        if (btn == 2) s_ok_suppress_click = false;
        if (btn == 0) s_up_suppress_click = false;
        if (btn == 1) s_down_suppress_click = false;
        return;
    }
    if (ev == YAHBS_EV_RELEASE) {
        if (btn == 2) s_ok_long = false;
        if (btn == 0 && (s_ff_active || s_ff_stage_dirty)) ff_finish();
        mode_indicator_update();
        return;
    }
    if (s_tx.active) return;   // no story/menu key may pass a pending commit
    if (s_screen == SCR_READ && ev == YAHBS_EV_LONG && btn == 0) {
        s_up_suppress_click = true;
        read_key(btn, ev);
        return;
    }
    if (s_screen == SCR_READ && ev == YAHBS_EV_LONG && btn == 1) {
        s_down_suppress_click = true;
        read_key(btn, ev);
        return;
    }
    if (ev == YAHBS_EV_LONG && btn == 2) {
        s_ok_long = true;
        s_ok_suppress_click = true;
        if (s_screen == SCR_READ) {
            enter_menu();
            return;
        }
    }
    if (ev == YAHBS_EV_CLICK && btn == 2 && s_ok_suppress_click) return;
    if (ev == YAHBS_EV_CLICK && btn == 0 && s_up_suppress_click) return;
    if (ev == YAHBS_EV_CLICK && btn == 1 && s_down_suppress_click) return;
    switch (s_screen) {
    case SCR_TITLE: title_key(btn, ev); break;
    case SCR_READ: read_key(btn, ev); break;
    case SCR_CHOICE: choice_key(btn, ev); break;
    case SCR_INTRO: intro_screen_key(btn, ev); break;
    case SCR_MENU: menu_key(btn, ev); break;
    case SCR_HISTORY: history_key(btn, ev); break;
    case SCR_SLOTS: slots_key(btn, ev); break;
    case SCR_GALLERY: gallery_key(btn, ev); break;
    case SCR_CGVIEW: cgview_key(btn, ev); break;
    case SCR_MUSIC: music_key(btn, ev); break;
    case SCR_SETTINGS: settings_key(btn, ev); break;
    case SCR_ABOUT: about_key(btn, ev); break;
    case SCR_ENDING: ending_key(btn, ev); break;
    case SCR_GATE: gate_key(btn, ev); break;
    }
}

static void sync_after_vm(void)
{
    if (!s_vm_started) return;
    switch (s_vm.phase) {
    case YAHBS_VM_GATE:
        if (s_screen != SCR_GATE) show_gate(s_vm.gate, GATE_VM, s_screen);
        break;
    case YAHBS_VM_END:
        lv_label_set_text(s_ui.ending_lbl,
                          yahbs_vm_is_good_end(&s_vm) ? "TRUE END" : "BAD END");
        lv_label_set_text(s_ui.ending_sub,
                          yahbs_vm_is_good_end(&s_vm) ? "你好，Claude" : "信封堆");
        if (s_screen != SCR_ENDING) set_screen(SCR_ENDING);
        break;
    case YAHBS_VM_CHOICE:
        if (s_screen != SCR_CHOICE) set_screen(SCR_CHOICE);
        else refresh_choice();
        break;
    case YAHBS_VM_INTRO:
        if (s_screen != SCR_INTRO) set_screen(SCR_INTRO);
        else refresh_intro();
        break;
    case YAHBS_VM_ADVANCE:
        if (s_screen != SCR_READ) set_screen(SCR_READ);
        else refresh_read();
        break;
    default:
        break;
    }
}

static uint32_t s_last_pc = 0xFFFFFFFFu;
static uint16_t s_last_page = 0xFFFF;
static uint8_t s_last_scene = 0xFF;
static uint32_t s_last_stage_paint;

static bool input_loss_pause(void)
{
    if (s_input_fault) return false;
    bool overflow = yahbs_input_take_overflow();
    uint32_t lost = yahbs_input_take_lost_release();
    if (!overflow && !lost) return false;
    s_input_fault = true;
    s_auto = false;
    s_ff_active = false;
    if (s_tx.active) {
        (void)tx_cancel_audio();
        s_tx.active = false;
    }
    yahbs_input_reset();
    char msg[160];
    snprintf(msg, sizeof(msg),
             overflow ? "输入队列溢出，已丢弃不完整按键批次"
                      : "丢失按键 RELEASE，已丢弃不完整按键批次");
    ESP_LOGW(TAG, "%s lost=%u dropped=%u", msg, (unsigned)lost,
             (unsigned)yahbs_input_dropped());
    show_gate(msg, GATE_APP_INPUT, s_screen);
    return true;
}

static void app_tick(void)
{
    uint32_t now = now_ms();
    if (s_input_fault) return;
    if (input_loss_pause()) return;
    if (s_vm_started && s_vm.stage.rain) yahbs_rain_tick(now);
    music_tick();
    if (s_screen == SCR_MUSIC) refresh_music();

    const char *af = yahbs_audio_take_fault();
    if (af) {
        if (s_tx.active) tx_fail(af);
        else {
            s_auto = false;
            s_ff_active = false;
            show_gate(af, GATE_APP_TITLE, s_screen);
        }
        return;
    }
    const char *sf = yahbs_stage_take_fault();
    if (sf) {
        if (s_tx.active) tx_fail(sf);
        else {
            s_auto = false;
            s_ff_active = false;
            show_gate(sf, GATE_APP_TITLE, s_screen);
        }
        return;
    }

    if (s_tx.active) {
        tx_poll(now);
        return;
    }

    if (s_ff_active) {
        ff_tick(now);
        mode_indicator_update();
        return;
    }

    if (s_screen == SCR_INTRO && s_vm.phase == YAHBS_VM_INTRO) {
        refresh_intro();
    }

    bool input_clear = yahbs_input_count() == 0 &&
                       yahbs_input_pending_release_mask() == 0;
    bool story_tick_ready = input_clear || s_ff_active;
    bool intro_due = s_vm.phase == YAHBS_VM_INTRO &&
        (now >= s_vm.intro_next_ms ||
         (!s_vm.intro_hold && !s_vm.intro_user && now >= s_vm.intro_until_ms));
    if (story_tick_ready && s_vm_started &&
        (s_screen == SCR_READ || s_screen == SCR_CHOICE || s_screen == SCR_INTRO) &&
        (s_vm.phase == YAHBS_VM_TWEEN || s_vm.phase == YAHBS_VM_AUDIO_WAIT ||
         intro_due)) {
        tx_start(TX_VM, s_screen);
        char err[96] = {0};
        if (!yahbs_vm_tick(&s_tx.cand, now, err, sizeof(err))) {
            tx_fail(s_tx.cand.gate[0] ? s_tx.cand.gate : err);
        } else {
            tx_poll(now);
        }
        if (s_tx.active) return;
    }
    if (input_clear && s_auto && s_screen == SCR_READ &&
        s_vm.phase == YAHBS_VM_ADVANCE && now - s_auto_last_ms >= 2000) {
        s_auto_last_ms = now;
        read_advance();
    }

    bool stage_busy = yahbs_stage_busy();
    if (stage_busy) yahbs_stage_tick(now);
    if (s_stage_visible &&
        (stage_busy || (s_vm_started && s_vm.stage.rain))) {
        if (now - s_last_stage_paint >= 80) {
            s_last_stage_paint = now;
            lv_obj_invalidate(s_ui.stage);
        }
    }
    if (s_banner_until && now > s_banner_until) {
        lv_obj_add_flag(s_ui.banner, LV_OBJ_FLAG_HIDDEN);
        s_banner_until = 0;
    }
    mode_indicator_update();
}

static void stage_flush_cb(lv_event_t *event)
{
    if (!s_stage_visible) return;
    lv_display_t *disp = lv_event_get_target(event);
    const lv_area_t *area = lv_event_get_param(event);
    lv_draw_buf_t *buf = lv_display_get_buf_active(disp);
    if (!area || !buf || !buf->data ||
        lv_display_get_color_format(disp) != LV_COLOR_FORMAT_RGB565) {
        return;
    }
    int32_t y1 = area->y1;
    int32_t y2 = area->y2;
    if (y2 >= s_stage_clip) y2 = s_stage_clip - 1;
    if (y2 < 0 || y1 > y2) return;
    int32_t stride = (int32_t)(buf->header.stride / sizeof(uint16_t));
    if (stride < lv_area_get_width(area)) return;
    // A failed render must become a visible gate on the next app tick. Do not
    // self-invalidate here: that turns a bad frame into a repaint storm.
    (void)yahbs_stage_render((uint16_t *)buf->data, area->x1, y1, area->x2,
                             y2, stride, now_ms());
}

void yahbs_app_key(bsp_btn_t btn, bsp_btn_ev_t ev)
{
    uint8_t mapped;
    switch (ev) {
    case BSP_BTN_PRESS: mapped = YAHBS_EV_PRESS; break;
    case BSP_BTN_CLICK: mapped = YAHBS_EV_CLICK; break;
    case BSP_BTN_DOUBLE: mapped = YAHBS_EV_DOUBLE; break;
    case BSP_BTN_LONG: mapped = YAHBS_EV_LONG; break;
    case BSP_BTN_RELEASE: mapped = YAHBS_EV_RELEASE; break;
    default: return;
    }
    (void)yahbs_input_push((uint8_t)btn, mapped);
}

static bool app_init(void)
{
    char err[160] = {0};
    uint32_t pack_size = (uint32_t)(_binary_yahbs_pack_end - _binary_yahbs_pack_start);
    bool pack_ok = yahbs_pack_load(_binary_yahbs_pack_start, pack_size, err, sizeof(err));
    yahbs_save_init();
    yahbs_settings_load(&s_font_px, &s_master);
    if (s_font_px != 16 && s_font_px != 20) s_font_px = 16;
    s_audio_ok = yahbs_audio_init(s_master);
    yahbs_stage_init();
    yahbs_metrics_t met;
    yahbs_font_metrics(s_font_px, &met);
    yahbs_vm_init(&s_vm, &met, s_font_px, s_master, 308, 57);
    yahbs_unlock_load(s_unlock);

    if (!bsp_lvgl_lock(100)) return false;
    build_ui();
    lv_display_add_event_cb(lv_display_get_default(), stage_flush_cb,
                            LV_EVENT_FLUSH_START, NULL);
    if (!s_audio_ok) banner("音频初始化失败：播放命令会报错", 8000);
    bsp_lvgl_unlock();

    if (!pack_ok) {
        char msg[240];
        snprintf(msg, sizeof(msg), "资源包校验失败：%s\n包大小 %u 字节", err,
                 (unsigned)pack_size);
        show_gate(msg, GATE_APP_TITLE, SCR_TITLE);
        ESP_LOGE(TAG, "%s", msg);
        return true;
    }

    uint32_t title = 0, logo = 0;
    if (!yahbs_pack_find_asset("title.webp", &title) ||
        !yahbs_pack_find_asset("logo:mark", &logo)) {
        show_gate("资源包缺少标题资源 title.webp / logo:mark", GATE_APP_TITLE, SCR_TITLE);
        return true;
    }
    if (!bsp_lvgl_lock(100)) return false;
    set_stage_assets((int32_t)title, (int32_t)logo, now_ms(), 0);
    set_screen(SCR_TITLE);
    bsp_lvgl_unlock();
    (void)title_audio_start(true);

    esp_err_t be = bsp_button_init(yahbs_platform_key_cb(), NULL);
    if (be != ESP_OK) {
        ESP_LOGE(TAG, "button init: %s", esp_err_to_name(be));
        banner("按键初始化失败", 6000);
    } else {
        yahbs_platform_set_ready();
    }
    bsp_display_backlight(90);
    ESP_LOGI(TAG, "ready: pack=%u B build=%08X free_heap=%u min_heap=%u",
             (unsigned)pack_size, (unsigned)yahbs_pack_build_id(),
             (unsigned)esp_get_free_heap_size(),
             (unsigned)esp_get_minimum_free_heap_size());
    return true;
}

void yahbs_app_run(void)
{
    s_inited = app_init();
    if (!s_inited) return;
    for (;;) {
        bool locked = bsp_lvgl_lock(50);
        if (locked) {
            if (!input_loss_pause()) {
                yahbs_input_ev_t ev;
                int n = 0;
                while (n < 8 && yahbs_input_pop(&ev)) {
                    handle_key(ev.btn, ev.ev);
                    n++;
                    if (input_loss_pause()) break;
                }
                if (!s_input_fault) app_tick();
            }
            bsp_lvgl_unlock();
        }
        vTaskDelay(pdMS_TO_TICKS(16));
    }
}
