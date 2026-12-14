// main/air/air_app.c —— 《AIR》三键阅读器：标题、正文、选项、存读档、鉴赏。
#include "air_app.h"

#include "air_audio.h"
#include "air_route.h"
#include "air_text.h"
#include "bsp_battery.h"
#include "bsp_button.h"
#include "bsp_display.h"

#include "esp_log.h"
#include "esp_system.h"
#include "lvgl.h"

#include <stdio.h>
#include <string.h>

LV_FONT_DECLARE(air_cjk_16)

static const char *TAG = "air_app";

static bool op_dma_begin(void *ctx);
static bool op_dma_decode(void *ctx, uint16_t image_index, uint16_t *canvas);
static bool op_dma_submit(void *ctx, int y, int rows, const uint16_t *pixels);
static bool op_dma_drain(void *ctx, unsigned transfers, uint32_t timeout_ms);
static bool op_dma_release(void *ctx);
static void op_abort_raw(air_app_t *app);
static void op_finish(air_app_t *app, bool natural);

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
    app->notice_ms = 1800;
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

static uint32_t clear_now(const air_app_t *app)
{
    return app->progress.clear | (app->engine_valid ? app->engine.clear : 0u);
}

static void save_progress(air_app_t *app)
{
    app->store.progress = app->progress;
    (void)air_store_save_progress(&app->store);
}

static void build_save(air_app_t *app, air_save_t *save)
{
    memset(save, 0, sizeof(*save));
    save->engine = app->engine;
    save->progress_clear = app->progress.clear;
    save->endings = app->progress.endings;
    save->flags = MAITETSU_PART;
    const air_node_t *n = air_node(&app->pack, app->engine.node);
    save->chapter = n ? (uint16_t)(n->chapter + (MAITETSU_PART == 2 ? 16 : 1)) : 0;
    copy_utf8(save->chapter_name, sizeof(save->chapter_name), app->chapter);
    copy_utf8(save->preview, sizeof(save->preview), app->text);
}

static void write_auto(air_app_t *app)
{
    if (!app->engine_valid || !app->pack_ok) return;
    air_save_t save;
    build_save(app, &save);
    (void)air_store_write_auto(&app->store, &save);
}

static bool valid_save(const air_app_t *app, const air_save_t *save)
{
    if (!save || !app->pack_ok) return false;
    if (save->flags != MAITETSU_PART) return false;
    const uint16_t base = MAITETSU_PART == 2 ? 16 : 1;
    if (save->chapter < base || save->chapter >= base + app->pack.meta.chapter_count) return false;
    if (save->engine.node != save->chapter - base) return false;
    if (save->engine.node >= app->pack.meta.node_count) return false;
    const air_node_t *n = air_node(&app->pack, save->engine.node);
    if (!n || save->engine.frame > n->frame_count) return false;
    return true;
}

static void enter_title(air_app_t *app);
static void show_menu(air_app_t *app);
static void show_slots(air_app_t *app, bool save_mode);
static void show_gallery(air_app_t *app);
static void show_chapters(air_app_t *app);
static void show_routes(air_app_t *app);
static void show_settings(air_app_t *app);
static void show_history(air_app_t *app);
static void show_about(air_app_t *app);
static void show_ending(air_app_t *app, uint16_t ending_index);
static void show_op(air_app_t *app, air_app_page_t ret);

static void show_confirm(air_app_t *app, int action, air_app_page_t ret);
static void refresh_game(air_app_t *app);
static void show_choices(air_app_t *app);

static void enter_game_new(air_app_t *app, uint16_t node)
{
    op_abort_raw(app);
    app->engine_valid = false;
    app->op_triggered = false;
    app->last_valid = false;
    app->drawn_valid = false;
    app->typing = false;
    app->auto_mode = false;
    app->fast_forward = false;
    app->page = AIR_APP_GAME;
    air_engine_start(&app->engine, &app->pack, node, app->progress.clear);
    app->engine_valid = true;
    air_audio_stop();
    air_ui_show_page(&app->ui, AIR_PAGE_GAME);
    refresh_game(app);
}

