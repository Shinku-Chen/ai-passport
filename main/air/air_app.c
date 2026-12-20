// main/air/air_app.c -- Hamidashi three-button reader application.
#include "air_app.h"

#include "air_audio.h"
#include "air_route_policy.h"
#include "air_text.h"
#include "bsp_battery.h"
#include "bsp_button.h"
#include "bsp_display.h"

#include "esp_log.h"
#include "esp_system.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "lvgl.h"

#include <stdio.h>
#include <string.h>

LV_FONT_DECLARE(air_cjk_16)

static const char *TAG = "air_app";

#define TITLE_ROW_COUNT 6
#define MENU_ROW_COUNT 6
#define EXTRAS_ROW_COUNT 5
#define SETTINGS_ROW_COUNT 5

static bool op_dma_begin(void *ctx);
static bool op_dma_decode(void *ctx, uint16_t image_index, uint16_t *canvas);
static bool op_dma_submit(void *ctx, int y, int rows, const uint16_t *pixels);
static bool op_dma_drain(void *ctx, unsigned transfers, uint32_t timeout_ms);
static bool op_dma_release(void *ctx);
static void op_abort_raw(air_app_t *app);
static void op_finish(air_app_t *app, bool natural);

static void enter_title(air_app_t *app);
static void refresh_title_rows(air_app_t *app);
static void show_menu(air_app_t *app);
static void show_slots(air_app_t *app, bool save_mode);
static void show_extras(air_app_t *app);
static void show_gallery(air_app_t *app);
static void show_gallery_cg(air_app_t *app);
static void show_memories(air_app_t *app);
static void show_directory(air_app_t *app);
static void show_chapters(air_app_t *app, int route);
static void show_settings(air_app_t *app);
static void show_history(air_app_t *app);
static void show_about(air_app_t *app);
static void show_ending(air_app_t *app, uint16_t ending_index);
static void show_handoff(air_app_t *app, uint8_t route);
static void show_op(air_app_t *app, air_app_page_t ret);
static void show_confirm(air_app_t *app, int action, air_app_page_t ret);
static void refresh_game(air_app_t *app);
static void show_choices(air_app_t *app);
static void show_text_page(air_app_t *app);

static void copy_utf8(char *dst, size_t cap, const char *src)
{
    if (!dst || cap == 0) return;
    if (!src) { dst[0] = 0; return; }
    size_t n = strlen(src);
    if (n >= cap) {
        n = cap - 1;
        while (n > 0 && ((unsigned char)src[n] & 0xC0u) == 0x80u) n--;
    }
    memcpy(dst, src, n);
    dst[n] = 0;
}

static void set_notice(air_app_t *app, const char *text)
{
    copy_utf8(app->notice, sizeof(app->notice), text);
    app->notice_ms = 1900;
    air_ui_set_notice(&app->ui, app->notice);
}

static void clear_notice(air_app_t *app)
{
    app->notice_ms = 0;
    air_ui_hide_notice(&app->ui);
}

static air_ui_row_t *row(air_app_t *app, int i, const char *text, const char *meta,
                         const char *preview, bool disabled)
{
    if (i < 0 || i >= AIR_APP_ROWS) return NULL;
    copy_utf8(app->row_text[i], sizeof(app->row_text[i]), text);
    copy_utf8(app->row_meta[i], sizeof(app->row_meta[i]), meta);
    copy_utf8(app->row_preview[i], sizeof(app->row_preview[i]), preview);
    app->rows[i].text = app->row_text[i];
    app->rows[i].meta = app->row_meta[i];
    app->rows[i].preview = app->row_preview[i];
    app->rows[i].disabled = disabled;
    return &app->rows[i];
}

static const air_layout_t *layout_now(const air_app_t *app)
{
    return app->store.settings.large_font ? &AIR_LAYOUT_20 : &AIR_LAYOUT_16;
}

bool air_app_route_unlocked(const air_app_t *app, uint8_t route)
{
    if (!app || route > AIR_ROUTE_SHI) return false;
    if (route == AIR_ROUTE_COMMON) return true;
    const uint16_t bit = (uint16_t)(1u << route);
    return (app->store.progress.unlocked_mask & bit) != 0 ||
           (app->store.progress.clear_mask & bit) != 0;
}

bool air_app_route_installed(const air_app_t *app, uint8_t route)
{
    if (!app || !app->pack_ok || route >= app->pack.meta.route_count) return false;
    const air_route_t *r = air_route(&app->pack, route);
    return r && (r->flags & 1u) && r->entry_node != AIR_NONE16 &&
           r->entry_node < app->pack.meta.node_count;
}

uint16_t air_app_entry_node(const air_app_t *app)
{
    if (!app || !app->pack_ok) return 0;
    const air_route_t *r = air_route(&app->pack, (uint16_t)HAMIDASHI_PKG);
    if (r && r->entry_node != AIR_NONE16 && r->entry_node < app->pack.meta.node_count) {
        return r->entry_node;
    }
    return (uint16_t)app->pack.meta.initial_node;
}

static void save_progress(air_app_t *app)
{
    (void)air_store_save_progress(&app->store);
}

static void build_save(air_app_t *app, air_save_t *save)
{
    memset(save, 0, sizeof(*save));
    save->pkg = HAMIDASHI_PKG;
    save->engine = app->engine;
    const air_node_t *n = air_node(&app->pack, app->engine.node);
    save->chapter = n ? n->chapter : AIR_NONE16;
    copy_utf8(save->chapter_name, sizeof(save->chapter_name), app->chapter);
    copy_utf8(save->preview, sizeof(save->preview), app->text);
}

static void write_auto(air_app_t *app)
{
    if (!app->engine_valid || !app->pack_ok) return;
    if (app->game_mode != AIR_GAME_NORMAL || app->engine.chapter_mode) return;
    air_save_t save;
    build_save(app, &save);
    (void)air_store_write_auto(&app->store, &save);
}

static bool valid_save(const air_app_t *app, const air_save_t *save)
{
    if (!save || !app->pack_ok) return false;
    if (save->pkg != HAMIDASHI_PKG) return false;
    if (save->engine.chapter_mode) return false;
    if (save->engine.node >= app->pack.meta.node_count) return false;
    const air_node_t *n = air_node(&app->pack, save->engine.node);
    if (!n || save->engine.frame > n->frame_count) return false;
    if (n->route != (uint16_t)HAMIDASHI_PKG) return false;
    return true;
}

static void push_history(air_app_t *app)
{
    if (app->last_valid && app->last_node == app->engine.node &&
        app->last_frame == app->engine.frame) return;
    app->last_node = app->engine.node;
    app->last_frame = app->engine.frame;
    app->last_valid = true;
    const int idx = app->history_head;
    copy_utf8(app->history_speaker[idx], sizeof(app->history_speaker[idx]), app->speaker);
    copy_utf8(app->history_text[idx], sizeof(app->history_text[idx]), app->text);
    app->history_head = (app->history_head + 1) % AIR_HISTORY_LINES;
    if (app->history_count < AIR_HISTORY_LINES) app->history_count++;
}

static void show_text_page(air_app_t *app)
{
    uint32_t start = 0, end = 0;
    if (!air_text_page_text(app->text, layout_now(app), app->page_index, &start, &end,
                            app->page_text, sizeof(app->page_text))) {
        copy_utf8(app->page_text, sizeof(app->page_text), "");
    }
    app->typing = app->store.settings.text_speed != 0 && app->page_text[0] != 0;
    app->typing_pos = 0;
    app->type_accum = 0;
    air_ui_set_game(&app->ui, app->speaker, app->typing ? "" : app->page_text,
                    app->page_index + 1, app->page_count);
}

static void reveal_one_char(air_app_t *app)
{
    const size_t len = strlen(app->page_text);
    if (app->typing_pos >= len) { app->typing = false; return; }
    const size_t n = air_utf8_char_len(app->page_text, len, app->typing_pos);
    app->typing_pos += n > 0 ? n : 1;
    if (app->typing_pos > len) app->typing_pos = len;
    const char saved = app->page_text[app->typing_pos];
    app->page_text[app->typing_pos] = 0;
    air_ui_set_text(&app->ui, app->page_text);
    app->page_text[app->typing_pos] = saved;
    if (app->typing_pos >= len) app->typing = false;
}

static void finish_typing(air_app_t *app)
{
    app->typing = false;
    air_ui_set_text(&app->ui, app->page_text);
}

