// main/air/air_app.c -- Kanon three-button reader application (P0+P1).
#include "air_app.h"
#include "air_audio.h"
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
#ifndef AIR_IMAGE_HOST
#include "esp_timer.h"
#endif

LV_FONT_DECLARE(air_cjk_16)
LV_FONT_DECLARE(air_cjk_20)
static const char *TAG = "kanon_app";
#ifndef AIR_IMAGE_HOST
static uint32_t s_op_max_decode_ms;
static uint32_t s_op_max_tick_ms;
static uint32_t s_op_ticks;
#endif
#define TITLE_ROW_COUNT 6
#define MENU_ROW_COUNT 6
#define EXTRAS_ROW_COUNT 7
#define SETTINGS_ROW_COUNT 5
#define CHAPTERS_VISIBLE 7
#define GALLERY_VISIBLE 7
#define RECALL_VISIBLE 7
#define SLOTS_VISIBLE 3
#define AUTO_CORRUPT_BIT 30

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
static void show_recall(air_app_t *app);
static void show_music(air_app_t *app);
static void show_transition(air_app_t *app);
static void show_directory(air_app_t *app);
static void show_chapters(air_app_t *app, int route);
static void show_settings(air_app_t *app);
static void show_history(air_app_t *app);
static void show_about(air_app_t *app);
static void show_ending(air_app_t *app, uint16_t ending_index);
static void show_op(air_app_t *app, air_app_page_t ret);
static void show_confirm(air_app_t *app, int action, air_app_page_t ret);
static void refresh_game(air_app_t *app, bool keep_page);
static void show_choices(air_app_t *app);
static void show_text_page(air_app_t *app);

static void copy_utf8(char *dst, size_t cap, const char *src)
{
    if (!dst || cap == 0) return;
    if (!src) { dst[0] = 0; return; }
    size_t n = strlen(src);
    if (n >= cap) { n = cap - 1; while (n > 0 && ((unsigned char)src[n] & 0xC0u) == 0x80u) n--; }
    memcpy(dst, src, n); dst[n] = 0;
}
static void set_notice(air_app_t *app, const char *text)
{
    copy_utf8(app->notice, sizeof(app->notice), text);
    app->notice_ms = 1900; air_ui_set_notice(&app->ui, app->notice);
}
static void clear_notice(air_app_t *app) { app->notice_ms = 0; air_ui_hide_notice(&app->ui); }
static air_ui_row_t *row(air_app_t *app, int i, const char *text, const char *meta, const char *preview, bool disabled)
{
    if (i < 0 || i >= AIR_APP_ROWS) return NULL;
    copy_utf8(app->row_text[i], sizeof(app->row_text[i]), text);
    copy_utf8(app->row_meta[i], sizeof(app->row_meta[i]), meta);
    copy_utf8(app->row_preview[i], sizeof(app->row_preview[i]), preview);
    app->rows[i].text = app->row_text[i]; app->rows[i].meta = app->row_meta[i];
    app->rows[i].preview = app->row_preview[i]; app->rows[i].disabled = disabled;
    return &app->rows[i];
}
static const air_layout_t *layout_now(const air_app_t *app) { return app->store.settings.large_font ? &AIR_LAYOUT_20 : &AIR_LAYOUT_16; }
static int flag_index(const air_app_t *app, const char *name) { return air_flag_find(&app->pack, name); }
static int32_t progress_flag(const air_app_t *app, const char *name)
{
    const int idx = flag_index(app, name);
    return (idx >= 0 && idx < (int)AIR_FLAG_MAX) ? app->store.progress.globals[idx] : 0;
}
static void play_title_bgm(air_app_t *app)
{
    app->music_playing = false;
    if (app->pack.meta.audio_count > 0) air_audio_play(&app->pack, AIR_AUDIO_TITLE, true, app->store.settings.volume);
}