static bool apply_save(air_app_t *app, const air_save_t *save)
{
    if (!valid_save(app, save)) return false;
    app->engine = save->engine;
    app->engine.error = 0;
    app->progress.clear = save->progress_clear;
    app->progress.endings = save->endings;
    app->engine_valid = true;
    app->op_triggered = true;
    app->last_valid = false;
    app->drawn_valid = false;
    app->typing = false;
    app->auto_mode = false;
    app->fast_forward = false;
    app->page = AIR_APP_GAME;
    air_audio_stop();
    air_ui_show_page(&app->ui, AIR_PAGE_GAME);
    refresh_game(app);
    return true;
}

static void continue_game(air_app_t *app)
{
    air_save_t save;
    if (!air_store_read_auto(&app->store, &save) || !apply_save(app, &save)) {
        set_notice(app, "没有可继续的自动档");
    }
}

static void title_action(air_app_t *app, int index)
{
    switch (index) {
    case 0: enter_game_new(app, 0); break;
    case 1: continue_game(app); break;
    case 2: app->sub_return = AIR_APP_TITLE; show_chapters(app); break;
    case 3: app->sub_return = AIR_APP_TITLE; show_gallery(app); break;
    case 4: show_op(app, AIR_APP_TITLE); break;
    case 5: app->sub_return = AIR_APP_TITLE; show_settings(app); break;
    case 6: app->sub_return = AIR_APP_TITLE; show_about(app); break;
    default: break;
    }
}

static void refresh_title_rows(air_app_t *app)
{
    static const char *labels[] = {
        "新的故事", "继续游戏", "章节选择", "CG 鉴赏", "OP 鉴赏", "设置", "关于",
    };
    for (int i = 0; i < 7; ++i) row(app, i, labels[i], NULL, NULL, false);
    char progress[40];
    const uint32_t c = clear_now(app);
#if MAITETSU_PART == 2
    snprintf(progress, sizeof(progress), "后日谈 %s", (c & AIR_CLEAR_HATSU) ? "全通" : (c & AIR_CLEAR_AIR) ? "第29章" : (c & AIR_CLEAR_SUMMER) ? "第17章" : "第16章");
#else
    snprintf(progress, sizeof(progress), "八六线 %s", (c & AIR_CLEAR_DREAM) ? "通关" : "进行中");
#endif
    if (app->title_sel > 6) app->title_sel = 6;
    air_ui_set_title_rows(&app->ui, app->rows, 7, app->title_sel, progress);
}