static void start_engine(air_app_t *app, uint16_t node, air_game_mode_t mode)
{
    op_abort_raw(app);
    app->engine_valid = false;
    app->drawn_valid = false;
    app->typing = false;
    app->auto_mode = false;
    app->fast_forward = false;
    app->last_valid = false;
    app->history_count = 0;
    app->history_head = 0;
    app->autosave_ms = 0;
    app->game_mode = mode;
    app->page = AIR_APP_GAME;
    const bool chapter_mode = mode != AIR_GAME_NORMAL;
    const bool memory_mode = mode == AIR_GAME_MEMORY;
    air_engine_start_ex(&app->engine, &app->pack, node, app->store.progress.clear_mask,
                        chapter_mode, memory_mode);
    app->engine_valid = true;
    air_audio_stop();
    air_ui_show_page(&app->ui, AIR_PAGE_GAME);
    refresh_game(app);
}

static void enter_title(air_app_t *app)
{
    op_abort_raw(app);
    app->page = AIR_APP_TITLE;
    app->engine_valid = false;
    app->game_mode = AIR_GAME_NORMAL;
    app->typing = false;
    app->auto_mode = false;
    app->fast_forward = false;
    app->op_active = false;
    app->sub_return = AIR_APP_TITLE;
    air_ui_show_page(&app->ui, AIR_PAGE_TITLE);
    const air_ui_images_t *ui = air_ui_images(&app->pack);
    if (ui && ui->title != AIR_NONE16) {
        (void)air_image_stage(&app->ui.canvas, &app->pack, ui->title);
    } else {
        air_image_clear(&app->ui.canvas);
    }
    app->title_sel = 0;
    air_ui_set_font_scale(&app->ui, app->store.settings.large_font != 0);
    air_ui_set_panel_opacity(&app->ui, app->store.settings.panel_opacity);
    refresh_title_rows(app);
    if (app->pack.meta.audio_count > 0) {
        air_audio_play(&app->pack, AIR_AUDIO_TITLE, true, app->store.settings.volume);
    }
}

static void apply_save(air_app_t *app, const air_save_t *save)
{
    if (!valid_save(app, save)) return;
    op_abort_raw(app);
    app->engine = save->engine;
    app->engine.error = 0;
    app->engine_valid = true;
    app->game_mode = AIR_GAME_NORMAL;
    app->drawn_valid = false;
    app->typing = false;
    app->auto_mode = false;
    app->fast_forward = false;
    app->last_valid = false;
    app->history_count = 0;
    app->history_head = 0;
    app->autosave_ms = 0;
    app->page = AIR_APP_GAME;
    air_audio_stop();
    air_ui_show_page(&app->ui, AIR_PAGE_GAME);
    refresh_game(app);
}

static void start_new_game(air_app_t *app, air_game_mode_t mode)
{
    const uint8_t pkg_route = (uint8_t)HAMIDASHI_PKG;
    if (pkg_route != AIR_ROUTE_COMMON) {
#if HAMIDASHI_PKG != 0
        if (!air_route_policy_playable((uint8_t)HAMIDASHI_PKG, pkg_route,
                                       air_app_route_installed(app, pkg_route),
                                       app->store.progress.unlocked_mask,
                                       app->store.progress.clear_mask)) {
            set_notice(app, "本路线资源包缺失");
            return;
        }
#else
        if (!air_app_route_unlocked(app, pkg_route)) {
            set_notice(app, "未解锁：请先在共通包达成该路线");
            return;
        }
        if (!air_app_route_installed(app, pkg_route)) {
            set_notice(app, "本路线资源包缺失");
            return;
        }
#endif
    }
    if (mode == AIR_GAME_NORMAL && app->store.progress.selected_route != pkg_route) {
        app->store.progress.selected_route = pkg_route;
        save_progress(app);
    }
    if (mode == AIR_GAME_NORMAL && app->store.progress.handoff) {
        app->store.progress.handoff = 0;
        save_progress(app);
    }
    start_engine(app, air_app_entry_node(app), mode);
}

static void continue_game(air_app_t *app)
{
    air_save_t save;
    if (air_store_read_auto(&app->store, &save) && valid_save(app, &save)) {
        apply_save(app, &save);
        return;
    }
#if HAMIDASHI_PKG != 0
    if (air_route_policy_playable((uint8_t)HAMIDASHI_PKG, (uint8_t)HAMIDASHI_PKG,
                                  air_app_route_installed(app, (uint8_t)HAMIDASHI_PKG),
                                  app->store.progress.unlocked_mask,
                                  app->store.progress.clear_mask)) {
        start_new_game(app, AIR_GAME_NORMAL);
        return;
    }
#else
    if (HAMIDASHI_PKG != 0 && air_app_route_unlocked(app, (uint8_t)HAMIDASHI_PKG)) {
        start_new_game(app, AIR_GAME_NORMAL);
        return;
    }
#endif
    set_notice(app, "没有可继续的自动档");
}

static void refresh_title_rows(air_app_t *app)
{
    static const char *labels[TITLE_ROW_COUNT] = {
        "新的故事", "继续游戏", "章节选择", "CG 与特典", "设置", "关于",
    };
    char auto_meta[32] = "";
    if (air_store_auto_exists(&app->store)) copy_utf8(auto_meta, sizeof(auto_meta), "有自动档");
    for (int i = 0; i < TITLE_ROW_COUNT; ++i) {
        row(app, i, labels[i], i == 1 ? auto_meta : NULL, NULL, false);
    }
    char progress[64];
    if (HAMIDASHI_PKG == 0) {
        snprintf(progress, sizeof(progress), "共通线 · %s",
                 (app->store.progress.clear_mask & 1u) ? "已通关" : "可游玩");
    } else {
        const uint8_t route = (uint8_t)HAMIDASHI_PKG;
        static const char *short_names[5] = { "共通线", "妃爱线", "华乃线", "亚澄线", "诗樱线" };
#if HAMIDASHI_PKG != 0
        const char *state = air_route_policy_cleared(route, app->store.progress.clear_mask)
                                ? "已通关" : "可游玩";
#else
        const char *state = (app->store.progress.clear_mask & (1u << route)) ? "已通关" :
                            air_app_route_unlocked(app, route) ? "已解锁" : "未解锁";
#endif
        snprintf(progress, sizeof(progress), "%s · %s", short_names[route], state);
    }
    if (app->title_sel < 0) app->title_sel = 0;
    if (app->title_sel >= TITLE_ROW_COUNT) app->title_sel = TITLE_ROW_COUNT - 1;
    air_ui_set_title_rows(&app->ui, app->rows, TITLE_ROW_COUNT, app->title_sel, progress);
}

static void title_action(air_app_t *app, int index)
{
    switch (index) {
    case 0: start_new_game(app, AIR_GAME_NORMAL); break;
    case 1: continue_game(app); break;
    case 2: app->sub_return = AIR_APP_TITLE; show_directory(app); break;
    case 3: app->sub_return = AIR_APP_TITLE; app->list_sel = 0; show_extras(app); break;
    case 4: app->sub_return = AIR_APP_TITLE; show_settings(app); break;
    case 5: app->sub_return = AIR_APP_TITLE; show_about(app); break;
    default: break;
    }
}

static void show_ending(air_app_t *app, uint16_t ending_index)
{
    char title[96];
    char body[192];
    if (ending_index != AIR_NONE16 && ending_index < app->pack.meta.ending_count) {
        const air_ending_t *e = air_ending(&app->pack, ending_index);
        if (e) {
            air_text_z(&app->pack, e->title_off, title, sizeof(title));
            air_text_z(&app->pack, e->body_off, body, sizeof(body));
            if (app->game_mode == AIR_GAME_NORMAL && e->route < AIR_ROUTE_COUNT) {
                app->store.progress.clear_mask |= (uint16_t)(1u << e->route);
                save_progress(app);
            }
        } else {
            copy_utf8(title, sizeof(title), "阅读完毕");
            copy_utf8(body, sizeof(body), app->chapter);
        }
    } else {
        copy_utf8(title, sizeof(title), "阅读完毕");
        copy_utf8(body, sizeof(body), app->chapter);
    }
    app->ending_return = (app->game_mode == AIR_GAME_MEMORY) ? AIR_APP_MEMORIES : AIR_APP_TITLE;
    app->page = AIR_APP_ENDING;
    air_ui_show_page(&app->ui, AIR_PAGE_ENDING);
    air_ui_set_ending(&app->ui, title, body);
    air_audio_stop();
}

static void show_handoff(air_app_t *app, uint8_t route)
{
    if (route < AIR_ROUTE_HIY || route > AIR_ROUTE_SHI) {
        set_notice(app, "路线连接无效");
        enter_title(app);
        return;
    }
    const uint16_t bit = (uint16_t)(1u << route);
    app->store.progress.unlocked_mask |= bit;
    app->store.progress.selected_route = route;
    app->store.progress.handoff = 1;
    save_progress(app);
    const air_route_t *r = air_route(&app->pack, route);
    char route_name[48] = "路线";
    if (r) air_text_z(&app->pack, r->title_off, route_name, sizeof(route_name));
    char body[256];
    snprintf(body, sizeof(body), "已解锁「%s」\n请切换至对应路线包\n从路线第 1 章继续", route_name);
    app->page = AIR_APP_HANDOFF;
    air_ui_show_page(&app->ui, AIR_PAGE_ENDING);
    air_ui_set_ending(&app->ui, "路线入口已达成", body);
    air_audio_stop();
    ESP_LOGI(TAG, "route handoff: route=%u unlocked=0x%04x", (unsigned)route,
             (unsigned)app->store.progress.unlocked_mask);
}