#define GALLERY_GROUP_COUNT 152
static uint16_t group_global_of(const air_pack_t *pack, int tab_index, int local_group)
{
    const air_gallery_tab_t *tab = air_gallery_tab(pack, (uint16_t)tab_index);
    if (!tab || local_group < 0 || local_group >= (int)tab->count) return AIR_NONE16;
    return (uint16_t)(tab->first_group + local_group);
}
static int find_group_global_for_image(const air_pack_t *pack, uint16_t image)
{
    const int tabs = (int)pack->meta.gallery_tab_count;
    for (int t = 0; t < tabs; ++t) {
        const air_gallery_tab_t *tab = air_gallery_tab(pack, (uint16_t)t);
        if (!tab) continue;
        for (int g = 0; g < (int)tab->count; ++g) {
            const air_gallery_group_t *grp = air_gallery_group(pack, (uint16_t)(tab->first_group + g));
            if (!grp) continue;
            for (int i = 0; i < (int)grp->count; ++i) {
                const air_gallery_item_t *it = air_gallery_item(pack, (uint16_t)(grp->first_item + i));
                if (it && it->image == image) return (int)(tab->first_group + g);
            }
        }
    }
    return -1;
}
static bool group_viewed(const air_progress_t *p, uint16_t group)
{
    if (!p || group >= AIR_CG_WORDS * 32u) return false;
    return (p->cg_viewed[group >> 5] >> (group & 31u)) & 1u;
}
static void mark_group_viewed(air_app_t *app, uint16_t group)
{
    if (!app || group == AIR_NONE16 || group >= AIR_CG_WORDS * 32u) return;
    uint32_t *w = &app->store.progress.cg_viewed[group >> 5];
    const uint32_t bit = 1u << (group & 31u);
    if (!(*w & bit)) { *w |= bit; app->progress_dirty = true; }
}
static const char *tab_clear_flag(int tab)
{
    switch (tab) {
    case 0: return "ayuClear";
    case 1: return "nayukiClear";
    case 2: return "makotoClear";
    case 3: return "maiClear";
    case 4: return "shioriClear";
    default: return NULL;
    }
}
static bool tab_clear_done(const air_app_t *app, int tab)
{
    const char *flag = tab_clear_flag(tab);
    if (!flag) return false;
    if (progress_flag(app, flag)) return true;
    if (tab == 3 && progress_flag(app, "sayuriClear")) return true;
    return false;
}
static bool gallery_group_unlocked(const air_app_t *app, int tab_index, int local_group)
{
    const int gi = (int)group_global_of(&app->pack, tab_index, local_group);
    if (gi < 0) return false;
    if (group_viewed(&app->store.progress, (uint16_t)gi)) return true;
    const int tabs = (int)app->pack.meta.gallery_tab_count;
    if (tabs >= 7 && tab_index == 6) return app->store.progress.ending_mask != 0;
    if (tabs >= 5 && tab_index >= 0 && tab_index < 5) return tab_clear_done(app, tab_index);
    return false;
}
static bool sync_progress_from_engine(air_app_t *app)
{
    if (!app->engine_valid || app->game_mode != AIR_GAME_NORMAL || app->engine.chapter_mode) return false;
    bool changed = false;
    for (uint16_t i = 0; i < app->pack.meta.flag_count && i < AIR_FLAG_MAX; ++i) {
        if (!air_flag_is_global(&app->pack, i)) continue;
        if (app->store.progress.globals[i] != app->engine.flags[i]) {
            app->store.progress.globals[i] = app->engine.flags[i]; changed = true;
        }
    }
    if (changed) app->progress_dirty = true;
    return changed;
}
static void save_progress(air_app_t *app)
{
    if (app->game_mode != AIR_GAME_NORMAL || (app->engine_valid && app->engine.chapter_mode)) return;
    (void)sync_progress_from_engine(app);
    (void)air_store_save_progress(&app->store);
    app->progress_dirty = false;
}
static void build_save(air_app_t *app, air_save_t *save)
{
    memset(save, 0, sizeof(*save));
    save->pkg = 0; save->engine = app->engine;
    const air_node_t *n = air_node(&app->pack, app->engine.node);
    save->chapter = n ? n->chapter : AIR_NONE16;
    copy_utf8(save->chapter_name, sizeof(save->chapter_name), app->chapter);
    copy_utf8(save->preview, sizeof(save->preview), app->text);
}
static void write_auto(air_app_t *app)
{
    if (!app->engine_valid || !app->pack_ok) return;
    if (app->game_mode != AIR_GAME_NORMAL || app->engine.chapter_mode) return;
    air_save_t save; build_save(app, &save); (void)air_store_write_auto(&app->store, &save);
}
static bool valid_save(const air_app_t *app, const air_save_t *save)
{
    if (!save || !app->pack_ok) return false;
    if (save->pkg != 0 || save->engine.chapter_mode) return false;
    if (save->engine.node >= app->pack.meta.node_count) return false;
    const air_node_t *n = air_node(&app->pack, save->engine.node);
    if (!n || save->engine.frame > n->frame_count) return false;
    return true;
}
static void push_history(air_app_t *app)
{
    if (app->last_valid && app->last_node == app->engine.node && app->last_frame == app->engine.frame) return;
    app->last_node = app->engine.node; app->last_frame = app->engine.frame; app->last_valid = true;
    const int idx = app->history_head;
    copy_utf8(app->history_speaker[idx], sizeof(app->history_speaker[idx]), app->speaker);
    copy_utf8(app->history_text[idx], sizeof(app->history_text[idx]), app->text);
    app->history_head = (app->history_head + 1) % AIR_HISTORY_LINES;
    if (app->history_count < AIR_HISTORY_LINES) app->history_count++;
}
static void show_text_page(air_app_t *app)
{
    uint32_t start = 0, end = 0;
    if (!air_text_page_text(app->text, layout_now(app), app->page_index, &start, &end, app->page_text, sizeof(app->page_text)))
        copy_utf8(app->page_text, sizeof(app->page_text), "");
    app->typing = app->store.settings.text_speed != 0 && app->page_text[0] != 0;
    app->typing_pos = 0; app->type_accum = 0;
    air_ui_set_game(&app->ui, app->speaker, app->typing ? "" : app->page_text, app->page_index + 1, app->page_count);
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
    app->typing = false; air_ui_set_text(&app->ui, app->page_text);
}
static void op_abort_raw(air_app_t *app);
static void start_engine_full(air_app_t *app, uint16_t node, uint16_t frame, air_game_mode_t mode,
                              uint16_t init_delta, bool recall)
{
    op_abort_raw(app);
    app->engine_valid = false; app->drawn_valid = false; app->typing = false;
    app->auto_mode = false; app->fast_forward = false; app->last_valid = false;
    app->history_count = 0; app->history_head = 0; app->autosave_ms = 0;
    app->game_mode = mode; app->page = AIR_APP_GAME; app->in_recall = recall;
    const bool chapter_mode = (mode == AIR_GAME_CHAPTER);
    air_engine_start_full(&app->engine, &app->pack, node, frame, app->store.progress.globals,
                          chapter_mode, init_delta);
    app->engine_valid = true;
    air_audio_stop();
    air_ui_show_page(&app->ui, AIR_PAGE_GAME);
    refresh_game(app, false);
}
static void start_engine(air_app_t *app, uint16_t node, air_game_mode_t mode)
{
    start_engine_full(app, node, 0, mode, AIR_NONE16, false);
}
static void enter_title(air_app_t *app)
{
    op_abort_raw(app);
    air_audio_stop();
    app->page = AIR_APP_TITLE; app->engine_valid = false; app->game_mode = AIR_GAME_NORMAL;
    app->typing = false; app->auto_mode = false; app->fast_forward = false; app->op_active = false;
    app->in_recall = false; app->gallery_from_recall = false;
    app->sub_return = AIR_APP_TITLE;
    air_ui_show_page(&app->ui, AIR_PAGE_TITLE);
    const air_ui_images_t *ui = air_ui_images(&app->pack);
    if (ui && ui->title[0] != AIR_NONE16) (void)air_image_stage(&app->ui.canvas, &app->pack, ui->title[0]);
    else air_image_clear(&app->ui.canvas);
    app->title_sel = 0;
    air_ui_set_font_scale(&app->ui, app->store.settings.large_font != 0);
    air_ui_set_panel_opacity(&app->ui, app->store.settings.panel_opacity);
    refresh_title_rows(app);
    play_title_bgm(app);
}
static void show_start(air_app_t *app)
{
    app->page = AIR_APP_START; app->in_recall = false;
    app->sub_return = AIR_APP_START;
    air_ui_show_page(&app->ui, AIR_PAGE_START);
    {
        const air_ui_images_t *ui = air_ui_images(&app->pack);
        if (ui && ui->logo != AIR_NONE16) (void)air_image_start_logo(&app->ui.canvas, &app->pack, ui->logo);
        else air_image_clear(&app->ui.canvas);
    }
    static const char *labels[TITLE_ROW_COUNT] = { "", "", "", "", "", "" };
    for (int i = 0; i < TITLE_ROW_COUNT; ++i) row(app, i, labels[i], NULL, NULL, true);
    air_ui_set_title_rows(&app->ui, app->rows, 0, 0, "按 OK 开始");
}
static void apply_save(air_app_t *app, const air_save_t *save)
{
    if (!valid_save(app, save)) return;
    op_abort_raw(app);
    app->engine = save->engine; app->engine.error = 0; app->engine_valid = true;
    app->game_mode = AIR_GAME_NORMAL; app->in_recall = false; app->drawn_valid = false; app->typing = false;
    app->auto_mode = false; app->fast_forward = false; app->last_valid = false;
    app->history_count = 0; app->history_head = 0; app->autosave_ms = 0;
    app->page = AIR_APP_GAME; air_audio_stop();
    air_ui_show_page(&app->ui, AIR_PAGE_GAME);
    (void)sync_progress_from_engine(app);
    refresh_game(app, false);
}
static void start_new_game(air_app_t *app)
{
    start_engine(app, (uint16_t)app->pack.meta.initial_node, AIR_GAME_NORMAL);
}
static void continue_game(air_app_t *app)
{
    air_save_t save;
    if (air_store_read_auto(&app->store, &save) && valid_save(app, &save)) { apply_save(app, &save); return; }
    if (app->store.corrupt_mask & (1u << AUTO_CORRUPT_BIT)) set_notice(app, "自动档损坏，已忽略");
    else set_notice(app, "没有可继续的自动档");
}
static void refresh_title_rows(air_app_t *app)
{
    static const char *labels[TITLE_ROW_COUNT] = { "开始故事", "继续阅读", "章节选择", "CG 与特典", "设置", "关于" };
    char auto_meta[32] = "";
    if (air_store_auto_exists(&app->store)) copy_utf8(auto_meta, sizeof(auto_meta), "有自动档");
    for (int i = 0; i < TITLE_ROW_COUNT; ++i) row(app, i, labels[i], i == 1 ? auto_meta : NULL, NULL, false);
    char progress[64];
    int endings = 0;
    for (int i = 0; i < 11; ++i) if (app->store.progress.ending_mask & (1u << i)) endings++;
    snprintf(progress, sizeof(progress), "结局 %d/11 · 全 1349 节点", endings);
    if (app->title_sel < 0) app->title_sel = 0;
    if (app->title_sel >= TITLE_ROW_COUNT) app->title_sel = TITLE_ROW_COUNT - 1;
    air_ui_set_title_rows(&app->ui, app->rows, TITLE_ROW_COUNT, app->title_sel, progress);
}
static void title_action(air_app_t *app, int index)
{
    switch (index) {
    case 0: start_new_game(app); break;
    case 1: continue_game(app); break;
    case 2: app->sub_return = AIR_APP_TITLE; app->directory_sel = 0; app->list_top = 0; show_directory(app); break;
    case 3: app->sub_return = AIR_APP_TITLE; app->list_sel = 0; show_extras(app); break;
    case 4: app->sub_return = AIR_APP_TITLE; app->settings_return = AIR_APP_TITLE; show_settings(app); break;
    case 5: app->sub_return = AIR_APP_TITLE; show_about(app); break;
    default: break;
    }
}

static void show_ending(air_app_t *app, uint16_t ending_index)
{
    char title[96] = "阅读完毕", body[192] = "";
    const bool chapter = (app->game_mode == AIR_GAME_CHAPTER) || app->engine.chapter_mode;
    if (ending_index != AIR_NONE16 && ending_index < app->pack.meta.ending_count) {
        const air_ending_t *e = air_ending(&app->pack, ending_index);
        if (e) {
            air_text_z(&app->pack, e->title_off, title, sizeof(title));
            air_text_z(&app->pack, e->body_off, body, sizeof(body));
            if (!chapter) {
                if (ending_index < 16) app->store.progress.ending_mask |= (uint16_t)(1u << ending_index);
                (void)sync_progress_from_engine(app);
                app->progress_dirty = false;
                (void)air_store_save_progress(&app->store);
            }
        }
    } else {
        copy_utf8(body, sizeof(body), app->chapter);
    }
    if (chapter) {
        char tmp[256];
        snprintf(tmp, sizeof(tmp), "【试读】%s", body[0] ? body : "不记录结局、CG 与进度");
        copy_utf8(body, sizeof(body), tmp);
    }
    app->ending_return = chapter ? (app->in_recall ? AIR_APP_RECALL : AIR_APP_CHAPTERS) : AIR_APP_TITLE;
    app->page = AIR_APP_ENDING; app->fast_forward = false; app->auto_mode = false;
    air_ui_show_page(&app->ui, AIR_PAGE_ENDING);
    air_ui_set_ending(&app->ui, title, body);
    air_audio_stop();
}

static void show_choices(air_app_t *app)
{
    air_engine_view_t view;
    if (air_engine_view(&app->engine, &app->pack, &view) != AIR_STEP_CHOICE) {
        app->page = AIR_APP_ERROR; air_ui_show_page(&app->ui, AIR_PAGE_ERROR);
        air_ui_set_error(&app->ui, "选项状态无效"); return;
    }
    if (view.visible == 0) {
        app->page = AIR_APP_ERROR; air_ui_show_page(&app->ui, AIR_PAGE_ERROR);
        air_ui_set_error(&app->ui, "没有可用选项"); return;
    }
    app->page = AIR_APP_CHOICE; app->fast_forward = false; app->auto_mode = false;
    air_ui_show_page(&app->ui, AIR_PAGE_CHOICE);
    char buf[160];
    for (int i = 0; i < view.visible && i < AIR_APP_ROWS; ++i) {
        const air_choice_t *c = air_choice(&app->pack, view.visible_index[i]);
        buf[0] = 0;
        if (c) air_text_z(&app->pack, c->text_off, buf, sizeof(buf));
        row(app, i, buf, NULL, NULL, false);
    }
    if (app->list_sel < 0) app->list_sel = 0;
    if (app->list_sel >= view.visible) app->list_sel = view.visible - 1;
    air_ui_set_choice_rows(&app->ui, app->rows, view.visible, app->list_sel);
}