static void enter_title(air_app_t *app)
{
    op_abort_raw(app);
    app->page = AIR_APP_TITLE;
    app->engine_valid = false;
    app->typing = false;
    app->auto_mode = false;
    app->fast_forward = false;
    app->op_triggered = false;
    air_ui_show_page(&app->ui, AIR_PAGE_TITLE);
    const air_ui_images_t *ui = air_ui_images(&app->pack);
    const uint32_t c = clear_now(app);
#if MAITETSU_PART == 2
    const int stage = (c & AIR_CLEAR_HATSU) ? 4 : (c & AIR_CLEAR_AIR) ? 3 :
                      (c & AIR_CLEAR_SUMMER) ? 2 : (c & AIR_CLEAR_DREAM) ? 1 : 0;
#else
    const int stage = (c & AIR_CLEAR_DREAM) ? 1 : 0;
#endif
    if (ui && ui->title[stage] != AIR_NONE16) {
        (void)air_image_stage(&app->ui.canvas, &app->pack, ui->title[stage]);
    } else {
        air_image_clear(&app->ui.canvas);
    }
    refresh_title_rows(app);
    if (app->pack.meta.audio_count > 0) {
        air_audio_play(&app->pack, AIR_AUDIO_TITLE, true, app->store.settings.volume);
    }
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

static void show_ending(air_app_t *app, uint16_t ending_index)
{
    if (ending_index >= app->pack.meta.ending_count) {
        app->page = AIR_APP_ERROR;
        air_ui_show_page(&app->ui, AIR_PAGE_ERROR);
        air_ui_set_error(&app->ui, "结局索引无效");
        return;
    }
    const air_ending_t *e = air_ending(&app->pack, ending_index);
    char title[96], body[160];
    air_text_z(&app->pack, e->title_off, title, sizeof(title));
    air_text_z(&app->pack, e->body_off, body, sizeof(body));
    app->progress.clear |= app->engine.clear;
    if (ending_index < 16) app->progress.endings |= (uint16_t)(1u << ending_index);
    save_progress(app);
    app->page = AIR_APP_ENDING;
    air_ui_show_page(&app->ui, AIR_PAGE_ENDING);
    air_ui_set_ending(&app->ui, title, body);
    air_audio_stop();
}

static void refresh_game(air_app_t *app)
{
    op_abort_raw(app);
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
    if (step == AIR_STEP_CHOICE) { show_choices(app); return; }
    app->page = AIR_APP_GAME;
    air_ui_show_page(&app->ui, AIR_PAGE_GAME);
    air_engine_text(&app->pack, &app->engine, app->text, sizeof(app->text));
    air_engine_speaker(&app->pack, &app->engine, app->speaker, sizeof(app->speaker));
    air_engine_date(&app->pack, &app->engine, app->date, sizeof(app->date));
    const char *chapter = air_engine_chapter_title(&app->pack, &app->engine);
    if (app->date[0]) snprintf(app->chapter, sizeof(app->chapter), "%s · %s", chapter, app->date);
    else copy_utf8(app->chapter, sizeof(app->chapter), chapter);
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
    push_history(app);
    show_text_page(app);
    uint32_t clear = clear_now(app);
    if (clear != app->progress.clear) {
        app->progress.clear = clear;
        save_progress(app);
    }
    if ((view.flags & AIR_FRAME_OP) && !app->op_triggered) {
        app->op_triggered = true;
        show_op(app, AIR_APP_GAME);
    }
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
}static void show_menu(air_app_t *app)
{
    if (app->page == AIR_APP_GAME || app->page == AIR_APP_CHOICE) app->menu_return = app->page;
    app->page = AIR_APP_MENU;
    app->typing = false;
    app->auto_mode = false;
    app->fast_forward = false;
    air_ui_show_page(&app->ui, AIR_PAGE_MENU);
    static const char *labels[] = {
        "继续阅读", "存档", "读档", "历史回看", "CG 鉴赏", "设置", "返回标题",
    };
    for (int i = 0; i < 7; ++i) row(app, i, labels[i], NULL, NULL, false);
    if (app->menu_sel < 0) app->menu_sel = 0;
    if (app->menu_sel > 6) app->menu_sel = 6;
    air_ui_set_rows(&app->ui, AIR_LIST_COMPACT, "游戏菜单", NULL,
                    "长按 OK 返回阅读", app->rows, 7, app->menu_sel);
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
    case 1: app->sub_return = AIR_APP_MENU; show_slots(app, true); break;
    case 2: app->sub_return = AIR_APP_MENU; show_slots(app, false); break;
    case 3: app->sub_return = AIR_APP_MENU; show_history(app); break;
    case 4: app->sub_return = AIR_APP_MENU; show_gallery(app); break;
    case 5: app->sub_return = AIR_APP_MENU; show_settings(app); break;
    case 6: show_confirm(app, 2, AIR_APP_MENU); break;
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
    if (!ok || !apply_save(app, &save)) set_notice(app, "读档失败");
}static void settings_rows(air_app_t *app)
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
    if (app->settings_sel > 4) app->settings_sel = 4;
    air_ui_set_rows(&app->ui, AIR_LIST_COMPACT, "设置", NULL, "OK 切换 · 长按 OK 返回",
                    app->rows, 5, app->settings_sel);
}