static void show_choices(air_app_t *app)
{
    air_engine_view_t view;
    if (air_engine_view(&app->engine, &app->pack, &view) != AIR_STEP_CHOICE) {
        app->page = AIR_APP_ERROR;
        air_ui_show_page(&app->ui, AIR_PAGE_ERROR);
        air_ui_set_error(&app->ui, "选项状态无效");
        return;
    }
    if (view.visible == 0) {
        app->page = AIR_APP_ERROR;
        air_ui_show_page(&app->ui, AIR_PAGE_ERROR);
        air_ui_set_error(&app->ui, "没有可用选项");
        return;
    }
    app->page = AIR_APP_CHOICE;
    air_ui_show_page(&app->ui, AIR_PAGE_CHOICE);
    char buf[96];
    for (int i = 0; i < view.visible; ++i) {
        const air_choice_t *c = air_choice(&app->pack, view.visible_index[i]);
        copy_utf8(buf, sizeof(buf), "");
        if (c) air_text_z(&app->pack, c->text_off, buf, sizeof(buf));
        row(app, i, buf, NULL, NULL, false);
    }
    if (app->list_sel < 0) app->list_sel = 0;
    if (app->list_sel >= view.visible) app->list_sel = view.visible - 1;
    air_ui_set_choice_rows(&app->ui, app->rows, view.visible, app->list_sel);
}

static void refresh_game(air_app_t *app)
{
    if (!app->engine_valid) return;
    air_engine_view_t view;
    const air_step_t step = air_engine_view(&app->engine, &app->pack, &view);
    if (step == AIR_STEP_ERROR) {
        app->page = AIR_APP_ERROR;
        air_ui_show_page(&app->ui, AIR_PAGE_ERROR);
        char msg[128];
        snprintf(msg, sizeof(msg), "剧情连接失败\n节点 %s", air_engine_node_id(&app->pack, &app->engine));
        air_ui_set_error(&app->ui, msg);
        return;
    }
    if (step == AIR_STEP_END) { show_ending(app, view.ending); return; }
    if (step == AIR_STEP_HANDOFF) { show_handoff(app, view.handoff_route); return; }
    if (step == AIR_STEP_CHOICE) { show_choices(app); return; }
    if (step == AIR_STEP_OP) {
        show_op(app, AIR_APP_GAME);
        return;
    }
    app->page = AIR_APP_GAME;
    air_ui_show_page(&app->ui, AIR_PAGE_GAME);
    air_engine_text(&app->pack, &app->engine, app->text, sizeof(app->text));
    air_engine_speaker(&app->pack, &app->engine, app->speaker, sizeof(app->speaker));
    const char *chapter = air_engine_chapter_title(&app->pack, &app->engine);
    copy_utf8(app->chapter, sizeof(app->chapter), chapter);
    air_ui_set_chapter(&app->ui, app->chapter);
    if (!app->drawn_valid || app->drawn_picture != view.picture) {
        if (!air_image_scene(&app->ui.canvas, &app->pack, view.picture)) {
            set_notice(app, "画面解码失败");
        }
        app->drawn_picture = view.picture;
        app->drawn_valid = true;
    }
    app->page_count = air_text_pages(app->text, layout_now(app), app->page_offsets,
                                     AIR_MAX_PAGES + 1);
    if (app->page_count < 1) app->page_count = 1;
    app->page_index = 0;
    if (app->game_mode == AIR_GAME_NORMAL) push_history(app);
    show_text_page(app);
}

static void advance_game(air_app_t *app)
{
    if (app->page != AIR_APP_GAME || !app->engine_valid) return;
    if (app->typing) { finish_typing(app); return; }
    if (app->page_index + 1 < app->page_count) {
        app->page_index++;
        show_text_page(app);
        return;
    }
    air_engine_advance(&app->engine, &app->pack);
    refresh_game(app);
}

static void show_menu(air_app_t *app)
{
    if (app->page == AIR_APP_GAME || app->page == AIR_APP_CHOICE) app->menu_return = app->page;
    app->page = AIR_APP_MENU;
    app->typing = false;
    app->auto_mode = false;
    app->fast_forward = false;
    air_ui_show_page(&app->ui, AIR_PAGE_MENU);
    static const char *labels[MENU_ROW_COUNT] = {
        "继续阅读", "存档", "读档", "历史回看", "设置", "返回标题",
    };
    for (int i = 0; i < MENU_ROW_COUNT; ++i) row(app, i, labels[i], NULL, NULL, false);
    if (app->menu_sel < 0) app->menu_sel = 0;
    if (app->menu_sel >= MENU_ROW_COUNT) app->menu_sel = MENU_ROW_COUNT - 1;
    air_ui_set_rows(&app->ui, AIR_LIST_COMPACT, "游戏菜单", NULL,
                    "长按 OK 返回阅读", app->rows, MENU_ROW_COUNT, app->menu_sel);
}

static void menu_action(air_app_t *app, int index)
{
    switch (index) {
    case 0:
        app->page = app->menu_return;
        air_ui_show_page(&app->ui, app->page == AIR_APP_CHOICE ? AIR_PAGE_CHOICE : AIR_PAGE_GAME);
        if (app->page == AIR_APP_CHOICE) show_choices(app);
        else refresh_game(app);
        break;
    case 1:
        if (app->game_mode != AIR_GAME_NORMAL || app->engine.chapter_mode) {
            set_notice(app, "鉴赏/章节模式不存档");
        } else {
            app->sub_return = AIR_APP_MENU;
            show_slots(app, true);
        }
        break;
    case 2: app->sub_return = AIR_APP_MENU; show_slots(app, false); break;
    case 3: app->sub_return = AIR_APP_MENU; show_history(app); break;
    case 4: app->sub_return = AIR_APP_MENU; show_settings(app); break;
    case 5: show_confirm(app, 2, AIR_APP_MENU); break;
    default: break;
    }
}

static void slot_meta(air_app_t *app, bool auto_slot, int slot, char *label, size_t label_cap,
                      char *meta, size_t meta_cap, char *preview, size_t preview_cap)
{
    air_save_t save;
    const bool ok = auto_slot ? air_store_read_auto(&app->store, &save)
                              : air_store_read_slot(&app->store, slot, &save);
    if (ok && valid_save(app, &save)) {
        snprintf(label, label_cap, auto_slot ? "自动档" : "存档 %d", slot + 1);
        copy_utf8(meta, meta_cap, save.chapter_name);
        copy_utf8(preview, preview_cap, save.preview);
    } else {
        snprintf(label, label_cap, auto_slot ? "自动档" : "存档 %d", slot + 1);
        copy_utf8(meta, meta_cap, "空");
        copy_utf8(preview, preview_cap, "");
    }
}

static void show_slots(air_app_t *app, bool save_mode)
{
    app->page = save_mode ? AIR_APP_SLOTS_SAVE : AIR_APP_SLOTS_LOAD;
    app->slot_save_mode = save_mode;
    const int total = save_mode ? AIR_SLOT_COUNT : AIR_SLOT_COUNT + 1;
    air_ui_show_page(&app->ui, AIR_PAGE_LIST);
    char label[24], meta[64], preview[96];
    for (int i = 0; i < total; ++i) {
        const bool auto_slot = !save_mode && i == 0;
        const int slot = save_mode ? i : i - 1;
        slot_meta(app, auto_slot, slot, label, sizeof(label), meta, sizeof(meta),
                  preview, sizeof(preview));
        row(app, i, label, meta, preview, false);
    }
    if (app->slot_sel < 0) app->slot_sel = 0;
    if (app->slot_sel >= total) app->slot_sel = total - 1;
    if (app->list_top > app->slot_sel) app->list_top = app->slot_sel;
    if (app->slot_sel >= app->list_top + 3) app->list_top = app->slot_sel - 2;
    air_ui_set_window(&app->ui, AIR_LIST_CARD, save_mode ? "保存进度" : "读取进度", NULL,
                      "长按 OK 返回", app->rows, 3, app->list_top, total, app->slot_sel);
}

static void save_slot(air_app_t *app, int slot)
{
    if (app->game_mode != AIR_GAME_NORMAL || app->engine.chapter_mode) {
        set_notice(app, "鉴赏/章节模式不存档");
        show_menu(app);
        return;
    }
    air_save_t save;
    build_save(app, &save);
    if (air_store_write_slot(&app->store, slot, &save)) set_notice(app, "已保存");
    else set_notice(app, "保存失败");
    show_slots(app, true);
}