static void refresh_game(air_app_t *app, bool keep_page)
{
    if (!app->engine_valid) return;
    air_engine_view_t view;
    const air_step_t step = air_engine_view(&app->engine, &app->pack, &view);
    if (step == AIR_STEP_ERROR) {
        app->page = AIR_APP_ERROR; air_ui_show_page(&app->ui, AIR_PAGE_ERROR);
        char msg[160];
        snprintf(msg, sizeof(msg), "剧情连接失败\n节点 %s", air_engine_node_id(&app->pack, &app->engine));
        air_ui_set_error(&app->ui, msg); return;
    }
    if (step == AIR_STEP_END) { show_ending(app, view.ending); return; }
    if (step == AIR_STEP_CHOICE) { show_choices(app); return; }
    if (step == AIR_STEP_OP) { show_op(app, AIR_APP_GAME); return; }
    app->page = AIR_APP_GAME; air_ui_show_page(&app->ui, AIR_PAGE_GAME);
    air_engine_text(&app->pack, &app->engine, app->text, sizeof(app->text));
    air_engine_speaker(&app->pack, &app->engine, app->speaker, sizeof(app->speaker));
    copy_utf8(app->chapter, sizeof(app->chapter), air_engine_chapter_title(&app->pack, &app->engine));
    {
        char date[40];
        air_engine_date(&app->pack, &app->engine, date, sizeof(date));
        air_ui_set_chapter(&app->ui, date);
    }
    if (!app->drawn_valid || app->drawn_bg != view.vis_bg || app->drawn_sprite != view.vis_sprite) {
        if (!air_image_scene_vis(&app->ui.canvas, &app->pack, view.vis_bg, view.vis_sprite)) set_notice(app, "画面解码失败");
        app->drawn_bg = view.vis_bg; app->drawn_sprite = view.vis_sprite; app->drawn_valid = true;
    }
    if (app->game_mode == AIR_GAME_NORMAL && !app->engine.chapter_mode) {
        const int gi = find_group_global_for_image(&app->pack, view.vis_bg);
        if (gi >= 0) mark_group_viewed(app, (uint16_t)gi);
    }
    app->page_count = air_text_pages(app->text, layout_now(app), app->page_offsets, AIR_MAX_PAGES + 1);
    if (app->page_count < 1) app->page_count = 1;
    if (!keep_page) app->page_index = 0;
    if (app->page_index >= app->page_count) app->page_index = app->page_count - 1;
    if (app->page_index < 0) app->page_index = 0;
    push_history(app);
    show_text_page(app);
}

static void advance_game(air_app_t *app, bool from_user)
{
    if (app->page != AIR_APP_GAME || !app->engine_valid) return;
    if (from_user) {
        if (app->auto_mode) { app->auto_mode = false; air_ui_set_auto(&app->ui, false, app->fast_forward); }
        if (app->fast_forward) { app->fast_forward = false; air_ui_set_auto(&app->ui, app->auto_mode, false); }
        app->typing = false;
    }
    if (app->page_index + 1 < app->page_count) {
        app->page_index++; show_text_page(app); return;
    }
    // 1B-lite：未采用章回入口只读该节点的 33 帧，读完即结束试读返回章节列表。
    if (app->game_mode == AIR_GAME_CHAPTER && !app->in_recall &&
        strcmp(air_engine_node_id(&app->pack, &app->engine), "seen120_156474") == 0) {
        const air_node_t *pn = air_node(&app->pack, app->engine.node);
        if (pn && app->engine.frame + 1 >= pn->frame_count) {
            show_ending(app, AIR_NONE16);
            return;
        }
    }
    if (!air_engine_advance(&app->engine, &app->pack)) return;
    if (sync_progress_from_engine(app)) (void)air_store_save_progress(&app->store);
    refresh_game(app, false);
}