static void show_settings(air_app_t *app)
{
    app->page = AIR_APP_SETTINGS;
    app->settings_sel = app->settings_sel < 0 ? 0 : app->settings_sel;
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
    if (total == 0) {
        row(app, 0, "还没有历史", NULL, "", false);
        air_ui_set_rows(&app->ui, AIR_LIST_HISTORY, "历史回看", NULL, "长按 OK 返回",
                        app->rows, 1, 0);
        return;
    }
    if (app->history_sel < 0) app->history_sel = 0;
    if (app->history_sel >= total) app->history_sel = total - 1;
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
}static void show_gallery(air_app_t *app)
{
    app->page = AIR_APP_GALLERY;
    air_ui_show_page(&app->ui, AIR_PAGE_LIST);
    const int total = (int)app->pack.meta.gallery_group_count;
    for (int i = 0; i < 7; ++i) {
        const int idx = app->list_top + i;
        if (idx >= total) break;
        const air_gallery_group_t *g = air_gallery_group(&app->pack, (uint16_t)idx);
        char label[48], meta[16], preview[32];
        air_text_z(&app->pack, g->label_off, label, sizeof(label));
        copy_utf8(meta, sizeof(meta), g->tab == 4 ? "背景" : "CG");
        snprintf(preview, sizeof(preview), "%u 张", (unsigned)g->count);
        row(app, i, label, meta, preview, false);
    }
    if (app->gallery_group < 0) app->gallery_group = 0;
    if (app->gallery_group >= total) app->gallery_group = total - 1;
    if (app->gallery_group < app->list_top) app->list_top = app->gallery_group;
    if (app->gallery_group >= app->list_top + 7) app->list_top = app->gallery_group - 6;
    air_ui_set_window(&app->ui, AIR_LIST_COMPACT, "CG 鉴赏", NULL, "OK 打开 · 长按 OK 返回",
                      app->rows, 7, app->list_top, total, app->gallery_group);
}

static void show_gallery_cg(air_app_t *app)
{
    const air_gallery_group_t *g = air_gallery_group(&app->pack, (uint16_t)app->gallery_group);
    if (!g || g->count == 0) { show_gallery(app); return; }
    if (app->gallery_variant < 0) app->gallery_variant = 0;
    if (app->gallery_variant >= g->count) app->gallery_variant = g->count - 1;
    const air_gallery_item_t *item = air_gallery_item(&app->pack,
        (uint16_t)(g->first_item + app->gallery_variant));
    if (!item) { show_gallery(app); return; }
    app->page = AIR_APP_GALLERY_CG;
    air_ui_show_page(&app->ui, AIR_PAGE_CG);
    (void)air_image_cg(&app->ui.canvas, &app->pack, item->image);
    char label[64], caption[96], hint[48];
    air_text_z(&app->pack, g->label_off, label, sizeof(label));
    snprintf(caption, sizeof(caption), "%s · 差分 %d/%u", label, app->gallery_variant + 1,
             (unsigned)g->count);
    copy_utf8(hint, sizeof(hint), "上/下 切换 · OK 返回");
    air_ui_set_cg(&app->ui, caption, hint);
    if (app->gallery_group < AIR_GALLERY_MAX * 8) {
        app->progress.cg_seen[app->gallery_group / 8] |= (uint8_t)(1u << (app->gallery_group % 8));
        save_progress(app);
    }
}

static void show_routes(air_app_t *app)
{
    app->page = AIR_APP_ROUTES;
    air_ui_show_page(&app->ui, AIR_PAGE_LIST);
    const int total = (int)app->pack.meta.route_count;
    const uint32_t c = clear_now(app);
    for (int i = 0; i < total && i < AIR_APP_ROWS; ++i) {
        const air_route_t *r = air_route(&app->pack, (uint16_t)i);
        char title[48], meta[32], preview[16];
        air_text_z(&app->pack, r ? r->title_off : 0, title, sizeof(title));
        const bool unlocked = air_route_unlocked(r, c);
        const char *req = "默认";
        if (r) {
            if (r->unlock_flag == 1) req = "Dream 通关";
            else if (r->unlock_flag == 2) req = "Summer 通关";
            else if (r->unlock_flag == 4) req = "Air 通关";
        }
        copy_utf8(meta, sizeof(meta), req);
        copy_utf8(preview, sizeof(preview), unlocked ? "已解锁" : "未解锁");
        row(app, i, title, meta, preview, !unlocked);
    }
    if (app->route_sel < 0) app->route_sel = 0;
    if (app->route_sel >= total) app->route_sel = total - 1;
    air_ui_set_rows(&app->ui, AIR_LIST_CARD, "新的故事", "选择路线",
                    "OK 开始 · 长按 OK 返回", app->rows, total, app->route_sel);
}