static void load_slot(air_app_t *app, bool auto_slot, int slot)
{
    air_save_t save;
    const bool ok = auto_slot ? air_store_read_auto(&app->store, &save)
                              : air_store_read_slot(&app->store, slot, &save);
    if (!ok || !valid_save(app, &save)) {
        set_notice(app, "读档失败");
        return;
    }
    apply_save(app, &save);
}

static void settings_rows(air_app_t *app)
{
    air_ui_show_page(&app->ui, AIR_PAGE_LIST);
    static const char *speed_names[] = {"即时", "快速", "标准", "慢速"};
    static const char *auto_names[] = {"慢", "标准", "快"};
    static const char *opacity_names[] = {"18%", "30%", "42%", "55%", "70%"};
    row(app, 0, "文字速度", speed_names[app->store.settings.text_speed % 4], NULL, false);
    row(app, 1, "自动速度", auto_names[app->store.settings.auto_speed % 3], NULL, false);
    char vol[16]; snprintf(vol, sizeof(vol), "%d%%", app->store.settings.volume);
    row(app, 2, "音量", vol, NULL, false);
    row(app, 3, "对话框不透明度", opacity_names[app->store.settings.panel_opacity % 5], NULL, false);
    row(app, 4, "大字号", app->store.settings.large_font ? "开" : "关", NULL, false);
    if (app->settings_sel < 0) app->settings_sel = 0;
    if (app->settings_sel >= SETTINGS_ROW_COUNT) app->settings_sel = SETTINGS_ROW_COUNT - 1;
    air_ui_set_rows(&app->ui, AIR_LIST_COMPACT, "设置", NULL, "OK 切换 · 长按 OK 返回",
                    app->rows, SETTINGS_ROW_COUNT, app->settings_sel);
}

static void show_settings(air_app_t *app)
{
    app->page = AIR_APP_SETTINGS;
    app->list_top = 0;
    settings_rows(app);
}

static void settings_change(air_app_t *app, int index)
{
    switch (index) {
    case 0: app->store.settings.text_speed = (app->store.settings.text_speed + 1) % 4; break;
    case 1: app->store.settings.auto_speed = (app->store.settings.auto_speed + 1) % 3; break;
    case 2:
        app->store.settings.volume = (uint8_t)((app->store.settings.volume / 20 + 1) % 6 * 20);
        air_audio_set_volume(app->store.settings.volume);
        break;
    case 3:
        app->store.settings.panel_opacity = (app->store.settings.panel_opacity + 1) % 5;
        air_ui_set_panel_opacity(&app->ui, app->store.settings.panel_opacity);
        break;
    case 4:
        app->store.settings.large_font = app->store.settings.large_font ? 0 : 1;
        air_ui_set_font_scale(&app->ui, app->store.settings.large_font != 0);
        break;
    default: break;
    }
    (void)air_store_save_settings(&app->store);
    settings_rows(app);
}

static void show_history(air_app_t *app)
{
    app->page = AIR_APP_HISTORY;
    air_ui_show_page(&app->ui, AIR_PAGE_LIST);
    const int total = app->history_count;
    if (app->history_sel >= total) app->history_sel = total > 0 ? total - 1 : 0;
    if (app->history_sel < 0) app->history_sel = 0;
    if (app->history_sel < app->list_top) app->list_top = app->history_sel;
    if (app->history_sel >= app->list_top + 3) app->list_top = app->history_sel - 2;
    for (int i = 0; i < 3; ++i) {
        const int pos = app->list_top + i;
        if (pos >= total) break;
        const int idx = (app->history_head - 1 - pos + AIR_HISTORY_LINES * 2) % AIR_HISTORY_LINES;
        row(app, i, app->history_speaker[idx][0] ? app->history_speaker[idx] : "旁白",
            NULL, app->history_text[idx], false);
    }
    air_ui_set_window(&app->ui, AIR_LIST_HISTORY, "历史回看", NULL, "长按 OK 返回",
                      app->rows, 3, app->list_top, total, app->history_sel);
}

static void show_extras(air_app_t *app)
{
    app->page = AIR_APP_EXTRAS;
    air_ui_show_page(&app->ui, AIR_PAGE_LIST);
    char gmeta[24], mm[24];
    const air_gallery_tab_t *tab = air_gallery_tab(&app->pack, 0);
    snprintf(gmeta, sizeof(gmeta), "%u 组", tab ? (unsigned)tab->count : 0u);
    snprintf(mm, sizeof(mm), "%u 条", (unsigned)app->pack.meta.memory_count);
    row(app, 0, "CG 鉴赏", gmeta, NULL, false);
    row(app, 1, "记忆回想", mm, NULL, app->pack.meta.memory_count == 0);
    row(app, 2, "篇章目录", "5路线", "129章", false);
    row(app, 3, "OP 动画", "2fps", "双条带 DMA", false);
    row(app, 4, "返回标题", NULL, NULL, false);
    app->list_sel = app->list_sel < 0 ? 0 : app->list_sel;
    if (app->list_sel >= EXTRAS_ROW_COUNT) app->list_sel = EXTRAS_ROW_COUNT - 1;
    air_ui_set_rows(&app->ui, AIR_LIST_COMPACT, "CG 与特典", NULL,
                    "OK 进入 · 长按 OK 返回", app->rows, EXTRAS_ROW_COUNT, app->list_sel);
}

static void extras_action(air_app_t *app, int index)
{
    switch (index) {
    case 0: app->gallery_group = 0; app->gallery_variant = 0; show_gallery(app); break;
    case 1:
        if (app->pack.meta.memory_count == 0) set_notice(app, "记忆回想收录在各路线包");
        else { app->memory_sel = 0; show_memories(app); }
        break;
    case 2: app->sub_return = AIR_APP_EXTRAS; show_directory(app); break;
    case 3: show_op(app, AIR_APP_EXTRAS); break;
    case 4: enter_title(app); break;
    default: break;
    }
}

static void show_gallery(air_app_t *app)
{
    app->page = AIR_APP_GALLERY;
    air_ui_show_page(&app->ui, AIR_PAGE_LIST);
    const air_gallery_tab_t *tab = air_gallery_tab(&app->pack, 0);
    if (!tab || tab->count == 0) {
        app->list_count = 0;
        row(app, 0, "本包未收录 CG 鉴赏", NULL, NULL, true);
        air_ui_set_rows(&app->ui, AIR_LIST_COMPACT, "CG 鉴赏", NULL, "长按 OK 返回",
                        app->rows, 1, 0);
        return;
    }
    const int total = (int)tab->count;
    if (app->gallery_group < 0) app->gallery_group = 0;
    if (app->gallery_group >= total) app->gallery_group = total - 1;
    if (app->gallery_group < app->list_top) app->list_top = app->gallery_group;
    if (app->gallery_group >= app->list_top + 7) app->list_top = app->gallery_group - 6;
    char tab_label[32];
    air_text_z(&app->pack, tab->title_off, tab_label, sizeof(tab_label));
    for (int i = 0; i < 7; ++i) {
        const int idx = app->list_top + i;
        if (idx >= total) break;
        const int gi = (int)tab->first_group + idx;
        const air_gallery_group_t *g = air_gallery_group(&app->pack, (uint16_t)gi);
        char label[64], preview[32];
        air_text_z(&app->pack, g ? g->label_off : 0, label, sizeof(label));
        snprintf(preview, sizeof(preview), "%u 张", g ? (unsigned)g->count : 0u);
        row(app, i, label, tab_label, preview, false);
    }
    air_ui_set_window(&app->ui, AIR_LIST_COMPACT, "CG 鉴赏", tab_label,
                      "OK 打开 · 长按 OK 返回", app->rows, 7, app->list_top, total,
                      app->gallery_group);
}

static void show_gallery_cg(air_app_t *app)
{
    const air_gallery_tab_t *tab = air_gallery_tab(&app->pack, 0);
    if (!tab || tab->count == 0) { show_gallery(app); return; }
    const air_gallery_group_t *g = air_gallery_group(&app->pack,
        (uint16_t)(tab->first_group + app->gallery_group));
    if (!g || g->count == 0) { show_gallery(app); return; }
    if (app->gallery_variant < 0) app->gallery_variant = 0;
    if (app->gallery_variant >= g->count) app->gallery_variant = g->count - 1;
    const air_gallery_item_t *item = air_gallery_item(&app->pack,
        (uint16_t)(g->first_item + app->gallery_variant));
    if (!item) { show_gallery(app); return; }
    app->page = AIR_APP_GALLERY_CG;
    air_ui_show_page(&app->ui, AIR_PAGE_CG);
    if (!air_image_cg(&app->ui.canvas, &app->pack, item->image)) {
        set_notice(app, "画面解码失败");
    }
    char label[64], caption[112];
    air_text_z(&app->pack, g->label_off, label, sizeof(label));
    snprintf(caption, sizeof(caption), "%s · 差分 %d/%u", label, app->gallery_variant + 1,
             (unsigned)g->count);
    air_ui_set_cg(&app->ui, caption, "上/下 切换 · OK 返回");
}