static void show_menu(air_app_t *app)
{
    if (app->page == AIR_APP_GAME || app->page == AIR_APP_CHOICE) app->menu_return = app->page;
    app->page = AIR_APP_MENU; app->typing = false; app->auto_mode = false; app->fast_forward = false;
    air_ui_show_page(&app->ui, AIR_PAGE_MENU);
    static const char *labels[MENU_ROW_COUNT] = { "继续阅读", "存档", "读档", "历史回看", "设置", "返回标题" };
    for (int i = 0; i < MENU_ROW_COUNT; ++i) row(app, i, labels[i], NULL, NULL, false);
    if (app->menu_sel < 0) app->menu_sel = 0;
    if (app->menu_sel >= MENU_ROW_COUNT) app->menu_sel = MENU_ROW_COUNT - 1;
    air_ui_set_rows(&app->ui, AIR_LIST_COMPACT, "游戏菜单", NULL, "长按 OK 返回阅读", app->rows, MENU_ROW_COUNT, app->menu_sel);
}
static void return_to_game(air_app_t *app)
{
    if (!app->engine_valid) { enter_title(app); return; }
    if (app->menu_return == AIR_APP_CHOICE) {
        app->page = AIR_APP_CHOICE; air_ui_show_page(&app->ui, AIR_PAGE_CHOICE); show_choices(app);
    } else {
        refresh_game(app, true);
    }
}
static void show_confirm(air_app_t *app, int action, air_app_page_t ret);
static void menu_action(air_app_t *app, int index)
{
    switch (index) {
    case 0: return_to_game(app); break;
    case 1:
        if (app->game_mode != AIR_GAME_NORMAL || app->engine.chapter_mode) set_notice(app, "试读模式不存档");
        else { app->sub_return = AIR_APP_MENU; show_slots(app, true); }
        break;
    case 2: app->sub_return = AIR_APP_MENU; show_slots(app, false); break;
    case 3: show_history(app); break;
    case 4: app->sub_return = AIR_APP_MENU; app->settings_return = AIR_APP_MENU; show_settings(app); break;
    case 5: show_confirm(app, 2, AIR_APP_MENU); break;
    default: break;
    }
}
static void slot_meta(air_app_t *app, bool auto_slot, int slot, char *label, size_t label_cap,
                      char *meta, size_t meta_cap, char *preview, size_t preview_cap)
{
    air_save_t save;
    const bool ok = auto_slot ? air_store_read_auto(&app->store, &save) : air_store_read_slot(&app->store, slot, &save);
    snprintf(label, label_cap, auto_slot ? "自动档" : "存档 %d", slot + 1);
    if (ok && valid_save(app, &save)) {
        copy_utf8(meta, meta_cap, save.chapter_name); copy_utf8(preview, preview_cap, save.preview);
    } else if (app->store.corrupt_mask & (auto_slot ? (1u << AUTO_CORRUPT_BIT) : (1u << slot))) {
        copy_utf8(meta, meta_cap, "损坏"); copy_utf8(preview, preview_cap, "长按/短按OK忽略并重选");
    } else {
        copy_utf8(meta, meta_cap, "空"); copy_utf8(preview, preview_cap, "");
    }
}
static void show_slots(air_app_t *app, bool save_mode)
{
    app->page = save_mode ? AIR_APP_SLOTS_SAVE : AIR_APP_SLOTS_LOAD; app->slot_save_mode = save_mode;
    const int total = save_mode ? AIR_SLOT_COUNT : AIR_SLOT_COUNT + 1;
    air_ui_show_page(&app->ui, AIR_PAGE_LIST);
    char label[24], meta[64], preview[96];
    for (int i = 0; i < total; ++i) {
        const bool auto_slot = !save_mode && i == 0;
        const int slot = save_mode ? i : i - 1;
        slot_meta(app, auto_slot, slot, label, sizeof(label), meta, sizeof(meta), preview, sizeof(preview));
        row(app, i, label, meta, preview, false);
    }
    if (app->slot_sel < 0) app->slot_sel = 0;
    if (app->slot_sel >= total) app->slot_sel = total - 1;
    if (app->list_top > app->slot_sel) app->list_top = app->slot_sel;
    if (app->slot_sel >= app->list_top + 3) app->list_top = app->slot_sel - 2;
    if (app->list_top < 0) app->list_top = 0;
    air_ui_set_window(&app->ui, AIR_LIST_CARD, save_mode ? "保存进度" : "读取进度", NULL,
                      "长按 OK 返回", app->rows, 3, app->list_top, total, app->slot_sel);
}
static void save_slot(air_app_t *app, int slot)
{
    if (app->game_mode != AIR_GAME_NORMAL || app->engine.chapter_mode) { set_notice(app, "试读模式不存档"); show_menu(app); return; }
    air_save_t save; build_save(app, &save);
    if (air_store_write_slot(&app->store, slot, &save)) set_notice(app, "已保存"); else set_notice(app, "保存失败");
    show_slots(app, true);
}
static void load_slot(air_app_t *app, bool auto_slot, int slot)
{
    air_save_t save;
    const bool ok = auto_slot ? air_store_read_auto(&app->store, &save) : air_store_read_slot(&app->store, slot, &save);
    if (!ok || !valid_save(app, &save)) {
        if (app->store.corrupt_mask & (auto_slot ? (1u << AUTO_CORRUPT_BIT) : (1u << slot))) set_notice(app, "存档损坏，已忽略");
        else set_notice(app, "存档为空或不可用");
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
    air_ui_set_rows(&app->ui, AIR_LIST_COMPACT, "设置", NULL, "OK 切换 · 长按 OK 返回", app->rows, SETTINGS_ROW_COUNT, app->settings_sel);
}
static void show_settings(air_app_t *app)
{
    app->page = AIR_APP_SETTINGS; app->list_top = 0; settings_rows(app);
}
static void settings_change(air_app_t *app, int index)
{
    switch (index) {
    case 0: app->store.settings.text_speed = (app->store.settings.text_speed + 1) % 4; break;
    case 1: app->store.settings.auto_speed = (app->store.settings.auto_speed + 1) % 3; break;
    case 2:
        app->store.settings.volume = (uint8_t)((app->store.settings.volume / 20 + 1) % 6 * 20);
        air_audio_set_volume(app->store.settings.volume); break;
    case 3:
        app->store.settings.panel_opacity = (app->store.settings.panel_opacity + 1) % 5;
        air_ui_set_panel_opacity(&app->ui, app->store.settings.panel_opacity); break;
    case 4:
        app->store.settings.large_font = app->store.settings.large_font ? 0 : 1;
        air_ui_set_font_scale(&app->ui, app->store.settings.large_font != 0); break;
    default: break;
    }
    (void)air_store_save_settings(&app->store); settings_rows(app);
}
static void show_history(air_app_t *app)
{
    app->page = AIR_APP_HISTORY; app->sub_return = AIR_APP_MENU;
    air_ui_show_page(&app->ui, AIR_PAGE_LIST);
    const int total = app->history_count;
    if (app->history_sel >= total) app->history_sel = total > 0 ? total - 1 : 0;
    if (app->history_sel < 0) app->history_sel = 0;
    if (app->history_sel < app->list_top) app->list_top = app->history_sel;
    if (app->history_sel >= app->list_top + 3) app->list_top = app->history_sel - 2;
    if (app->list_top < 0) app->list_top = 0;
    for (int i = 0; i < 3; ++i) {
        const int pos = app->list_top + i; if (pos >= total) break;
        const int idx = (app->history_head - 1 - pos + AIR_HISTORY_LINES * 2) % AIR_HISTORY_LINES;
        row(app, i, app->history_speaker[idx][0] ? app->history_speaker[idx] : "旁白", NULL, app->history_text[idx], false);
    }
    air_ui_set_window(&app->ui, AIR_LIST_HISTORY, "历史回看", NULL, "OK/long OK 返回当前页", app->rows, 3, app->list_top, total, app->history_sel);
}
static void show_extras(air_app_t *app)
{
    app->page = AIR_APP_EXTRAS; air_ui_show_page(&app->ui, AIR_PAGE_LIST);
    char gm[48], om[48];
    snprintf(gm, sizeof(gm), "%u 标签 / %u 组", (unsigned)app->pack.meta.gallery_tab_count, (unsigned)app->pack.meta.gallery_group_count);
    snprintf(om, sizeof(om), "5fps · %u 张 / %u cue", (unsigned)(air_op(&app->pack) ? air_op(&app->pack)->count : 0),
             (unsigned)app->pack.op_cue_count);
    row(app, 0, "CG 鉴赏", gm, "按结局与阅读解锁", false);
    row(app, 1, "CG 回想", "152 组 · 首现/图鉴", "试读隔离 · 不写进度", false);
    row(app, 2, "音乐鉴赏", "2 曲", "标题曲 + OP 曲", false);
    row(app, 3, "章节选择", "8 路线 · 24 章", "试读 · 不写进度", false);
    row(app, 4, "OP 动画", om, "双条带 DMA · 独立鉴赏", false);
    row(app, 5, "关于", "Kanon", "操作/存档/字体/来源", false);
    row(app, 6, "返回标题", NULL, NULL, false);
    if (app->list_sel < 0) app->list_sel = 0;
    if (app->list_sel >= EXTRAS_ROW_COUNT) app->list_sel = EXTRAS_ROW_COUNT - 1;
    air_ui_set_rows(&app->ui, AIR_LIST_COMPACT, "CG 与特典", NULL, "OK 进入 · 长按 OK 返回", app->rows, EXTRAS_ROW_COUNT, app->list_sel);
}
static void extras_action(air_app_t *app, int index)
{
    switch (index) {
    case 0: app->gallery_from_recall = false; app->gallery_tab = 0; app->gallery_group = 0; app->gallery_variant = 0; app->list_top = 0; show_gallery(app); break;
    case 1: app->recall_sel = 0; app->recall_top = 0; app->gallery_from_recall = false; show_recall(app); break;
    case 2: app->music_sel = 0; app->music_playing = false; show_music(app); break;
    case 3: app->sub_return = AIR_APP_EXTRAS; app->directory_sel = 0; app->list_top = 0; show_directory(app); break;
    case 4: show_op(app, AIR_APP_EXTRAS); break;
    case 5: app->sub_return = AIR_APP_EXTRAS; show_about(app); break;
    case 6: enter_title(app); break;
    default: break;
    }
}
static void show_gallery(air_app_t *app)
{
    app->page = AIR_APP_GALLERY; air_ui_show_page(&app->ui, AIR_PAGE_LIST);
    app->gallery_from_recall = false;
    const int tabs = (int)app->pack.meta.gallery_tab_count;
    if (tabs <= 0) {
        row(app, 0, "本包未收录 CG 鉴赏", NULL, NULL, true);
        air_ui_set_rows(&app->ui, AIR_LIST_COMPACT, "CG 鉴赏", NULL, "长按 OK 返回", app->rows, 1, 0); return;
    }
    if (app->gallery_tab < 0) app->gallery_tab = 0;
    if (app->gallery_tab >= tabs) app->gallery_tab = tabs - 1;
    const air_gallery_tab_t *tab = air_gallery_tab(&app->pack, (uint16_t)app->gallery_tab);
    if (!tab || tab->count == 0) { app->gallery_group = 0; row(app, 0, "本标签暂无图片", NULL, NULL, true);
        air_ui_set_rows(&app->ui, AIR_LIST_COMPACT, "CG 鉴赏", NULL, "长按上/下切标签", app->rows, 1, 0); return; }
    const int total = (int)tab->count;
    if (app->gallery_group < 0) app->gallery_group = 0;
    if (app->gallery_group >= total) app->gallery_group = total - 1;
    if (app->gallery_group < app->list_top) app->list_top = app->gallery_group;
    if (app->gallery_group >= app->list_top + GALLERY_VISIBLE) app->list_top = app->gallery_group - (GALLERY_VISIBLE - 1);
    if (app->list_top < 0) app->list_top = 0;
    char tab_label[64]; air_text_z(&app->pack, tab->title_off, tab_label, sizeof(tab_label));
    unsigned items = 0, unlocked = 0;
    for (int i = 0; i < GALLERY_VISIBLE; ++i) {
        const int idx = app->list_top + i; if (idx >= total) break;
        const air_gallery_group_t *g = air_gallery_group(&app->pack, (uint16_t)(tab->first_group + idx));
        const bool open = gallery_group_unlocked(app, app->gallery_tab, idx);
        char label[96], preview[32];
        air_text_z(&app->pack, g ? g->label_off : 0, label, sizeof(label));
        if (open) snprintf(preview, sizeof(preview), "%u 张", g ? (unsigned)g->count : 0u);
        else copy_utf8(preview, sizeof(preview), "未解锁");
        if (g) items += g->count;
        if (open) unlocked++;
        row(app, i, label, tab_label, preview, !open);
    }
    char sub[160]; snprintf(sub, sizeof(sub), "%.48s · %d/%d 组 · %u/%u 张", tab_label, app->gallery_tab + 1, tabs, unlocked, items);
    air_ui_set_window(&app->ui, AIR_LIST_COMPACT, "CG 鉴赏", sub,
                      "上/下 选择 · 长按上/下 切标签 · OK 打开 · 长按OK返回", app->rows, GALLERY_VISIBLE,
                      app->list_top, total, app->gallery_group);
}
static void show_gallery_cg(air_app_t *app)
{
    const air_gallery_tab_t *tab = air_gallery_tab(&app->pack, (uint16_t)app->gallery_tab);
    if (!tab || tab->count == 0) { show_gallery(app); return; }
    if (app->gallery_group >= (int)tab->count) app->gallery_group = (int)tab->count - 1;
    const air_gallery_group_t *g = air_gallery_group(&app->pack, (uint16_t)(tab->first_group + app->gallery_group));
    if (!g || g->count == 0) { show_gallery(app); return; }
    if (app->gallery_variant < 0) app->gallery_variant = 0;
    if (app->gallery_variant >= g->count) app->gallery_variant = g->count - 1;
    const air_gallery_item_t *item = air_gallery_item(&app->pack, (uint16_t)(g->first_item + app->gallery_variant));
    if (!item) { show_gallery(app); return; }
    app->page = AIR_APP_GALLERY_CG; air_ui_show_page(&app->ui, AIR_PAGE_CG);
    if (!air_image_cg(&app->ui.canvas, &app->pack, item->image)) set_notice(app, "画面解码失败");
    char label[96], caption[128];
    air_text_z(&app->pack, g->label_off, label, sizeof(label));
    snprintf(caption, sizeof(caption), "%s · 差分 %d/%u", label, app->gallery_variant + 1, (unsigned)g->count);
    air_ui_set_cg(&app->ui, caption, app->gallery_from_recall ? "上/下 切换 · OK 返回回想" : "上/下 切换差分 · OK 返回");
}
static void show_recall(air_app_t *app)
{
    app->page = AIR_APP_RECALL; air_ui_show_page(&app->ui, AIR_PAGE_LIST);
    app->gallery_from_recall = false; app->in_recall = false;
    const int total = (int)app->pack.meta.memory_count;
    if (total <= 0) {
        row(app, 0, "本包无回想条目", NULL, NULL, true);
        air_ui_set_rows(&app->ui, AIR_LIST_COMPACT, "CG 回想", NULL, "长按 OK 返回", app->rows, 1, 0); return;
    }
    if (app->recall_sel < 0) app->recall_sel = 0;
    if (app->recall_sel >= total) app->recall_sel = total - 1;
    if (app->recall_sel < app->recall_top) app->recall_top = app->recall_sel;
    if (app->recall_sel >= app->recall_top + RECALL_VISIBLE) app->recall_top = app->recall_sel - (RECALL_VISIBLE - 1);
    if (app->recall_top < 0) app->recall_top = 0;
    for (int i = 0; i < RECALL_VISIBLE; ++i) {
        const int idx = app->recall_top + i; if (idx >= total) break;
        const air_memory_t *m = air_memory(&app->pack, (uint16_t)idx);
        char title[96], ch[48];
        air_text_z(&app->pack, m ? m->title_off : 0, title, sizeof(title));
        air_text_z(&app->pack, m ? m->char_off : 0, ch, sizeof(ch));
        row(app, i, title, ch, (m && m->node != AIR_NONE16) ? "试读入口" : "图鉴回想", false);
    }
    char sub[96]; snprintf(sub, sizeof(sub), "共 %d 组 · 试读隔离，不写进度/不解锁", total);
    air_ui_set_window(&app->ui, AIR_LIST_COMPACT, "CG 回想", sub,
                      "上/下 选择 · OK 进入 · 长按OK返回", app->rows, RECALL_VISIBLE,
                      app->recall_top, total, app->recall_sel);
}
static void open_recall_image_group(air_app_t *app, uint16_t group)
{
    const int tabs = (int)app->pack.meta.gallery_tab_count;
    for (int t = 0; t < tabs; ++t) {
        const air_gallery_tab_t *tab = air_gallery_tab(&app->pack, (uint16_t)t);
        if (!tab || group < tab->first_group || group >= tab->first_group + tab->count) continue;
        app->gallery_tab = t; app->gallery_group = group - tab->first_group;
        app->gallery_variant = 0; app->gallery_from_recall = true; show_gallery_cg(app); return;
    }
    set_notice(app, "该回想图片缺失");
}
static void show_music(air_app_t *app)
{
    app->page = AIR_APP_MUSIC; air_ui_show_page(&app->ui, AIR_PAGE_LIST);
    const char *titles[2] = { "标题曲 · 梦的足迹", "OP 曲 · Last regrets" };
    for (int i = 0; i < 2; ++i) {
        const bool playing = app->music_playing && app->music_kind == (uint8_t)i;
        row(app, i, titles[i], playing ? "播放中" : "OK 播放", playing ? "循环播放" : "", false);
    }
    if (app->music_sel < 0) app->music_sel = 0;
    if (app->music_sel >= 2) app->music_sel = 1;
    air_ui_set_rows(&app->ui, AIR_LIST_COMPACT, "音乐鉴赏", "2 首原曲 · 8 kHz ADPCM",
                    "OK 播放/停止 · 长按 OK 返回", app->rows, 2, app->music_sel);
}
static void leave_music(air_app_t *app)
{
    air_audio_stop(); app->music_playing = false;
    show_extras(app); play_title_bgm(app);
}
static void show_directory(air_app_t *app)
{
    app->page = AIR_APP_DIRECTORY; air_ui_show_page(&app->ui, AIR_PAGE_LIST);
    const int total = (int)app->pack.meta.route_count;
    if (total <= 0) { row(app, 0, "无章节", NULL, NULL, true); air_ui_set_rows(&app->ui, AIR_LIST_COMPACT, "章节选择", NULL, "长按 OK 返回", app->rows, 1, 0); return; }
    if (app->directory_sel < 0) app->directory_sel = 0;
    if (app->directory_sel >= total) app->directory_sel = total - 1;
    for (int i = 0; i < total && i < AIR_APP_ROWS; ++i) {
        const air_route_t *r = air_route(&app->pack, (uint16_t)i);
        char title[64], meta[48];
        air_text_z(&app->pack, r ? r->title_off : 0, title, sizeof(title));
        snprintf(meta, sizeof(meta), "%u 章", r ? (unsigned)r->count : 0u);
        row(app, i, title, meta, "可进入 · 试读隔离", false);
    }
    char sub[64]; snprintf(sub, sizeof(sub), "%d 路线 · 23 章 · 含未采用章回", total);
    air_ui_set_rows(&app->ui, AIR_LIST_COMPACT, "章节选择", sub,
                    "OK 进入 · 长按 OK 返回", app->rows, total, app->directory_sel);
}
static void show_chapters(air_app_t *app, int route)
{
    app->page = AIR_APP_CHAPTERS; app->chapter_route = route; air_ui_show_page(&app->ui, AIR_PAGE_LIST);
    const air_route_t *r = air_route(&app->pack, (uint16_t)route);
    if (!r || r->count == 0) { show_directory(app); return; }
    const int total = (int)r->count;
    if (app->chapter_sel < 0) app->chapter_sel = 0;
    if (app->chapter_sel >= total) app->chapter_sel = total - 1;
    if (app->chapter_sel < app->list_top) app->list_top = app->chapter_sel;
    if (app->chapter_sel >= app->list_top + CHAPTERS_VISIBLE) app->list_top = app->chapter_sel - (CHAPTERS_VISIBLE - 1);
    if (app->list_top < 0) app->list_top = 0;
    char route_title[64]; air_text_z(&app->pack, r->title_off, route_title, sizeof(route_title));
    for (int i = 0; i < CHAPTERS_VISIBLE; ++i) {
        const int local = app->list_top + i; if (local >= total) break;
        const air_chapter_t *ch = air_chapter(&app->pack, (uint16_t)(r->first_chapter + local));
        char title[96], meta[32];
        air_text_z(&app->pack, ch ? ch->title_off : 0, title, sizeof(title));
        air_text_z(&app->pack, ch ? air_node_label_off(&app->pack, ch->node) : 0, meta, sizeof(meta));
        row(app, i, title, meta, "试读 · 不写进度", false);
    }
    char sub[96]; snprintf(sub, sizeof(sub), "%s · %d 章", route_title, total);
    air_ui_set_window(&app->ui, AIR_LIST_COMPACT, "章节选择", sub,
                      "OK 进入试读 · 长按 OK 返回 · 不写存档/结局", app->rows, CHAPTERS_VISIBLE,
                      app->list_top, total, app->chapter_sel);
    if (!air_audio_playing()) play_title_bgm(app);
}
static void show_transition(air_app_t *app)
{
    app->page = AIR_APP_TRANSITION; air_ui_show_page(&app->ui, AIR_PAGE_LIST);
    const air_route_t *r = air_route(&app->pack, (uint16_t)app->transition_route);
    const air_chapter_t *ch = r ? air_chapter(&app->pack, (uint16_t)(r->first_chapter + app->transition_chapter)) : NULL;
    char title[96] = "章节试读", route_title[64] = "", node_id[64] = "";
    if (ch) {
        air_text_z(&app->pack, ch->title_off, title, sizeof(title));
        air_text_z(&app->pack, air_node_label_off(&app->pack, ch->node), node_id, sizeof(node_id));
    }
    if (r) air_text_z(&app->pack, r->title_off, route_title, sizeof(route_title));
    row(app, 0, "进入试读", node_id, "隔离读取 · 不写进度/结局/CG", false);
    row(app, 1, "返回章节", NULL, NULL, false);
    if (app->list_sel < 0 || app->list_sel > 1) app->list_sel = 0;
    char sub[128]; snprintf(sub, sizeof(sub), "%.48s · %s", route_title, node_id);
    air_ui_set_rows(&app->ui, AIR_LIST_COMPACT, title, sub,
                    "OK 确认 · 长按 OK 返回章节", app->rows, 2, app->list_sel);
}
static void show_about(air_app_t *app)
{
    app->page = AIR_APP_ABOUT; air_ui_show_page(&app->ui, AIR_PAGE_LIST);
    row(app, 0, "《Kanon》", "Key 1999", "AI Passport 非官方本地版", false);
    row(app, 1, "上游", "xuanyide01/kanon-rw5", "简体中文版 · v1.0", false);
    row(app, 2, "内容", "1349 节点 / 37547 段", "全 688 图 / 152 组 306 项 / 11 结局", false);
    row(app, 3, "操作", "三短键推进", "长按OK菜单 · 长按UP快进 · 长按DOWN自动", false);
    row(app, 4, "存档", "NVS kanon", "30 手动档 + 自动档 · 损坏提示", false);
    row(app, 5, "字库", "kanon-text.ttf", "16px + 20px / 4bpp · 0 缺字", false);
    air_ui_set_rows(&app->ui, AIR_LIST_COMPACT, "关于", NULL, "长按 OK 返回", app->rows, 6, 0);
}
static void show_op(air_app_t *app, air_app_page_t ret)
{
    op_abort_raw(app); air_audio_stop();
#ifndef AIR_IMAGE_HOST
    s_op_max_decode_ms = 0; s_op_max_tick_ms = 0; s_op_ticks = 0;
#endif
    app->op_return = ret; app->page = AIR_APP_OP; app->op_active = false; app->op_raw = false; app->op_fallback = false;
    app->fast_forward = false; app->auto_mode = false;
    const air_op_t *op = air_op(&app->pack);
    bool raw = false;
    if (op && op->count > 0) {
        app->op_active = true; app->op_elapsed_ms = 0; app->op_frame = 0;
        air_ui_op_begin(&app->ui);
        (void)bsp_lvgl_redraw_all(500);
        app->op_dma_io.ctx = app; app->op_dma_io.begin = op_dma_begin; app->op_dma_io.decode = op_dma_decode;
        app->op_dma_io.submit = op_dma_submit; app->op_dma_io.drain = op_dma_drain; app->op_dma_io.release = op_dma_release;
        raw = air_op_dma_begin(&app->op_dma, op, (uint16_t)op->first_image, app->pixels, &app->op_dma_io);
        if (raw) app->op_raw = true;
        else if (air_op_dma_fault(&app->op_dma)) { ESP_LOGE(TAG, "OP raw setup failed; restarting"); esp_restart(); }
        else { ESP_LOGW(TAG, "OP raw setup failed; LVGL fallback"); air_ui_op_end(&app->ui); }
    }
    if (!raw) {
        app->op_fallback = op && op->count > 0;
        air_ui_show_page(&app->ui, AIR_PAGE_CG);
        if (op && op->count > 0) (void)air_image_op(&app->ui.canvas, &app->pack, (uint16_t)op->first_image);
        else { const air_ui_images_t *ui = air_ui_images(&app->pack); if (ui) (void)air_image_stage(&app->ui.canvas, &app->pack, ui->title[0]); else air_image_clear(&app->ui.canvas); app->op_active = false; }
        air_ui_set_panel_hidden(&app->ui, true);
    }
    if (app->pack.meta.audio_count > AIR_AUDIO_OP) air_audio_play(&app->pack, AIR_AUDIO_OP, false, app->store.settings.volume);
}
static void show_confirm(air_app_t *app, int action, air_app_page_t ret)
{
    app->confirm_action = action; app->confirm_return = ret; app->confirm_sel = 0; app->page = AIR_APP_CONFIRM;
    air_ui_show_page(&app->ui, AIR_PAGE_LIST);
    row(app, 0, "确定", NULL, NULL, false); row(app, 1, "取消", NULL, NULL, false);
    air_ui_set_rows(&app->ui, AIR_LIST_COMPACT, action == 2 ? "返回标题？" : "覆盖存档？", NULL, "长按 OK 返回", app->rows, 2, 0);
}
static void confirm_action(air_app_t *app)
{
    if (app->confirm_sel != 0) {
        if (app->confirm_return == AIR_APP_MENU) show_menu(app);
        else if (app->confirm_return == AIR_APP_SLOTS_SAVE) show_slots(app, true);
        else enter_title(app);
        return;
    }
    if (app->confirm_action == 1) save_slot(app, app->pending_slot);
    else if (app->confirm_action == 2) {
        if (app->game_mode == AIR_GAME_NORMAL && !app->engine.chapter_mode) { write_auto(app); save_progress(app); }
        enter_title(app);
    } else { app->page = app->confirm_return; }
    app->confirm_return = app->confirm_return;
}

bool air_app_init(air_app_t *app, const uint8_t *pack_blob, uint32_t pack_size)
{
    if (!app) return false;
    memset(app, 0, sizeof(*app));
    const char *err = NULL;
    app->pack_ok = air_pack_open(&app->pack, pack_blob, pack_size, &err);
    if (!app->pack_ok) { ESP_LOGE(TAG, "pack open failed: %s", err ? err : "?"); return false; }
    (void)air_store_init(&app->store);
    // Allocate the I2S DMA buffers/task before LVGL creates its screen objects:
    // on this no-PSRAM C3 the I2S DMA allocation needs contiguous internal RAM.
    (void)air_audio_init();
    air_audio_set_volume(app->store.settings.volume);
    if (!air_ui_create(&app->ui, app->pixels, &air_cjk_16, &air_cjk_20)) { ESP_LOGE(TAG, "LVGL UI creation failed"); return false; }
    air_ui_set_panel_opacity(&app->ui, app->store.settings.panel_opacity);
    air_ui_set_font_scale(&app->ui, app->store.settings.large_font != 0);
    app->title_sel = 0; app->menu_sel = 0; app->settings_sel = 0; app->history_sel = 0; app->slot_sel = 0;
    app->gallery_tab = 0; app->gallery_group = 0; app->gallery_variant = 0; app->gallery_from_recall = false;
    app->recall_sel = 0; app->recall_top = 0; app->recall_group = 0; app->recall_frame = 0; app->in_recall = false;
    app->music_sel = 0; app->music_playing = false; app->music_kind = 0;
    app->chapter_route = 0; app->chapter_sel = 0; app->directory_sel = 0; app->confirm_sel = 0;
    app->transition_route = 0; app->transition_chapter = 0;
    app->list_sel = 0; app->list_top = 0; app->battery = -1;
    app->ending_return = AIR_APP_TITLE; app->sub_return = AIR_APP_TITLE; app->settings_return = AIR_APP_TITLE;
    air_ui_set_battery(&app->ui, app->battery);
    show_start(app);
    return true;
}
static bool is_click(uint8_t ev) { return ev == BSP_BTN_CLICK || ev == BSP_BTN_DOUBLE; }
void air_app_key(air_app_t *app, const air_key_t *key)
{
    if (!app || !key) return;
    app->idle_ms = 0; clear_notice(app);
    const uint8_t btn = key->btn; const uint8_t ev = key->ev;
    if (ev == BSP_BTN_RELEASE && btn == BSP_BTN_UP && app->page == AIR_APP_GAME) {
        app->fast_forward = false; air_ui_set_auto(&app->ui, app->auto_mode, false); return;
    }
    if (ev == BSP_BTN_RELEASE) return;
    const bool click = is_click(ev);
    const bool longp = (ev == BSP_BTN_LONG);
    switch (app->page) {
    case AIR_APP_START:
        if (click && btn == BSP_BTN_OK) enter_title(app);
        break;
    case AIR_APP_TITLE:
        if (click && btn == BSP_BTN_UP) { if (app->title_sel > 0) app->title_sel--; refresh_title_rows(app); }
        else if (click && btn == BSP_BTN_DOWN) { if (app->title_sel + 1 < TITLE_ROW_COUNT) app->title_sel++; refresh_title_rows(app); }
        else if (click && btn == BSP_BTN_OK) title_action(app, app->title_sel);
        break;
    case AIR_APP_GAME:
        if (click) {
            (void)btn; advance_game(app, true);
        } else if (longp && btn == BSP_BTN_OK) { show_menu(app); }
        else if (longp && btn == BSP_BTN_UP) {
            app->fast_forward = true; app->auto_mode = false; app->typing = false;
            air_ui_set_auto(&app->ui, false, true);
        } else if (longp && btn == BSP_BTN_DOWN) {
            app->auto_mode = !app->auto_mode; app->fast_forward = false;
            air_ui_set_auto(&app->ui, app->auto_mode, false);
            set_notice(app, app->auto_mode ? "自动阅读开" : "自动阅读关");
        }
        break;
    case AIR_APP_CHOICE: {
        air_engine_view_t view; (void)air_engine_view(&app->engine, &app->pack, &view);
        const int total = (int)view.visible;
        if (click && btn == BSP_BTN_UP) { if (app->list_sel > 0) app->list_sel--; show_choices(app); }
        else if (click && btn == BSP_BTN_DOWN) { if (app->list_sel + 1 < total) app->list_sel++; show_choices(app); }
        else if (click && btn == BSP_BTN_OK) {
            if (air_engine_choose(&app->engine, &app->pack, (uint8_t)app->list_sel)) {
                app->list_sel = 0;
                if (sync_progress_from_engine(app)) (void)air_store_save_progress(&app->store);
                refresh_game(app, false);
            } else set_notice(app, "选项不可用");
        } else if (longp && btn == BSP_BTN_OK) show_menu(app);
        break;
    }
    case AIR_APP_MENU:
        if (click && btn == BSP_BTN_UP) { if (app->menu_sel > 0) app->menu_sel--; show_menu(app); }
        else if (click && btn == BSP_BTN_DOWN) { if (app->menu_sel + 1 < MENU_ROW_COUNT) app->menu_sel++; show_menu(app); }
        else if (click && btn == BSP_BTN_OK) menu_action(app, app->menu_sel);
        else if (longp && btn == BSP_BTN_OK) menu_action(app, 0);
        break;
    case AIR_APP_SLOTS_SAVE: case AIR_APP_SLOTS_LOAD: {
        const int total = app->slot_save_mode ? AIR_SLOT_COUNT : AIR_SLOT_COUNT + 1;
        if (click && btn == BSP_BTN_UP) { if (app->slot_sel > 0) app->slot_sel--; show_slots(app, app->slot_save_mode); }
        else if (click && btn == BSP_BTN_DOWN) { if (app->slot_sel + 1 < total) app->slot_sel++; show_slots(app, app->slot_save_mode); }
        else if (click && btn == BSP_BTN_OK) {
            if (app->slot_save_mode) {
                app->pending_slot = app->slot_sel;
                if (air_store_slot_exists(&app->store, app->slot_sel)) show_confirm(app, 1, AIR_APP_SLOTS_SAVE);
                else save_slot(app, app->slot_sel);
            } else {
                const bool auto_slot = app->slot_sel == 0;
                load_slot(app, auto_slot, auto_slot ? 0 : app->slot_sel - 1);
            }
        } else if (longp && (btn == BSP_BTN_UP || btn == BSP_BTN_DOWN)) {
            app->slot_sel += (btn == BSP_BTN_UP) ? -5 : 5;
            if (app->slot_sel < 0) app->slot_sel = 0;
            if (app->slot_sel >= total) app->slot_sel = total - 1;
            show_slots(app, app->slot_save_mode);
        } else if (longp && btn == BSP_BTN_OK) {
            if (app->sub_return == AIR_APP_MENU) show_menu(app); else enter_title(app);
        }
        break;
    }
    case AIR_APP_SETTINGS:
        if (click && btn == BSP_BTN_UP) { if (app->settings_sel > 0) app->settings_sel--; settings_rows(app); }
        else if (click && btn == BSP_BTN_DOWN) { if (app->settings_sel + 1 < SETTINGS_ROW_COUNT) app->settings_sel++; settings_rows(app); }
        else if (click && btn == BSP_BTN_OK) settings_change(app, app->settings_sel);
        else if (longp && btn == BSP_BTN_OK) {
            (void)air_store_save_settings(&app->store);
            if (app->settings_return == AIR_APP_MENU) show_menu(app); else enter_title(app);
        }
        break;
    case AIR_APP_HISTORY:
        if (click && btn == BSP_BTN_UP) { if (app->history_sel > 0) app->history_sel--; show_history(app); }
        else if (click && btn == BSP_BTN_DOWN) { if (app->history_sel + 1 < app->history_count) app->history_sel++; show_history(app); }
        else if ((click || longp) && btn == BSP_BTN_OK) return_to_game(app);
        break;
    case AIR_APP_EXTRAS:
        if (click && btn == BSP_BTN_UP) { if (app->list_sel > 0) app->list_sel--; show_extras(app); }
        else if (click && btn == BSP_BTN_DOWN) { if (app->list_sel + 1 < EXTRAS_ROW_COUNT) app->list_sel++; show_extras(app); }
        else if (click && btn == BSP_BTN_OK) extras_action(app, app->list_sel);
        else if (longp && btn == BSP_BTN_OK) enter_title(app);
        break;
    case AIR_APP_GALLERY: {
        const int tabs = (int)app->pack.meta.gallery_tab_count;
        const air_gallery_tab_t *tab = air_gallery_tab(&app->pack, (uint16_t)app->gallery_tab);
        const int total = tab ? (int)tab->count : 0;
        if (tabs <= 0) { if ((click || longp) && btn == BSP_BTN_OK) show_extras(app); break; }
        if (longp && (btn == BSP_BTN_UP || btn == BSP_BTN_DOWN)) {
            app->gallery_tab = (btn == BSP_BTN_UP) ? (app->gallery_tab + tabs - 1) % tabs : (app->gallery_tab + 1) % tabs;
            app->gallery_group = 0; app->gallery_variant = 0; app->list_top = 0; show_gallery(app);
        } else if (click && btn == BSP_BTN_UP) { if (app->gallery_group > 0) app->gallery_group--; show_gallery(app); }
        else if (click && btn == BSP_BTN_DOWN) { if (app->gallery_group + 1 < total) app->gallery_group++; show_gallery(app); }
        else if (click && btn == BSP_BTN_OK) {
            if (total > 0) {
                if (!gallery_group_unlocked(app, app->gallery_tab, app->gallery_group))
                    set_notice(app, "未解锁：通关对应路线后开启");
                else { app->gallery_variant = 0; app->gallery_from_recall = false; show_gallery_cg(app); }
            }
        } else if (longp && btn == BSP_BTN_OK) show_extras(app);
        break;
    }
    case AIR_APP_GALLERY_CG: {
        const air_gallery_tab_t *tab = air_gallery_tab(&app->pack, (uint16_t)app->gallery_tab);
        const air_gallery_group_t *g = tab ? air_gallery_group(&app->pack, (uint16_t)(tab->first_group + app->gallery_group)) : NULL;
        if (!g || g->count == 0) { show_gallery(app); break; }
        if (click && btn == BSP_BTN_UP) { if (app->gallery_variant > 0) app->gallery_variant--; show_gallery_cg(app); }
        else if (click && btn == BSP_BTN_DOWN) { if (app->gallery_variant + 1 < (int)g->count) app->gallery_variant++; show_gallery_cg(app); }
        else if ((click || longp) && btn == BSP_BTN_OK) {
            if (app->gallery_from_recall) { app->gallery_from_recall = false; show_recall(app); }
            else show_gallery(app);
        }
        break;
    }
    case AIR_APP_RECALL: {
        const int total = (int)app->pack.meta.memory_count;
        if (total <= 0) { if ((click || longp) && btn == BSP_BTN_OK) show_extras(app); break; }
        if (click && btn == BSP_BTN_UP) { if (app->recall_sel > 0) app->recall_sel--; show_recall(app); }
        else if (click && btn == BSP_BTN_DOWN) { if (app->recall_sel + 1 < total) app->recall_sel++; show_recall(app); }
        else if (click && btn == BSP_BTN_OK) {
            const air_memory_t *m = air_memory(&app->pack, (uint16_t)app->recall_sel);
            if (!m) break;
            if (m->node != AIR_NONE16 && m->node < app->pack.meta.node_count) {
                app->recall_group = m->group; app->recall_frame = m->frame;
                start_engine_full(app, m->node, m->frame, AIR_GAME_CHAPTER, AIR_NONE16, true);
            } else {
                open_recall_image_group(app, m->group);
            }
        } else if (longp && btn == BSP_BTN_OK) show_extras(app);
        break;
    }
    case AIR_APP_MUSIC: {
        if (click && btn == BSP_BTN_UP) { if (app->music_sel > 0) app->music_sel--; show_music(app); }
        else if (click && btn == BSP_BTN_DOWN) { if (app->music_sel + 1 < 2) app->music_sel++; show_music(app); }
        else if (click && btn == BSP_BTN_OK) {
            if (app->music_playing && app->music_kind == (uint8_t)app->music_sel) {
                air_audio_stop(); app->music_playing = false;
            } else if ((uint16_t)app->music_sel < app->pack.meta.audio_count) {
                air_audio_play(&app->pack, (uint8_t)app->music_sel, true, app->store.settings.volume);
                app->music_playing = true; app->music_kind = (uint8_t)app->music_sel;
            }
            show_music(app);
        } else if (longp && btn == BSP_BTN_OK) leave_music(app);
        break;
    }
    case AIR_APP_DIRECTORY: {
        const int total = (int)app->pack.meta.route_count;
        if (click && btn == BSP_BTN_UP) { if (app->directory_sel > 0) app->directory_sel--; show_directory(app); }
        else if (click && btn == BSP_BTN_DOWN) { if (app->directory_sel + 1 < total) app->directory_sel++; show_directory(app); }
        else if (click && btn == BSP_BTN_OK) { app->chapter_sel = 0; app->list_top = 0; show_chapters(app, app->directory_sel); }
        else if (longp && btn == BSP_BTN_OK) { if (app->sub_return == AIR_APP_EXTRAS) show_extras(app); else enter_title(app); }
        break;
    }
    case AIR_APP_CHAPTERS: {
        const air_route_t *r = air_route(&app->pack, (uint16_t)app->chapter_route);
        const int total = r ? (int)r->count : 0;
        if (total <= 0) { show_directory(app); break; }
        if (click && btn == BSP_BTN_UP) { if (app->chapter_sel > 0) app->chapter_sel--; show_chapters(app, app->chapter_route); }
        else if (click && btn == BSP_BTN_DOWN) { if (app->chapter_sel + 1 < total) app->chapter_sel++; show_chapters(app, app->chapter_route); }
        else if (click && btn == BSP_BTN_OK) {
            app->transition_route = app->chapter_route; app->transition_chapter = app->chapter_sel;
            app->list_sel = 0; show_transition(app);
        } else if (longp && btn == BSP_BTN_OK) show_directory(app);
        break;
    }
    case AIR_APP_TRANSITION: {
        if (click && btn == BSP_BTN_UP) { app->list_sel = 0; show_transition(app); }
        else if (click && btn == BSP_BTN_DOWN) { app->list_sel = 1; show_transition(app); }
        else if (click && btn == BSP_BTN_OK) {
            if (app->list_sel == 0) {
                const air_route_t *r = air_route(&app->pack, (uint16_t)app->transition_route);
                const air_chapter_t *ch = r ? air_chapter(&app->pack, (uint16_t)(r->first_chapter + app->transition_chapter)) : NULL;
                if (ch && ch->node != AIR_NONE16 && ch->node < app->pack.meta.node_count)
                    start_engine_full(app, ch->node, 0, AIR_GAME_CHAPTER, ch->init_delta, false);
            } else show_chapters(app, app->transition_route);
        } else if (longp && btn == BSP_BTN_OK) show_chapters(app, app->transition_route);
        break;
    }
    case AIR_APP_ABOUT:
        if ((click || longp) && btn == BSP_BTN_OK) { if (app->sub_return == AIR_APP_EXTRAS) show_extras(app); else enter_title(app); }
        break;
    case AIR_APP_ENDING:
        if ((click || longp) && btn == BSP_BTN_OK) {
            if (app->ending_return == AIR_APP_RECALL) show_recall(app);
            else if (app->ending_return == AIR_APP_CHAPTERS) show_chapters(app, app->chapter_route);
            else enter_title(app);
        }
        break;
    case AIR_APP_OP:
        if ((click || longp) && btn == BSP_BTN_OK) op_finish(app, false);
        break;
    case AIR_APP_CONFIRM:
        if (click && btn == BSP_BTN_UP) { app->confirm_sel = 0; show_confirm(app, app->confirm_action, app->confirm_return); }
        else if (click && btn == BSP_BTN_DOWN) { app->confirm_sel = 1; show_confirm(app, app->confirm_action, app->confirm_return); }
        else if (click && btn == BSP_BTN_OK) confirm_action(app);
        else if (longp && btn == BSP_BTN_OK) { app->confirm_sel = 1; confirm_action(app); }
        break;
    case AIR_APP_ERROR:
        if ((click || longp) && btn == BSP_BTN_OK) enter_title(app);
        break;
    default: break;
    }
}

void air_app_tick(air_app_t *app, uint32_t elapsed_ms)
{
    if (!app) return;
    if (app->page == AIR_APP_OP || app->auto_mode || app->fast_forward ||
        (app->page == AIR_APP_MUSIC && app->music_playing)) app->idle_ms = 0;
    else app->idle_ms += elapsed_ms;
    if (app->page == AIR_APP_OP) {
#ifndef AIR_IMAGE_HOST
        const int64_t op_t0 = esp_timer_get_time();
#endif
        const air_op_t *op = air_op(&app->pack);
        if (app->op_active && op && op->count > 0) {
            app->op_elapsed_ms += elapsed_ms;
            const uint16_t idx = air_op_frame_at(&app->pack, app->op_elapsed_ms);
            if (app->op_raw) {
                if (idx != app->op_frame) {
                    if (!air_op_dma_advance(&app->op_dma, idx)) {
                        if (air_op_dma_fault(&app->op_dma)) {
                            ESP_LOGE(TAG, "OP DMA fault; falling back to LVGL");
                            op_abort_raw(app); app->op_fallback = true;
                            air_ui_show_page(&app->ui, AIR_PAGE_CG); air_ui_set_panel_hidden(&app->ui, true);
                            (void)air_image_op(&app->ui.canvas, &app->pack, (uint16_t)(op->first_image + idx));
                            app->op_frame = idx; app->op_raw = false; (void)bsp_lvgl_request_redraw();
                        }
                    } else app->op_frame = idx;
                }
            } else if (idx != app->op_frame) {
                app->op_frame = idx;
                (void)air_image_op(&app->ui.canvas, &app->pack, (uint16_t)(op->first_image + idx));
            }
            if (app->op_elapsed_ms >= op->duration_ms) op_finish(app, true);
        }
#ifndef AIR_IMAGE_HOST
        const uint32_t op_dt_ms = (uint32_t)((esp_timer_get_time() - op_t0) / 1000);
        if (op_dt_ms > s_op_max_tick_ms) s_op_max_tick_ms = op_dt_ms;
        s_op_ticks++;
#endif
        return;
    }
    if (app->notice_ms) { app->notice_ms = app->notice_ms > elapsed_ms ? app->notice_ms - elapsed_ms : 0; if (!app->notice_ms) air_ui_hide_notice(&app->ui); }
    app->battery_ms += elapsed_ms;
    if (app->battery_ms >= 5000) { app->battery_ms = 0; const int soc = bsp_battery_soc(); if (soc >= 0) { app->battery = soc; air_ui_set_battery(&app->ui, soc); } }
    if (app->page == AIR_APP_GAME && app->engine_valid) {
        if (app->typing) {
            if (app->fast_forward || app->store.settings.text_speed == 0) finish_typing(app);
            else {
                const uint32_t interval = app->store.settings.text_speed == 1 ? 18u : app->store.settings.text_speed == 2 ? 35u : 60u;
                app->type_accum += elapsed_ms;
                while (app->typing && app->type_accum >= interval) { app->type_accum -= interval; reveal_one_char(app); }
            }
        }
        if (!app->typing) {
            if (app->fast_forward) {
                app->ff_accum += elapsed_ms;
                if (app->ff_accum >= 90) { app->ff_accum = 0; advance_game(app, false); }
            } else if (app->auto_mode) {
                app->auto_accum += elapsed_ms;
                const uint32_t delay = 900u + (uint32_t)strlen(app->page_text) * 35u;
                if (app->auto_accum >= delay) { app->auto_accum = 0; advance_game(app, false); }
            }
        }
        if (app->game_mode == AIR_GAME_NORMAL && !app->engine.chapter_mode) {
            app->autosave_ms += elapsed_ms;
            if (app->autosave_ms >= 20000) {
                app->autosave_ms = 0; write_auto(app);
                if (app->progress_dirty) save_progress(app);
            }
        }
    }
}
uint32_t air_app_idle_ms(const air_app_t *app) { return app ? app->idle_ms : 0; }
void air_app_prepare_sleep(air_app_t *app)
{
    if (!app) return;
    if (app->op_raw) { op_abort_raw(app); app->op_active = false; air_audio_stop(); }
}
void air_app_flush(air_app_t *app)
{
    if (!app) return;
    if (app->game_mode == AIR_GAME_NORMAL && !(app->engine_valid && app->engine.chapter_mode)) {
        write_auto(app); (void)sync_progress_from_engine(app); (void)air_store_save_progress(&app->store);
    }
    (void)air_store_save_settings(&app->store);
}
void air_app_show_sleeping(air_app_t *app) { if (app) air_ui_set_notice(&app->ui, "休眠中"); }
bool air_app_pack_ok(const air_app_t *app) { return app && app->pack_ok; }
const air_pack_t *air_app_pack(const air_app_t *app) { return app && app->pack_ok ? &app->pack : NULL; }
static bool op_dma_begin(void *ctx) { (void)ctx; return bsp_display_raw_claim() == ESP_OK; }
static bool op_dma_decode(void *ctx, uint16_t image_index, uint16_t *canvas)
{
    air_app_t *app = (air_app_t *)ctx;
    air_canvas_t tmp = { .canvas = NULL, .pixels = canvas, .canvas_h = AIR_CANVAS_H };
#ifndef AIR_IMAGE_HOST
    const int64_t t0 = esp_timer_get_time();
#endif
    const bool ok = air_image_op(&tmp, &app->pack, image_index);
#ifndef AIR_IMAGE_HOST
    const uint32_t dt_ms = (uint32_t)((esp_timer_get_time() - t0) / 1000);
    if (dt_ms > s_op_max_decode_ms) s_op_max_decode_ms = dt_ms;
#endif
    return ok;
}
static bool op_dma_submit(void *ctx, int y, int rows, const uint16_t *pixels) { (void)ctx; return bsp_display_raw_submit_nowait(y, rows, pixels) == ESP_OK; }
static bool op_dma_drain(void *ctx, unsigned transfers, uint32_t timeout_ms) { (void)ctx; return bsp_display_raw_drain(transfers, timeout_ms) == ESP_OK; }
static bool op_dma_release(void *ctx) { (void)ctx; return bsp_display_raw_release() == ESP_OK; }
static void op_abort_raw(air_app_t *app)
{
    if (!app->op_raw) return;
    if (!air_op_dma_end(&app->op_dma, 200)) { ESP_LOGE(TAG, "OP DMA drain/release failed; restarting"); esp_restart(); }
    air_ui_op_end(&app->ui); app->op_raw = false;
}
static void op_finish(air_app_t *app, bool natural)
{
    ESP_LOGI(TAG, "OP finished (%s)", natural ? "natural" : "skip");
    app->op_active = false; app->op_fallback = false; air_audio_stop();
    op_abort_raw(app);
#ifndef AIR_IMAGE_HOST
    ESP_LOGI(TAG,
             "OP stats: frames=%u strips=%u decode_fail=%u ticks=%u "
             "max_decode_ms=%u max_tick_ms=%u heap_free=%u heap_min=%u",
             (unsigned)air_op_dma_frames_submitted(&app->op_dma),
             (unsigned)air_op_dma_strips_submitted(&app->op_dma),
             (unsigned)air_op_dma_decode_failures(&app->op_dma),
             (unsigned)s_op_ticks, (unsigned)s_op_max_decode_ms,
             (unsigned)s_op_max_tick_ms,
             (unsigned)esp_get_free_heap_size(),
             (unsigned)esp_get_minimum_free_heap_size());
#endif
    if (app->op_return == AIR_APP_GAME) {
        if (app->engine_valid) {
            air_engine_view_t view;
            if (air_engine_view(&app->engine, &app->pack, &view) == AIR_STEP_OP) air_engine_advance(&app->engine, &app->pack);
            if (sync_progress_from_engine(app)) (void)air_store_save_progress(&app->store);
        }
        app->page = AIR_APP_GAME; refresh_game(app, false);
    } else if (app->op_return == AIR_APP_EXTRAS) {
        show_extras(app); play_title_bgm(app);
    } else enter_title(app);
    (void)bsp_lvgl_request_redraw();
}