static void show_chapters(air_app_t *app)
{
    app->page = AIR_APP_CHAPTERS;
    air_ui_show_page(&app->ui, AIR_PAGE_LIST);
    const int total = (int)app->pack.meta.chapter_count;
    const uint32_t c = clear_now(app);
    for (int i = 0; i < 7; ++i) {
        const int idx = app->list_top + i;
        if (idx >= total) break;
        const air_chapter_t *ch = air_chapter(&app->pack, (uint16_t)idx);
        const air_route_t *r = air_route(&app->pack, ch->route);
        char title[64], route[32], preview[32];
        air_text_z(&app->pack, ch->title_off, title, sizeof(title));
        air_text_z(&app->pack, r ? r->title_off : ch->title_off, route, sizeof(route));
        const bool locked = r && r->unlock_flag && (c & r->unlock_flag) != r->unlock_flag;
        copy_utf8(preview, sizeof(preview), locked ? "未解锁" : "已解锁");
        row(app, i, title, route, preview, locked);
    }
    if (app->chapter_sel < 0) app->chapter_sel = 0;
    if (app->chapter_sel >= total) app->chapter_sel = total - 1;
    if (app->chapter_sel < app->list_top) app->list_top = app->chapter_sel;
    if (app->chapter_sel >= app->list_top + 7) app->list_top = app->chapter_sel - 6;
    air_ui_set_window(&app->ui, AIR_LIST_COMPACT, "章节选择", NULL, "OK 进入 · 长按 OK 返回",
                      app->rows, 7, app->list_top, total, app->chapter_sel);
}static void show_about(air_app_t *app)
{
    app->page = AIR_APP_ABOUT;
    air_ui_show_page(&app->ui, AIR_PAGE_LIST);
    row(app, 0, "《爱上火车 Last Run!!》八六线", "AI Passport", "", false);
    row(app, 1, "操作", "三键", "OK/UP 推进 · OK 长按菜单", false);
    row(app, 2, "存档", "NVS", "3 个手动档 + 自动档", false);
    row(app, 3, "来源", "xuanyide01/maitetsu86-rw5", "1a015a22 · 非官方移植", false);
    row(app, 4, "边界", "候选", "OP 2fps 192x108", false);
    air_ui_set_rows(&app->ui, AIR_LIST_COMPACT, "关于", NULL, "长按 OK 返回",
                    app->rows, 5, 0);
}