static void show_memories(air_app_t *app)
{
    app->page = AIR_APP_MEMORIES;
    air_ui_show_page(&app->ui, AIR_PAGE_LIST);
    const int total = (int)app->pack.meta.memory_count;
    if (total == 0) {
        app->memory_sel = 0;
        app->list_top = 0;
        row(app, 0, "本包未收录记忆回想", "路线包", "请切换对应路线包", true);
        air_ui_set_window(&app->ui, AIR_LIST_COMPACT, "记忆回想", NULL, "长按 OK 返回",
                          app->rows, 1, 0, 1, 0);
        return;
    }
    if (app->memory_sel < 0) app->memory_sel = 0;
    if (app->memory_sel >= total) app->memory_sel = total - 1;
    if (app->memory_sel < app->list_top) app->list_top = app->memory_sel;
    if (app->memory_sel >= app->list_top + 7) app->list_top = app->memory_sel - 6;
    for (int i = 0; i < 7; ++i) {
        const int idx = app->list_top + i;
        if (idx >= total) break;
        const air_memory_t *m = air_memory(&app->pack, (uint16_t)idx);
        char title[80], ch[32];
        air_text_z(&app->pack, m ? m->title_off : 0, title, sizeof(title));
        air_text_z(&app->pack, m ? m->char_off : 0, ch, sizeof(ch));
        row(app, i, title, ch, NULL, false);
    }
    air_ui_set_window(&app->ui, AIR_LIST_COMPACT, "记忆回想", NULL, "OK 播放 · 长按 OK 返回",
                      app->rows, 7, app->list_top, total, app->memory_sel);
}

static void show_directory(air_app_t *app)
{
    app->page = AIR_APP_DIRECTORY;
    air_ui_show_page(&app->ui, AIR_PAGE_LIST);
    const int total = (int)app->pack.meta.route_count;
    if (app->directory_sel < 0) app->directory_sel = (int)HAMIDASHI_PKG;
    if (app->directory_sel >= total) app->directory_sel = total - 1;
    if (app->list_top > app->directory_sel) app->list_top = app->directory_sel;
    if (app->directory_sel >= app->list_top + 3) app->list_top = app->directory_sel - 2;
    for (int i = 0; i < 3; ++i) {
        const int idx = app->list_top + i;
        if (idx >= total) break;
        const air_route_t *r = air_route(&app->pack, (uint16_t)idx);
        char title[64], meta[48], preview[64];
        air_text_z(&app->pack, r ? r->title_off : 0, title, sizeof(title));
        const bool installed = air_app_route_installed(app, (uint8_t)idx);
        const bool unlocked = air_app_route_unlocked(app, (uint8_t)idx);
        if (installed) {
            copy_utf8(meta, sizeof(meta), idx == (int)HAMIDASHI_PKG ? "本包" : "已安装");
#if HAMIDASHI_PKG != 0
            const bool playable = air_route_policy_playable((uint8_t)HAMIDASHI_PKG, (uint8_t)idx,
                                                            installed,
                                                            app->store.progress.unlocked_mask,
                                                            app->store.progress.clear_mask);
            copy_utf8(preview, sizeof(preview), playable ? "可游玩" : "未解锁");
#else
            copy_utf8(preview, sizeof(preview), unlocked ? "已解锁" : "未解锁");
#endif
        } else {
            copy_utf8(meta, sizeof(meta), "需切换路线包");
            copy_utf8(preview, sizeof(preview),
                      (idx > 0 && unlocked) ? "入口已达成 · 换包继续" : "请换装对应路线包");
        }
        row(app, i, title, meta, preview, !installed);
    }
    air_ui_set_window(&app->ui, AIR_LIST_CARD, "章节选择", "5 条路线 · 129 章",
                      "OK 进入 · 长按 OK 返回", app->rows, 3, app->list_top, total,
                      app->directory_sel);
}

static void show_chapters(air_app_t *app, int route)
{
    app->page = AIR_APP_CHAPTERS;
    app->chapter_route = route;
    air_ui_show_page(&app->ui, AIR_PAGE_LIST);
    const air_route_t *r = air_route(&app->pack, (uint16_t)route);
    if (!r) { show_directory(app); return; }
    const int total = (int)r->count;
    if (app->chapter_sel < 0) app->chapter_sel = 0;
    if (app->chapter_sel >= total) app->chapter_sel = total - 1;
    if (app->chapter_sel < app->list_top) app->list_top = app->chapter_sel;
    if (app->chapter_sel >= app->list_top + 3) app->list_top = app->chapter_sel - 2;
    char route_title[48];
    air_text_z(&app->pack, r->title_off, route_title, sizeof(route_title));
#if HAMIDASHI_PKG != 0
    const bool route_unlocked = air_route_policy_playable((uint8_t)HAMIDASHI_PKG, (uint8_t)route,
                                                          air_app_route_installed(app, (uint8_t)route),
                                                          app->store.progress.unlocked_mask,
                                                          app->store.progress.clear_mask);
#else
    const bool route_unlocked = air_app_route_unlocked(app, (uint8_t)route);
#endif
    for (int i = 0; i < 3; ++i) {
        const int local = app->list_top + i;
        if (local >= total) break;
        const air_chapter_t *ch = air_chapter(&app->pack, (uint16_t)(r->first_chapter + local));
        char title[80], meta[24], preview[32];
        air_text_z(&app->pack, ch ? ch->title_off : 0, title, sizeof(title));
        const bool installed = ch && ch->node != AIR_NONE16 && (ch->flags & 1u);
        copy_utf8(meta, sizeof(meta), installed ? "本包" : "未安装");
        if (!installed) copy_utf8(preview, sizeof(preview), "需切换路线包");
        else if (!route_unlocked) copy_utf8(preview, sizeof(preview), "未解锁");
        else copy_utf8(preview, sizeof(preview), "可进入");
        row(app, i, title, meta, preview, !installed || !route_unlocked);
    }
    air_ui_set_window(&app->ui, AIR_LIST_CARD, route_title, NULL,
                      "OK 进入 · 长按 OK 返回", app->rows, 3, app->list_top, total,
                      app->chapter_sel);
}

static void show_about(air_app_t *app)
{
    app->page = AIR_APP_ABOUT;
    air_ui_show_page(&app->ui, AIR_PAGE_LIST);
    const air_route_t *r = air_route(&app->pack, (uint16_t)HAMIDASHI_PKG);
    char route_name[48] = "";
    if (r) air_text_z(&app->pack, r->title_off, route_name, sizeof(route_name));
    row(app, 0, "《常轨脱离Creative》", "Hamidashi Creative", "非官方移植", false);
    row(app, 1, "本包", route_name, NULL, false);
    row(app, 2, "操作", "OK/UP 推进", "长按 OK 菜单 · 下键历史", false);
    row(app, 3, "存档", "NVS hamidashi", "3 手动档 + 自动档", false);
    row(app, 4, "来源", "xuanyide01/hamidashi-rw5", "2cebcd7 · v0.1.0", false);
    row(app, 5, "字库", "hamidashi-text.otf", "16px/4bpp", false);
    air_ui_set_rows(&app->ui, AIR_LIST_COMPACT, "关于", NULL, "长按 OK 返回",
                    app->rows, 6, 0);
}

static void show_op(air_app_t *app, air_app_page_t ret)
{
    op_abort_raw(app);
    air_audio_stop();
    app->op_return = ret;
    app->page = AIR_APP_OP;
    app->op_active = false;
    app->op_raw = false;
    app->op_fallback = false;
    const air_op_t *op = air_op(&app->pack);
    bool raw = false;
    if (op && op->count > 0) {
        app->op_active = true;
        app->op_elapsed_ms = 0;
        app->op_frame = 0;
        air_ui_op_begin(&app->ui);
        // The pre-claim screen must be flushed before raw DMA owns the panel.
        // Full post-OP page redraws use bsp_lvgl_request_redraw() to keep
        // LVGL rendering off the input task stack.
        (void)bsp_lvgl_redraw_all(500);
        app->op_dma_io.ctx = app;
        app->op_dma_io.begin = op_dma_begin;
        app->op_dma_io.decode = op_dma_decode;
        app->op_dma_io.submit = op_dma_submit;
        app->op_dma_io.drain = op_dma_drain;
        app->op_dma_io.release = op_dma_release;
        raw = air_op_dma_begin(&app->op_dma, op, (uint16_t)op->first_image,
                               app->pixels, &app->op_dma_io);
        if (raw) {
            app->op_raw = true;
        } else if (air_op_dma_fault(&app->op_dma)) {
            ESP_LOGE(TAG, "OP raw setup failed after claim; restarting");
            esp_restart();
        } else {
            ESP_LOGW(TAG, "OP raw setup failed; using LVGL OP path");
            air_ui_op_end(&app->ui);
            app->op_raw = false;
        }
    }
    if (!raw) {
        app->op_fallback = op && op->count > 0;
        air_ui_show_page(&app->ui, AIR_PAGE_CG);
        if (op && op->count > 0) {
            (void)air_image_op(&app->ui.canvas, &app->pack, (uint16_t)op->first_image);
        } else {
            const air_ui_images_t *ui = air_ui_images(&app->pack);
            if (ui && ui->title != AIR_NONE16) {
                (void)air_image_stage(&app->ui.canvas, &app->pack, ui->title);
            } else {
                air_image_clear(&app->ui.canvas);
            }
            app->op_active = false;
        }
        air_ui_set_panel_hidden(&app->ui, true);
    }
    if (app->pack.meta.audio_count > AIR_AUDIO_OP) {
        air_audio_play(&app->pack, AIR_AUDIO_OP, false, app->store.settings.volume);
    }
}

static void show_confirm(air_app_t *app, int action, air_app_page_t ret)
{
    app->confirm_action = action;
    app->confirm_return = ret;
    app->confirm_sel = 0;
    app->page = AIR_APP_CONFIRM;
    air_ui_show_page(&app->ui, AIR_PAGE_LIST);
    row(app, 0, "确定", NULL, NULL, false);
    row(app, 1, "取消", NULL, NULL, false);
    air_ui_set_rows(&app->ui, AIR_LIST_COMPACT, action == 2 ? "返回标题？" : "覆盖存档？",
                    NULL, "长按 OK 返回", app->rows, 2, 0);
}

static void confirm_action(air_app_t *app)
{
    if (app->confirm_sel != 0) {
        app->page = app->confirm_return;
        if (app->confirm_return == AIR_APP_MENU) show_menu(app);
        else if (app->confirm_return == AIR_APP_SLOTS_SAVE) show_slots(app, true);
        else enter_title(app);
        return;
    }
    if (app->confirm_action == 1) {
        save_slot(app, app->pending_slot);
    } else if (app->confirm_action == 2) {
        write_auto(app);
        enter_title(app);
    } else {
        app->page = app->confirm_return;
    }
}

bool air_app_init(air_app_t *app, const uint8_t *pack_blob, uint32_t pack_size)
{
    if (!app) return false;
    memset(app, 0, sizeof(*app));
    const char *err = NULL;
    app->pack_ok = air_pack_open(&app->pack, pack_blob, pack_size, &err);
    if (!app->pack_ok) {
        ESP_LOGE(TAG, "pack open failed: %s", err ? err : "?");
        return false;
    }
    (void)air_store_init(&app->store);
    if (!air_ui_create(&app->ui, app->pixels, &air_cjk_16)) {
        ESP_LOGE(TAG, "LVGL UI creation failed");
        return false;
    }
    air_ui_set_panel_opacity(&app->ui, app->store.settings.panel_opacity);
    air_ui_set_font_scale(&app->ui, app->store.settings.large_font != 0);
    (void)air_audio_init();
    air_audio_set_volume(app->store.settings.volume);
    app->title_sel = 0;
    app->menu_sel = 0;
    app->settings_sel = 0;
    app->history_sel = 0;
    app->slot_sel = 0;
    app->gallery_group = 0;
    app->gallery_variant = 0;
    app->chapter_sel = 0;
    app->chapter_route = HAMIDASHI_PKG;
    app->directory_sel = HAMIDASHI_PKG;
    app->memory_sel = 0;
    app->confirm_sel = 0;
    app->list_sel = 0;
    app->list_top = 0;
    app->battery = -1;
    app->ending_return = AIR_APP_TITLE;
    app->sub_return = AIR_APP_TITLE;
    air_ui_set_battery(&app->ui, app->battery);
    enter_title(app);
    return true;
}