static void show_op(air_app_t *app, air_app_page_t ret)
{
    op_abort_raw(app);
    air_audio_stop();
    app->op_return = ret;
    app->page = AIR_APP_OP;
    const air_op_t *op = air_op(&app->pack);
    bool raw = false;
    if (op && op->count > 0) {
        app->op_active = true;
        app->op_elapsed_ms = 0;
        app->op_frame = 0;
        air_ui_op_begin(&app->ui);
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
        } else {
            if (air_op_dma_fault(&app->op_dma)) {
                ESP_LOGE(TAG, "OP raw setup failed after claim; restarting");
                esp_restart();
            }
            ESP_LOGW(TAG, "OP raw setup failed; using LVGL OP path");
            air_ui_op_end(&app->ui);
            app->op_raw = false;
        }
    }
    if (!raw) {
        air_ui_show_page(&app->ui, AIR_PAGE_CG);
        if (op && op->count > 0) {
            (void)air_image_op(&app->ui.canvas, &app->pack, (uint16_t)op->first_image);
            air_ui_set_cg(&app->ui, "OP · 爱上火车", "2 fps · 192x108 · OK 跳过");
        } else {
            app->op_active = false;
            const air_ui_images_t *ui = air_ui_images(&app->pack);
            uint16_t image = ui ? ui->op : AIR_NONE16;
            if (image == AIR_NONE16 && ui) image = ui->title[0];
            if (image != AIR_NONE16) (void)air_image_op(&app->ui.canvas, &app->pack, image);
            else air_image_clear(&app->ui.canvas);
            air_ui_set_cg(&app->ui, "OP · 爱上火车", "OK 返回");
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
        ESP_LOGE(TAG, "资源包打开失败: %s", err ? err : "?");
        return false;
    }
    (void)air_store_init(&app->store);
    if (!air_ui_create(&app->ui, app->pixels, &air_cjk_16)) {
        ESP_LOGE(TAG, "LVGL 界面创建失败");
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
    app->route_sel = 0;
    app->confirm_sel = 0;
    app->list_sel = 0;
    app->list_top = 0;
    app->battery = -1;
    air_ui_set_battery(&app->ui, app->battery);
    enter_title(app);
    return true;
}void air_app_key(air_app_t *app, const air_key_t *key)
{
    if (!app || !key) return;
    app->idle_ms = 0;
    clear_notice(app);
    const uint8_t btn = key->btn;
    const uint8_t ev = key->ev;

    switch (app->page) {
    case AIR_APP_TITLE:
        if (ev == BSP_BTN_CLICK && btn == BSP_BTN_UP) {
            app->title_sel = (app->title_sel + 6) % 7;
            refresh_title_rows(app);
        } else if (ev == BSP_BTN_CLICK && btn == BSP_BTN_DOWN) {
            app->title_sel = (app->title_sel + 1) % 7;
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
        } else if (ev == BSP_BTN_RELEASE && btn == BSP_BTN_UP) {
            app->fast_forward = false;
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
            app->menu_sel = (app->menu_sel + 6) % 7; show_menu(app);
        } else if (ev == BSP_BTN_CLICK && btn == BSP_BTN_DOWN) {
            app->menu_sel = (app->menu_sel + 1) % 7; show_menu(app);
        } else if (ev == BSP_BTN_CLICK && btn == BSP_BTN_OK) {
            menu_action(app, app->menu_sel);
        } else if (ev == BSP_BTN_LONG && btn == BSP_BTN_OK) {
            menu_action(app, 0);
        }
        break;    case AIR_APP_SLOTS_SAVE:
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
            else enter_title(app);
        }
        break;
    }
    case AIR_APP_SETTINGS:
        if (ev == BSP_BTN_CLICK && btn == BSP_BTN_UP) {
            app->settings_sel = (app->settings_sel + 4) % 5; settings_rows(app);
        } else if (ev == BSP_BTN_CLICK && btn == BSP_BTN_DOWN) {
            app->settings_sel = (app->settings_sel + 1) % 5; settings_rows(app);
        } else if (ev == BSP_BTN_CLICK && btn == BSP_BTN_OK) {
            settings_change(app, app->settings_sel);
        } else if (ev == BSP_BTN_LONG && btn == BSP_BTN_OK) {
            if (app->sub_return == AIR_APP_MENU) show_menu(app); else enter_title(app);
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
        break;    case AIR_APP_GALLERY:
        if (ev == BSP_BTN_CLICK && btn == BSP_BTN_UP) {
            app->gallery_group = (app->gallery_group + (int)app->pack.meta.gallery_group_count - 1) %
                                 (int)app->pack.meta.gallery_group_count;
            show_gallery(app);
        } else if (ev == BSP_BTN_CLICK && btn == BSP_BTN_DOWN) {
            app->gallery_group = (app->gallery_group + 1) % (int)app->pack.meta.gallery_group_count;
            show_gallery(app);
        } else if (ev == BSP_BTN_CLICK && btn == BSP_BTN_OK) {
            app->gallery_variant = 0; show_gallery_cg(app);
        } else if (ev == BSP_BTN_LONG && btn == BSP_BTN_OK) {
            if (app->sub_return == AIR_APP_MENU) show_menu(app); else enter_title(app);
        }
        break;
    case AIR_APP_GALLERY_CG:
        if (ev == BSP_BTN_CLICK && btn == BSP_BTN_UP) { app->gallery_variant--; show_gallery_cg(app); }
        else if (ev == BSP_BTN_CLICK && btn == BSP_BTN_DOWN) { app->gallery_variant++; show_gallery_cg(app); }
        else if ((ev == BSP_BTN_CLICK || ev == BSP_BTN_LONG) && btn == BSP_BTN_OK) show_gallery(app);
        break;
    case AIR_APP_CHAPTERS:
        if (ev == BSP_BTN_CLICK && btn == BSP_BTN_UP) {
            app->chapter_sel = (app->chapter_sel + (int)app->pack.meta.chapter_count - 1) %
                               (int)app->pack.meta.chapter_count;
            show_chapters(app);
        } else if (ev == BSP_BTN_CLICK && btn == BSP_BTN_DOWN) {
            app->chapter_sel = (app->chapter_sel + 1) % (int)app->pack.meta.chapter_count;
            show_chapters(app);
        } else if (ev == BSP_BTN_CLICK && btn == BSP_BTN_OK) {
            const air_chapter_t *ch = air_chapter(&app->pack, (uint16_t)app->chapter_sel);
            if (ch) enter_game_new(app, ch->node);
        } else if (ev == BSP_BTN_LONG && btn == BSP_BTN_OK) {
            if (app->sub_return == AIR_APP_MENU) show_menu(app); else enter_title(app);
        }
        break;
    case AIR_APP_ROUTES: {
        const int total = (int)app->pack.meta.route_count;
        if (ev == BSP_BTN_CLICK && btn == BSP_BTN_UP) {
            app->route_sel = (app->route_sel + total - 1) % total;
            show_routes(app);
        } else if (ev == BSP_BTN_CLICK && btn == BSP_BTN_DOWN) {
            app->route_sel = (app->route_sel + 1) % total;
            show_routes(app);
        } else if (ev == BSP_BTN_CLICK && btn == BSP_BTN_OK) {
            const air_route_t *r = air_route(&app->pack, (uint16_t)app->route_sel);
            if (!air_route_unlocked(r, clear_now(app))) {
                set_notice(app, "该路线尚未解锁");
            } else if (r) {
                enter_game_new(app, r->entry_node);
            }
        } else if (ev == BSP_BTN_LONG && btn == BSP_BTN_OK) {
            enter_title(app);
        }
        break;
    }
    case AIR_APP_ABOUT:
        if ((ev == BSP_BTN_CLICK || ev == BSP_BTN_LONG) && btn == BSP_BTN_OK) enter_title(app);
        break;
    case AIR_APP_ENDING:
        if ((ev == BSP_BTN_CLICK || ev == BSP_BTN_LONG) && btn == BSP_BTN_OK) enter_title(app);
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
        if ((ev == BSP_BTN_CLICK || ev == BSP_BTN_LONG) && btn == BSP_BTN_OK) enter_title(app);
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
                            air_ui_show_page(&app->ui, AIR_PAGE_CG);
                            air_ui_set_panel_hidden(&app->ui, true);
                            air_ui_set_cg(&app->ui, "OP · 爱上火车", "2 fps · 192x108 · OK 跳过");
                            (void)air_image_op(&app->ui.canvas, &app->pack,
                                               (uint16_t)(op->first_image + idx));
                            app->op_frame = idx;
                            app->op_raw = false;
                            (void)bsp_lvgl_redraw_all(500);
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
        app->autosave_ms += elapsed_ms;
        if (app->autosave_ms >= 20000) { app->autosave_ms = 0; write_auto(app); }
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
    air_audio_stop();
    op_abort_raw(app);
    if (app->op_return == AIR_APP_GAME) {
        app->page = AIR_APP_GAME;
        refresh_game(app);
    } else {
        enter_title(app);
    }
    (void)bsp_lvgl_redraw_all(500);
}