void air_app_key(air_app_t *app, const air_key_t *key)
{
    if (!app || !key) return;
    app->idle_ms = 0;
    clear_notice(app);
    const uint8_t btn = key->btn;
    const uint8_t ev = key->ev;

    switch (app->page) {
    case AIR_APP_TITLE:
        if (ev == BSP_BTN_CLICK && btn == BSP_BTN_UP) {
            app->title_sel = (app->title_sel + TITLE_ROW_COUNT - 1) % TITLE_ROW_COUNT;
            refresh_title_rows(app);
        } else if (ev == BSP_BTN_CLICK && btn == BSP_BTN_DOWN) {
            app->title_sel = (app->title_sel + 1) % TITLE_ROW_COUNT;
            refresh_title_rows(app);
        } else if (ev == BSP_BTN_CLICK && btn == BSP_BTN_OK) {
            title_action(app, app->title_sel);
        }
        break;
    case AIR_APP_GAME:
        if (ev == BSP_BTN_CLICK && (btn == BSP_BTN_OK || btn == BSP_BTN_UP)) {
            advance_game(app);
        } else if (ev == BSP_BTN_LONG && btn == BSP_BTN_OK) {
            show_menu(app);
        } else if (ev == BSP_BTN_LONG && btn == BSP_BTN_UP) {
            app->fast_forward = true;
            air_ui_set_auto(&app->ui, app->auto_mode, app->fast_forward);
        } else if (ev == BSP_BTN_RELEASE && btn == BSP_BTN_UP) {
            app->fast_forward = false;
            air_ui_set_auto(&app->ui, app->auto_mode, app->fast_forward);
        } else if (ev == BSP_BTN_CLICK && btn == BSP_BTN_DOWN) {
            app->sub_return = AIR_APP_GAME;
            show_history(app);
        } else if (ev == BSP_BTN_LONG && btn == BSP_BTN_DOWN) {
            app->auto_mode = !app->auto_mode;
            air_ui_set_auto(&app->ui, app->auto_mode, app->fast_forward);
            set_notice(app, app->auto_mode ? "自动阅读开" : "自动阅读关");
        }
        break;
    case AIR_APP_CHOICE:
        if (ev == BSP_BTN_CLICK && btn == BSP_BTN_UP) {
            int n = air_ui_row_count(&app->ui);
            if (n < 1) n = 1;
            app->list_sel = (app->list_sel + n - 1) % n;
            show_choices(app);
        } else if (ev == BSP_BTN_CLICK && btn == BSP_BTN_DOWN) {
            int n = air_ui_row_count(&app->ui);
            if (n < 1) n = 1;
            app->list_sel = (app->list_sel + 1) % n;
            show_choices(app);
        } else if (ev == BSP_BTN_CLICK && btn == BSP_BTN_OK) {
            if (air_engine_choose(&app->engine, &app->pack, (uint8_t)app->list_sel)) {
                app->list_sel = 0;
                refresh_game(app);
            } else {
                set_notice(app, "选项不可用");
            }
        } else if (ev == BSP_BTN_LONG && btn == BSP_BTN_OK) {
            show_menu(app);
        }
        break;
    case AIR_APP_MENU:
        if (ev == BSP_BTN_CLICK && btn == BSP_BTN_UP) {
            app->menu_sel = (app->menu_sel + MENU_ROW_COUNT - 1) % MENU_ROW_COUNT; show_menu(app);
        } else if (ev == BSP_BTN_CLICK && btn == BSP_BTN_DOWN) {
            app->menu_sel = (app->menu_sel + 1) % MENU_ROW_COUNT; show_menu(app);
        } else if (ev == BSP_BTN_CLICK && btn == BSP_BTN_OK) {
            menu_action(app, app->menu_sel);
        } else if (ev == BSP_BTN_LONG && btn == BSP_BTN_OK) {
            menu_action(app, 0);
        }
        break;
    case AIR_APP_SLOTS_SAVE:
    case AIR_APP_SLOTS_LOAD: {
        const int total = app->slot_save_mode ? AIR_SLOT_COUNT : AIR_SLOT_COUNT + 1;
        if (ev == BSP_BTN_CLICK && btn == BSP_BTN_UP) {
            app->slot_sel = (app->slot_sel + total - 1) % total; show_slots(app, app->slot_save_mode);
        } else if (ev == BSP_BTN_CLICK && btn == BSP_BTN_DOWN) {
            app->slot_sel = (app->slot_sel + 1) % total; show_slots(app, app->slot_save_mode);
        } else if (ev == BSP_BTN_CLICK && btn == BSP_BTN_OK) {
            if (app->slot_save_mode) {
                app->pending_slot = app->slot_sel;
                if (air_store_slot_exists(&app->store, app->slot_sel)) {
                    show_confirm(app, 1, AIR_APP_SLOTS_SAVE);
                } else {
                    save_slot(app, app->slot_sel);
                }
            } else {
                const bool auto_slot = app->slot_sel == 0;
                load_slot(app, auto_slot, auto_slot ? 0 : app->slot_sel - 1);
            }
        } else if (ev == BSP_BTN_LONG && btn == BSP_BTN_OK) {
            if (app->sub_return == AIR_APP_MENU) show_menu(app);
            else { enter_title(app); }
        }
        break;
    }
    case AIR_APP_SETTINGS:
        if (ev == BSP_BTN_CLICK && btn == BSP_BTN_UP) {
            app->settings_sel = (app->settings_sel + SETTINGS_ROW_COUNT - 1) % SETTINGS_ROW_COUNT;
            settings_rows(app);
        } else if (ev == BSP_BTN_CLICK && btn == BSP_BTN_DOWN) {
            app->settings_sel = (app->settings_sel + 1) % SETTINGS_ROW_COUNT;
            settings_rows(app);
        } else if (ev == BSP_BTN_CLICK && btn == BSP_BTN_OK) {
            settings_change(app, app->settings_sel);
        } else if (ev == BSP_BTN_LONG && btn == BSP_BTN_OK) {
            (void)air_store_save_settings(&app->store);
            if (app->sub_return == AIR_APP_MENU) show_menu(app);
            else { enter_title(app); }
        }
        break;
    case AIR_APP_HISTORY:
        if (ev == BSP_BTN_CLICK && btn == BSP_BTN_UP) {
            app->history_sel = app->history_sel > 0 ? app->history_sel - 1 : 0; show_history(app);
        } else if (ev == BSP_BTN_CLICK && btn == BSP_BTN_DOWN) {
            if (app->history_sel + 1 < app->history_count) app->history_sel++;
            show_history(app);
        } else if ((ev == BSP_BTN_CLICK || ev == BSP_BTN_LONG) && btn == BSP_BTN_OK) {
            if (app->sub_return == AIR_APP_MENU) show_menu(app); else refresh_game(app);
        }
        break;

    case AIR_APP_EXTRAS:
        if (ev == BSP_BTN_CLICK && btn == BSP_BTN_UP) {
            app->list_sel = (app->list_sel + EXTRAS_ROW_COUNT - 1) % EXTRAS_ROW_COUNT;
            show_extras(app);
        } else if (ev == BSP_BTN_CLICK && btn == BSP_BTN_DOWN) {
            app->list_sel = (app->list_sel + 1) % EXTRAS_ROW_COUNT;
            show_extras(app);
        } else if (ev == BSP_BTN_CLICK && btn == BSP_BTN_OK) {
            extras_action(app, app->list_sel);
        } else if (ev == BSP_BTN_LONG && btn == BSP_BTN_OK) {
            enter_title(app);
        }
        break;
    case AIR_APP_GALLERY: {
        const air_gallery_tab_t *tab = air_gallery_tab(&app->pack, 0);
        const int total = tab ? (int)tab->count : 0;
        if (total <= 0) {
            if ((ev == BSP_BTN_CLICK || ev == BSP_BTN_LONG) && btn == BSP_BTN_OK) show_extras(app);
            break;
        }
        if (ev == BSP_BTN_CLICK && btn == BSP_BTN_UP) {
            app->gallery_group = (app->gallery_group + total - 1) % total; show_gallery(app);
        } else if (ev == BSP_BTN_CLICK && btn == BSP_BTN_DOWN) {
            app->gallery_group = (app->gallery_group + 1) % total; show_gallery(app);
        } else if (ev == BSP_BTN_CLICK && btn == BSP_BTN_OK) {
            app->gallery_variant = 0;
            show_gallery_cg(app);
        } else if (ev == BSP_BTN_LONG && btn == BSP_BTN_OK) {
            show_extras(app);
        }
        break;
    }
    case AIR_APP_GALLERY_CG: {
        const air_gallery_tab_t *tab = air_gallery_tab(&app->pack, 0);
        const air_gallery_group_t *g = tab ? air_gallery_group(&app->pack,
            (uint16_t)(tab->first_group + app->gallery_group)) : NULL;
        if (!g || g->count == 0) { show_gallery(app); break; }
        if (ev == BSP_BTN_CLICK && btn == BSP_BTN_UP) {
            app->gallery_variant = (app->gallery_variant + (int)g->count - 1) % (int)g->count;
            show_gallery_cg(app);
        } else if (ev == BSP_BTN_CLICK && btn == BSP_BTN_DOWN) {
            app->gallery_variant = (app->gallery_variant + 1) % (int)g->count;
            show_gallery_cg(app);
        } else if ((ev == BSP_BTN_CLICK || ev == BSP_BTN_LONG) && btn == BSP_BTN_OK) {
            show_gallery(app);
        }
        break;
    }
    case AIR_APP_MEMORIES: {
        const int total = (int)app->pack.meta.memory_count;
        if (total <= 0) {
            if (ev == BSP_BTN_LONG && btn == BSP_BTN_OK) show_extras(app);
            else if (ev == BSP_BTN_CLICK && btn == BSP_BTN_OK) set_notice(app, "记忆回想收录在各路线包");
            break;
        }
        if (ev == BSP_BTN_CLICK && btn == BSP_BTN_UP) {
            app->memory_sel = (app->memory_sel + total - 1) % total; show_memories(app);
        } else if (ev == BSP_BTN_CLICK && btn == BSP_BTN_DOWN) {
            app->memory_sel = (app->memory_sel + 1) % total; show_memories(app);
        } else if (ev == BSP_BTN_CLICK && btn == BSP_BTN_OK) {
            const air_memory_t *m = air_memory(&app->pack, (uint16_t)app->memory_sel);
            if (m && m->node < app->pack.meta.node_count) {
                start_engine(app, m->node, AIR_GAME_MEMORY);
            }
        } else if (ev == BSP_BTN_LONG && btn == BSP_BTN_OK) {
            show_extras(app);
        }
        break;
    }
    case AIR_APP_DIRECTORY:
        if (ev == BSP_BTN_CLICK && btn == BSP_BTN_UP) {
            app->directory_sel = (app->directory_sel + (int)app->pack.meta.route_count - 1) %
                                 (int)app->pack.meta.route_count;
            show_directory(app);
        } else if (ev == BSP_BTN_CLICK && btn == BSP_BTN_DOWN) {
            app->directory_sel = (app->directory_sel + 1) % (int)app->pack.meta.route_count;
            show_directory(app);
        } else if (ev == BSP_BTN_CLICK && btn == BSP_BTN_OK) {
            if (!air_app_route_installed(app, (uint8_t)app->directory_sel)) {
                set_notice(app, (app->directory_sel > 0 &&
                                 air_app_route_unlocked(app, (uint8_t)app->directory_sel))
                                    ? "请换装该路线包继续" : "该路线收录在对应路线包");
            } else {
                app->chapter_sel = 0;
                app->list_top = 0;
                show_chapters(app, app->directory_sel);
            }
        } else if (ev == BSP_BTN_LONG && btn == BSP_BTN_OK) {
            if (app->sub_return == AIR_APP_EXTRAS) show_extras(app);
            else enter_title(app);
        }
        break;
    case AIR_APP_CHAPTERS: {
        const air_route_t *r = air_route(&app->pack, (uint16_t)app->chapter_route);
        const int total = r ? (int)r->count : 0;
        if (total <= 0) { show_directory(app); break; }
        if (ev == BSP_BTN_CLICK && btn == BSP_BTN_UP) {
            app->chapter_sel = (app->chapter_sel + total - 1) % total;
            show_chapters(app, app->chapter_route);
        } else if (ev == BSP_BTN_CLICK && btn == BSP_BTN_DOWN) {
            app->chapter_sel = (app->chapter_sel + 1) % total;
            show_chapters(app, app->chapter_route);
        } else if (ev == BSP_BTN_CLICK && btn == BSP_BTN_OK) {
            const air_chapter_t *ch = air_chapter(&app->pack,
                (uint16_t)(r->first_chapter + app->chapter_sel));
            const bool installed = ch && ch->node != AIR_NONE16 && (ch->flags & 1u);
#if HAMIDASHI_PKG != 0
            const bool unlocked = air_route_policy_playable((uint8_t)HAMIDASHI_PKG,
                                                            (uint8_t)app->chapter_route,
                                                            air_app_route_installed(app, (uint8_t)app->chapter_route),
                                                            app->store.progress.unlocked_mask,
                                                            app->store.progress.clear_mask);
#else
            const bool unlocked = air_app_route_unlocked(app, (uint8_t)app->chapter_route);
#endif
            if (!installed) set_notice(app, "需切换对应路线包");
            else if (!unlocked) set_notice(app, "需先在共通线达成路线入口");
            else start_engine(app, ch->node, AIR_GAME_CHAPTER);
        } else if (ev == BSP_BTN_LONG && btn == BSP_BTN_OK) {
            show_directory(app);
        }
        break;
    }
    case AIR_APP_ABOUT:
        if ((ev == BSP_BTN_CLICK || ev == BSP_BTN_LONG) && btn == BSP_BTN_OK) {
            if (app->sub_return == AIR_APP_EXTRAS) show_extras(app);
            else enter_title(app);
        }
        break;
    case AIR_APP_ENDING:
        if ((ev == BSP_BTN_CLICK || ev == BSP_BTN_LONG) && btn == BSP_BTN_OK) {
            if (app->ending_return == AIR_APP_MEMORIES) show_memories(app);
            else enter_title(app);
        }
        break;
    case AIR_APP_HANDOFF:
        if ((ev == BSP_BTN_CLICK || ev == BSP_BTN_LONG) && btn == BSP_BTN_OK) {
            enter_title(app);
        }
        break;
    case AIR_APP_OP:
        if ((ev == BSP_BTN_CLICK || ev == BSP_BTN_LONG) && btn == BSP_BTN_OK) {
            op_finish(app, false);
        }
        break;
    case AIR_APP_CONFIRM:
        if (ev == BSP_BTN_CLICK && btn == BSP_BTN_UP) { app->confirm_sel = 0; show_confirm(app, app->confirm_action, app->confirm_return); }
        else if (ev == BSP_BTN_CLICK && btn == BSP_BTN_DOWN) { app->confirm_sel = 1; show_confirm(app, app->confirm_action, app->confirm_return); }
        else if (ev == BSP_BTN_CLICK && btn == BSP_BTN_OK) confirm_action(app);
        else if (ev == BSP_BTN_LONG && btn == BSP_BTN_OK) { app->confirm_sel = 1; confirm_action(app); }
        break;
    case AIR_APP_ERROR:
        if ((ev == BSP_BTN_CLICK || ev == BSP_BTN_LONG) && btn == BSP_BTN_OK) {
            enter_title(app);
        }
        break;
    default: break;
    }
}

void air_app_tick(air_app_t *app, uint32_t elapsed_ms)
{
    if (!app) return;
    app->idle_ms += elapsed_ms;
    if (app->page == AIR_APP_OP) {
        const air_op_t *op = air_op(&app->pack);
        if (app->op_active && op && op->count > 0) {
            app->op_elapsed_ms += elapsed_ms;
            const uint16_t idx = air_op_frame_at(&app->pack, app->op_elapsed_ms);
            if (app->op_raw) {
                if (idx != app->op_frame) {
                    if (!air_op_dma_advance(&app->op_dma, idx)) {
                        if (air_op_dma_fault(&app->op_dma)) {
                            ESP_LOGE(TAG, "OP DMA fault; falling back to LVGL");
                            op_abort_raw(app);
                            app->op_fallback = true;
                            air_ui_show_page(&app->ui, AIR_PAGE_CG);
                            air_ui_set_panel_hidden(&app->ui, true);
                            (void)air_image_op(&app->ui.canvas, &app->pack,
                                               (uint16_t)(op->first_image + idx));
                            app->op_frame = idx;
                            app->op_raw = false;
                            (void)bsp_lvgl_request_redraw();
                        } else {
                            ESP_LOGW(TAG, "OP frame %u decode failed; keeping previous frame",
                                     (unsigned)idx);
                        }
                    } else {
                        app->op_frame = idx;
                    }
                }
            } else if (idx != app->op_frame) {
                app->op_frame = idx;
                (void)air_image_op(&app->ui.canvas, &app->pack,
                                   (uint16_t)(op->first_image + idx));
            }
            if (app->op_elapsed_ms >= op->duration_ms) {
                op_finish(app, true);
            }
        }
        return;
    }
    if (app->notice_ms) {
        app->notice_ms = app->notice_ms > elapsed_ms ? app->notice_ms - elapsed_ms : 0;
        if (app->notice_ms == 0) air_ui_hide_notice(&app->ui);
    }
    app->battery_ms += elapsed_ms;
    if (app->battery_ms >= 5000) {
        app->battery_ms = 0;
        const int soc = bsp_battery_soc();
        if (soc >= 0) { app->battery = soc; air_ui_set_battery(&app->ui, soc); }
    }
    if (app->page == AIR_APP_GAME && app->engine_valid) {
        if (app->typing) {
            if (app->fast_forward || app->store.settings.text_speed == 0) {
                finish_typing(app);
            } else {
                const uint32_t interval = app->store.settings.text_speed == 1 ? 18u :
                                          app->store.settings.text_speed == 2 ? 35u : 60u;
                app->type_accum += elapsed_ms;
                while (app->typing && app->type_accum >= interval) {
                    app->type_accum -= interval;
                    reveal_one_char(app);
                }
            }
        }
        if (!app->typing) {
            if (app->fast_forward) {
                app->ff_accum += elapsed_ms;
                if (app->ff_accum >= 90) { app->ff_accum = 0; advance_game(app); }
            } else if (app->auto_mode) {
                app->auto_accum += elapsed_ms;
                const uint32_t delay = 900u + (uint32_t)strlen(app->page_text) * 35u;
                if (app->auto_accum >= delay) { app->auto_accum = 0; advance_game(app); }
            }
        }
        if (app->game_mode == AIR_GAME_NORMAL) {
            app->autosave_ms += elapsed_ms;
            if (app->autosave_ms >= 20000) { app->autosave_ms = 0; write_auto(app); }
        }
    }
}

uint32_t air_app_idle_ms(const air_app_t *app)
{
    return app ? app->idle_ms : 0;
}

void air_app_prepare_sleep(air_app_t *app)
{
    if (!app) return;
    if (app->op_raw) {
        op_abort_raw(app);
        app->op_active = false;
        air_audio_stop();
    }
}

void air_app_flush(air_app_t *app)
{
    if (!app) return;
    write_auto(app);
    save_progress(app);
    (void)air_store_save_settings(&app->store);
}

void air_app_show_sleeping(air_app_t *app)
{
    if (app) air_ui_set_notice(&app->ui, "休眠中");
}

bool air_app_pack_ok(const air_app_t *app)
{
    return app && app->pack_ok;
}

const air_pack_t *air_app_pack(const air_app_t *app)
{
    return app && app->pack_ok ? &app->pack : NULL;
}

static bool op_dma_begin(void *ctx)
{
    (void)ctx;
    return bsp_display_raw_claim() == ESP_OK;
}

static bool op_dma_decode(void *ctx, uint16_t image_index, uint16_t *canvas)
{
    air_app_t *app = (air_app_t *)ctx;
    air_canvas_t tmp = { .canvas = NULL, .pixels = canvas, .canvas_h = AIR_CANVAS_H };
    return air_image_op(&tmp, &app->pack, image_index);
}

static bool op_dma_submit(void *ctx, int y, int rows, const uint16_t *pixels)
{
    (void)ctx;
    return bsp_display_raw_submit_nowait(y, rows, pixels) == ESP_OK;
}

static bool op_dma_drain(void *ctx, unsigned transfers, uint32_t timeout_ms)
{
    (void)ctx;
    return bsp_display_raw_drain(transfers, timeout_ms) == ESP_OK;
}

static bool op_dma_release(void *ctx)
{
    (void)ctx;
    return bsp_display_raw_release() == ESP_OK;
}

static void op_abort_raw(air_app_t *app)
{
    if (!app->op_raw) return;
    if (!air_op_dma_end(&app->op_dma, 200)) {
        ESP_LOGE(TAG, "OP DMA drain/release failed; restarting to keep buffers alive");
        esp_restart();
    }
    air_ui_op_end(&app->ui);
    app->op_raw = false;
}

static void op_finish(air_app_t *app, bool natural)
{
    ESP_LOGI(TAG, "OP finished (%s)", natural ? "natural" : "skip");
    app->op_active = false;
    app->op_fallback = false;
    air_audio_stop();
    op_abort_raw(app);
    if (app->op_return == AIR_APP_GAME) {
        if (app->engine_valid) {
            air_engine_view_t view;
            if (air_engine_view(&app->engine, &app->pack, &view) == AIR_STEP_OP) {
                air_engine_advance(&app->engine, &app->pack);
            }
        }
        app->page = AIR_APP_GAME;
        refresh_game(app);
    } else if (app->op_return == AIR_APP_EXTRAS) {
        show_extras(app);
        if (app->pack.meta.audio_count > 0) {
            air_audio_play(&app->pack, AIR_AUDIO_TITLE, true, app->store.settings.volume);
        }
    } else {
        enter_title(app);
    }
    (void)bsp_lvgl_request_redraw();
    ESP_LOGI(TAG, "OP finish input_hwm=%u", (unsigned)uxTaskGetStackHighWaterMark(NULL));
}
