// main/gal/gal_app.c —— 《魔法使之夜》移植的应用状态机。
#include "gal_app.h"

#include "gal_media.h"
#include "gal_metrics.h"
#include "gal_music.h"
#include "gal_text.h"

#include "bsp_button.h"
#include "esp_log.h"

#include <stdio.h>
#include <string.h>

#define LIST_REPEAT_MS 120u
#define LIST_REPEAT_FAST_MS 60u
#define LIST_HOLD_ACCEL_MS 800u

static const char *TAG = "gal";

// 上游 auto-reader.js: base 2600/1500/800 ms + min(5000, max(0,len-60)*55)
static uint32_t auto_wait_for(uint8_t speed, int chars)
{
    static const uint32_t base[3] = {2600, 1500, 800};
    uint32_t b = speed < 3 ? base[speed] : base[1];
    int extra = chars - 60;
    if (extra < 0) extra = 0;
    if (extra > 90) extra = 90;
    return b + (uint32_t)extra * 55u;
}

// 一次用户动作的可撤销 live 快照。包含 VM（含 bounded history）、clear、loc、
// 分页与历史；不含 page（失败时错误页必须可见）。有界、一次性堆分配，失败可见。
typedef struct {
    gal_vm_t vm;
    gal_clear_t clear;
    gal_loc_t loc;
    int page_index;
    int page_count;
    int sel;
    char page_text[GAL_TEXT_CAP];
    int history_count;
    uint32_t history_off[GAL_HISTORY_ROWS];
    uint16_t history_node[GAL_HISTORY_ROWS];
    uint32_t frames_shown;
} gal_tx_t;

static bool tx_begin(gal_app_t *app)
{
    if (!app->tx_live || !app->tx) return false;
    gal_tx_t *t = (gal_tx_t *)app->tx;
    memcpy(&t->vm, &app->vm, sizeof(t->vm));
    t->clear = app->clear;
    t->loc = app->loc;
    t->page_index = app->page_index;
    t->page_count = app->page_count;
    t->sel = app->sel;
    memcpy(t->page_text, app->page_text, sizeof(t->page_text));
    t->history_count = app->history_count;
    memcpy(t->history_off, app->history_off, sizeof(t->history_off));
    memcpy(t->history_node, app->history_node, sizeof(t->history_node));
    t->frames_shown = app->frames_shown;
    return true;
}

static void tx_rollback(gal_app_t *app)
{
    if (!app->tx_live || !app->tx) return;
    gal_tx_t *t = (gal_tx_t *)app->tx;
    memcpy(&app->vm, &t->vm, sizeof(app->vm));
    app->clear = t->clear;
    app->loc = t->loc;
    app->page_index = t->page_index;
    app->page_count = t->page_count;
    app->sel = t->sel;
    memcpy(app->page_text, t->page_text, sizeof(app->page_text));
    app->history_count = t->history_count;
    memcpy(app->history_off, t->history_off, sizeof(app->history_off));
    memcpy(app->history_node, t->history_node, sizeof(app->history_node));
    app->frames_shown = t->frames_shown;
}

static const char *const TITLE_MENU[] = {
    "从头开始阅读", "继续阅读", "寻找浮签", "篇章选择", "环境设置", "阅览鉴赏", "关于本作",
};
#define TITLE_MENU_COUNT 7

static const char *const MENU_ITEMS[] = {
    "返回阅读", "贴上浮签（保存）", "寻找浮签（读取）", "历史记录",
    "环境设置", "跳过本章", "返回封面",
};
#define MENU_COUNT 7

static const char *const SETTINGS_LABELS[] = {
    "游戏音乐", "标题主题", "字号", "文字速度", "自动阅读速度", "对话框透明度", "返回封面",
};
#define SETTINGS_COUNT 7

// 本移植不含 OP 视频：鉴赏列表不提供“OP 播放”行。
static const char *const GALLERY_ITEMS[] = {
    "CG 鉴赏", "篇章目录", "音乐鉴赏", "关于本作",
};
#define GALLERY_COUNT 4

static const char *const SECTION_LABELS[] = {
    "本篇主线（14 话）", "Tea Time（13 话）", "番外短篇（14 节）", "谁杀了知更鸟（26 选项）",
};
static const uint8_t SECTION_IDS[] = {GAL_SECTION_MAIN, GAL_SECTION_TEATIME, GAL_SECTION_EXTRA,
                                      GAL_SECTION_WIK};
#define SECTION_COUNT 4

static const char *const WIK_STARTS_LABELS[] = {
    "谁杀了知更鸟 · 从头开始", "谁杀了知更鸟 · 第2话", "谁杀了知更鸟 · 第3话",
    "谁杀了知更鸟 · 第4话（解答）",
};
#define WIK_STARTS_COUNT 4

static const char *const MUSIC_LABELS[] = {"标题曲 · 魔法使之夜", "OP 曲 · 开场"};
static const char *const MUSIC_VALUES[] = {"304.5 秒", "199.2 秒"};

static const char *const ABOUT_TEXT =
    "《魔法使之夜》AI Passport 移植版\n"
    "原作 TYPE-MOON\n"
    "移植数据 mahoyo-rw5 @ 921ce071\n"
    "脚本 23,093 句 / 244 节点 / 26 组推理选项\n"
    "不含角色语音与音效；Tea Time 在上游只有 13 张标题卡，没有正文。\n"
    "长按 OK 返回。";

// 前向声明（C 里静态函数必须先声明再用于其它函数体）。
static void app_fail(gal_app_t *app, const char *text);
static void app_stop_auto(gal_app_t *app);
static void app_advance_line(gal_app_t *app);
static void app_build_list(gal_app_t *app);
static void app_open_title(gal_app_t *app);
static void app_open_menu(gal_app_t *app);
static void app_open_slots(gal_app_t *app, bool save);
static void app_open_settings(gal_app_t *app);
static void app_open_gallery(gal_app_t *app);
static void app_open_story(gal_app_t *app, int section);
static void app_open_cg_list(gal_app_t *app);
static void app_show_cg_view(gal_app_t *app, int idx);
static void app_open_music(gal_app_t *app);
static void app_paint_title(gal_app_t *app);
static bool app_compose_page(gal_app_t *app);
static void app_open_about(gal_app_t *app);
static void app_open_history(gal_app_t *app);
static void app_back(gal_app_t *app);
static void app_start_story(gal_app_t *app, uint16_t node, uint8_t progression);
static void app_op_start(gal_app_t *app, bool extra);
static void app_op_finish(gal_app_t *app);
static bool app_sync_music(gal_app_t *app);
static void app_continue_progress(gal_app_t *app);
static void app_audio_fault_state(gal_app_t *app);
static void app_title_audio_notice(gal_app_t *app);
static bool app_save_slot_valid(const gal_app_t *app, const gal_save_slot_t *slot);

// 章节名/标题/CG 标签/选项文案都在 STRS；正文与历史才在 TEXT（压缩块）。
static const char *str_at(const gal_app_t *app, uint32_t off)
{
    return gal_pack_str(&app->pack, off);
}

static const char *body_at(gal_app_t *app, uint32_t off)
{
    const char *t = gal_pack_text_at(&app->pack, off);
    return gal_pack_text_result(&app->pack) == GAL_TEXT_DECODE_FAILED ? NULL : t;
}

// 排版单位：全角 2 单位、半角 1 单位。19 个全角字 = 38 单位，15 个 = 30 单位。
static int units_per_line(const gal_app_t *app)
{
    return (app->ui.large_font ? GAL_CHARS_PER_LINE_LARGE : GAL_CHARS_PER_LINE_SMALL) * 2;
}

static int lines_per_page(const gal_app_t *app)
{
    return app->ui.large_font ? GAL_TEXT_LINES_LARGE : GAL_TEXT_LINES_SMALL;
}

static void set_notice(gal_app_t *app, const char *text)
{
    snprintf(app->notice, sizeof(app->notice), "%s", text ? text : "");
    app->notice_ms = 1800;
    if (app->page == GAL_PAGE_LIST) {
        gal_ui_set_list_footer(&app->ui, app->notice);
    } else {
        gal_ui_set_notice(&app->ui, app->notice);
    }
}

static void app_title_audio_notice(gal_app_t *app)
{
    static const char *ptrs[TITLE_MENU_COUNT];
    for (int i = 0; i < TITLE_MENU_COUNT; i++) ptrs[i] = TITLE_MENU[i];
    gal_ui_set_title_rows(&app->ui, "音频故障：音乐已停用", ptrs, TITLE_MENU_COUNT, app->sel);
}

static void app_audio_fault_state(gal_app_t *app)
{
    if (app->audio_fault) return;
    app->audio_fault = true;
    app->music_preview = false;
    app->music_playing_announced = false;
    app->notice_ms = 0;
    app->notice[0] = 0;
    (void)gal_music_stop();
    if (app->page == GAL_PAGE_TITLE) {
        app_title_audio_notice(app);
    } else if (app->page == GAL_PAGE_LIST) {
        gal_ui_set_list_footer(&app->ui, "音频故障：音乐已停用");
    } else if (app->page == GAL_PAGE_GAME || app->page == GAL_PAGE_CHOICE ||
               app->page == GAL_PAGE_OP) {
        app->op_active = false;
        app_fail(app, "音频失败：已停止，未推进剧情");
    } else {
        set_notice(app, "音频故障：音乐已停用");
    }
}

// ---------------------------------------------------------------- 进度

static void app_progress_store(gal_app_t *app)
{
    app->progress.version = GAL_PROGRESS_VERSION;
    app->progress.pack_version = app->pack.pack_version;
    app->progress.pack_size = app->pack.size;
    app->progress.body_crc32 = app->pack.body_crc32;
    app->progress.clear_main = app->clear.clear_main;
    app->progress.clear_teatime = app->clear.clear_teatime;
    app->progress.clear_extra = app->clear.clear_extra;
    app->progress.clear_wik = app->clear.clear_wik;
    gal_node_t node;
    if (app->vm.progression == GAL_PROG_STORY &&
        gal_node_at(&app->pack.t, app->vm.node, &node)) {
        app->progress.valid = 1;
        app->progress.progression = app->vm.progression;
        app->progress.section = node.section;
        app->progress.node = app->vm.node;
        app->progress.index = app->vm.index;
        memcpy(app->progress.flag, app->vm.flag, sizeof(app->progress.flag));
    } else {
        app->progress.valid = 0;   // 结局/非法节点不写成可按的 Continue
    }
}

static void app_progress_write(gal_app_t *app)
{
    // Directory chapter trials use GAL_PROG_CHAPTER. They must not overwrite the
    // story auto-progress/Continue, including through gal_app_flush before sleep.
    if (app->vm.progression != GAL_PROG_STORY) return;
    app_progress_store(app);
    if (!gal_progress_save(&app->progress, &app->pack.t)) {
        gal_metrics_note_fault("progress save failed");
    }
}

// ---------------------------------------------------------------- 正文

static const gal_frame_t *current_frame(const gal_app_t *app)
{
    gal_node_t n;
    if (!gal_node_at(&app->pack.t, app->loc.node, &n)) return NULL;
    if (app->loc.index >= n.frame_count) return NULL;
    return gal_frame_at(&app->pack.t, n.first_frame + app->loc.index);
}

static bool app_compose_page(gal_app_t *app)
{
    app->text_unresolved = false;
    const gal_frame_t *f = current_frame(app);
    if (!f) {
        app->page_text[0] = 0;
        app->page_count = 1;
        return false;
    }
    if (f->text_off == GAL_FRAME_CONTROL) {
        app->page_text[0] = 0;
        app->page_count = 1;
        return true;
    }
    const char *text = gal_pack_text_at(&app->pack, f->text_off);
    if (gal_pack_text_result(&app->pack) == GAL_TEXT_DECODE_FAILED) {
        // 不改 page_text/page_count：调用方据此保留旧页并报错。
        return false;
    }
    if (gal_text_unresolved(text)) {
        app->text_unresolved = true;
        return false;
    }
    uint32_t starts[GAL_TEXT_MAX_PAGES + 1];
    uint32_t ends[GAL_TEXT_MAX_PAGES + 1];
    int pages = gal_text_pages(text, units_per_line(app), lines_per_page(app), starts, ends,
                               GAL_TEXT_MAX_PAGES + 1);
    if (pages < 1) pages = 1;
    if (app->page_index >= pages) app->page_index = pages - 1;
    if (app->page_index < 0) app->page_index = 0;
    app->page_count = pages;
    gal_text_wrap_page(text, starts[app->page_index], ends[app->page_index], units_per_line(app),
                       lines_per_page(app), app->page_text, sizeof(app->page_text));
    return true;
}

static void app_history_push(gal_app_t *app, uint32_t text_off)
{
    if (app->history_count > 0 && app->history_off[app->history_count - 1] == text_off) {
        return;
    }
    if (app->history_count >= GAL_HISTORY_ROWS) {
        memmove(&app->history_off[0], &app->history_off[1],
                sizeof(app->history_off[0]) * (GAL_HISTORY_ROWS - 1));
        memmove(&app->history_node[0], &app->history_node[1],
                sizeof(app->history_node[0]) * (GAL_HISTORY_ROWS - 1));
        app->history_count = GAL_HISTORY_ROWS - 1;
    }
    app->history_off[app->history_count] = text_off;
    app->history_node[app->history_count] = app->vm.node;
    app->history_count++;
}

static void app_status(gal_app_t *app)
{
    if (app->fast_forward) {
        gal_ui_set_status(&app->ui, "快进");
    } else if (app->auto_mode) {
        gal_ui_set_status(&app->ui, "自动");
    } else {
        gal_ui_set_status(&app->ui, "");
    }
}

static bool app_render_stage(gal_app_t *app)
{
    const gal_frame_t *f = current_frame(app);
    gal_media_stage_t *stage = NULL;
    if (f && app->pack.has_media) {
        stage = gal_media_stage(&app->pack, f->bg, f->art);
    }
    gal_ui_set_stage(&app->ui, stage, str_at(app, app->loc.title_off));
    app->media_fault = app->pack.has_media && stage == NULL;
    if (app->media_fault) {
        gal_metrics_note_fault("media decode failed (stage)");
        return false;
    }
    return true;
}

// 音乐生命周期与上游 index.ux 一致：封面与由封面直接进入的二级界面放标题曲；
// 正文/阅读菜单静音；OP 播放期间放 OP 曲。
// 返回 false 表示“需要静音但停止/释放失败”。调用方必须可见地停下，
// 不能继续解压/解码或推进剧情。
static bool app_sync_music(gal_app_t *app)
{
    if (app->audio_fault) {
        (void)gal_music_stop();
        return !(app->page == GAL_PAGE_GAME || app->page == GAL_PAGE_CHOICE ||
                 app->page == GAL_PAGE_OP);
    }
    if (!app->settings.sound) {
        return gal_music_stop();
    }
    switch (app->page) {
    case GAL_PAGE_CG_VIEW:
    case GAL_PAGE_TITLE:
    case GAL_PAGE_LIST:
        if (app->page == GAL_PAGE_LIST && app->list_kind == GAL_LIST_MUSIC) {
            // 音乐鉴赏不自动起播：只有用户显式点选才播放，离开即停。
            if (app->music_preview) return true;
            return gal_music_stop();
        }
        if ((app->page == GAL_PAGE_CG_VIEW ||
             (app->page == GAL_PAGE_LIST && app->list_kind == GAL_LIST_CG)) &&
            gal_music_requested_track() == GAL_MUSIC_TITLE) {
            app->music_preview = false;
            app->music_playing_announced = false;
            return true;
        }
        app->music_preview = false;
        app->music_playing_announced = false;
        if (gal_music_fault()) {
            app_audio_fault_state(app);
            return true;   // 标题/列表保持可用，但明确静音并显示故障
        }
        gal_music_play(GAL_MUSIC_TITLE);
        return true;
    case GAL_PAGE_OP:
        if (gal_music_fault()) {
            app_audio_fault_state(app);
            return false;
        }
        gal_music_play(GAL_MUSIC_OPENING);
        return true;
    default:
        if (gal_music_fault()) {
            app_audio_fault_state(app);
            return false;
        }
        return gal_music_stop();
    }
}

static void app_render_frame(gal_app_t *app)
{
    // 先停标题曲并等 worker 真正释放解码器，再做正文解压/舞台解码。
    // 顺序反了会把 Opus(17,860 B) 与 inflate/JPEG 叠加到同一个峰值。
    app->page = GAL_PAGE_GAME;
    gal_ui_show_page(&app->ui, GAL_PAGE_GAME);
    if (!app_sync_music(app)) {
        app_fail(app, "音频停止失败：已暂停阅读，请返回封面重试");
        return;
    }

    const gal_frame_t *f = current_frame(app);
    if (!f) {
        app_fail(app, "剧情帧下标无效，已停止推进");
        return;
    }
    if (f->text_off == GAL_FRAME_CONTROL) {
        // 空 CTD 行对应的控制/演出帧：执行本帧 stage，正文留空并等待按键。
        app->text_unresolved = false;
        app->page_index = 0;
        app->page_count = 1;
        app->page_text[0] = 0;
        if (!app_render_stage(app)) {
            app_fail(app, "控制帧图像解码失败（内容包损坏）；已停止推进");
            return;
        }
        gal_ui_set_text(&app->ui, "", 0);
        app_status(app);
        if (!app->auto_mode && !app->fast_forward) gal_ui_set_status(&app->ui, "场景");
        app->auto_wait_ms = auto_wait_for(app->settings.auto_speed, 0);
        app->auto_accum_ms = 0;
        if (app->vm.progression == GAL_PROG_STORY) app_progress_store(app);
        return;
    }
    const char *text = gal_pack_text_at(&app->pack, f->text_off);
    app->text_unresolved = false;
    if (gal_pack_text_result(&app->pack) == GAL_TEXT_DECODE_FAILED) {
        // 解码失败不能当空串继续：可见报错、停住、不写历史/进度。
        app->media_fault = true;
        app_fail(app, "正文解码失败（内容包损坏）；已停止推进");
        return;
    }
    if (gal_text_unresolved(text)) {
        char msg[192];
        app->text_unresolved = true;
        app->media_fault = true;
        snprintf(msg, sizeof(msg), "正文引用未解析（节点 %u 帧 %u），已停止推进",
                 (unsigned)app->loc.node, (unsigned)app->loc.index);
        app_fail(app, msg);
        return;
    }
    if (!app_compose_page(app)) {
        app->media_fault = true;
        if (app->text_unresolved) {
            char msg[192];
            snprintf(msg, sizeof(msg), "正文引用未解析（节点 %u 帧 %u），已停止推进",
                     (unsigned)app->loc.node, (unsigned)app->loc.index);
            app_fail(app, msg);
        } else {
            app_fail(app, "正文解码失败（内容包损坏）；已停止推进");
        }
        return;
    }
    if (!app_render_stage(app)) {
        // 真正的舞台/立绘解码失败：提交前失败，调用方用 tx 回滚，不写历史/进度。
        app_fail(app, "图像解码失败（内容包损坏）；已停止推进");
        return;
    }
    app_history_push(app, f->text_off);
    gal_ui_set_text(&app->ui, app->page_text, app->settings.text_speed ? 30u : 0u);
    if ((++app->frames_shown % 512u) == 0u || app->frames_shown == 1u) {
        gal_metrics_note_phase("reading");
    }
    app->auto_wait_ms = auto_wait_for(app->settings.auto_speed, gal_text_count(text));
    app->auto_accum_ms = 0;
    app_status(app);
    if (app->vm.progression == GAL_PROG_STORY) {
        app_progress_store(app);
    }
}

static void app_render_choice(gal_app_t *app)
{
    static char labels[GAL_VM_VISIBLE_MAX][GAL_LABEL_CAP];
    static const char *ptrs[GAL_VM_VISIBLE_MAX];
    for (int i = 0; i < app->loc.visible_count && i < GAL_VM_VISIBLE_MAX; i++) {
        gal_opt_t o;
        if (!gal_opt_at(&app->pack.t, app->loc.visible[i], &o)) {
            snprintf(labels[i], GAL_LABEL_CAP, "（选项数据损坏）");
        } else {
            snprintf(labels[i], GAL_LABEL_CAP, "%s", gal_pack_str(&app->pack, o.text_off));
            if (gal_text_unresolved(labels[i])) {
                app->media_fault = true;
                app_fail(app, "选项引用未解析，已停止推进");
                return;
            }
        }
        ptrs[i] = labels[i];
    }
    if (app->sel >= app->loc.visible_count) app->sel = app->loc.visible_count - 1;
    if (app->sel < 0) app->sel = 0;
    char prompt[GAL_LABEL_CAP];
    snprintf(prompt, sizeof(prompt), "%s · 共 %d 项", str_at(app, app->loc.title_off),
             app->loc.visible_count);
    gal_ui_set_choice(&app->ui, prompt, ptrs, app->loc.visible_count, app->sel);
    if (!app_render_stage(app)) {
        app_fail(app, "图像解码失败（内容包损坏）；已停止推进");
        return;
    }
    app_status(app);
    gal_ui_show_page(&app->ui, GAL_PAGE_CHOICE);
    app->page = GAL_PAGE_CHOICE;
    if (!app_sync_music(app)) app_fail(app, "音频失败：已停止，未推进剧情");
}

static void app_show_ending(gal_app_t *app)
{
    char title[GAL_LABEL_CAP];
    snprintf(title, sizeof(title), "%s · 阅读完毕", str_at(app, app->loc.title_off));
    gal_ui_set_ending(&app->ui, title, "可返回封面继续主线、番外或推理篇");
    gal_ui_show_page(&app->ui, GAL_PAGE_ENDING);
    app->page = GAL_PAGE_ENDING;
    app_status(app);
}

static void app_render_loc(gal_app_t *app)
{
    app->page_index = 0;
    switch (app->loc.kind) {
    case GAL_LOC_FRAME:
        app_render_frame(app);
        break;
    case GAL_LOC_CHOICE:
        app->sel = 0;
        app_render_choice(app);
        break;
    case GAL_LOC_OP:
        app_op_start(app, false);
        break;
    default:
        app_progress_write(app);
        app_show_ending(app);
        break;
    }
}

static bool app_locate(gal_app_t *app)
{
    if (!gal_vm_locate(&app->pack.t, &app->vm, &app->clear, &app->loc)) {
        app_fail(app, "剧情数据损坏，已停止推进");
        return false;
    }
    return true;
}

// ---------------------------------------------------------------- 推进

static void app_stop_auto(gal_app_t *app)
{
    if (!app->auto_mode && !app->fast_forward) return;
    app->auto_mode = false;
    app->fast_forward = false;
    app->ff_accum_ms = 0;
    app->auto_accum_ms = 0;
    app_status(app);
}

static void app_advance_line(gal_app_t *app)
{
    if (!app->vm_ready || app->media_fault) return;
    // 完整 live 快照（VM 含 bounded history、clear、loc、分页、历史）：
    // 正文解码失败时整体回滚，不能用 gal_vm_restore 清掉旧历史。
    if (!tx_begin(app)) {
        app->media_fault = true;
        app_fail(app, "内存不足：无法保存阅读状态");
        return;
    }
    gal_loc_t out;
    if (!gal_vm_advance(&app->pack.t, &app->vm, &app->clear, &out)) {
        app_fail(app, "剧情连接缺失，已停止推进");
        return;
    }
    app->loc = out;
    app->page_index = 0;
    if (out.kind == GAL_LOC_FRAME) {
        app_render_frame(app);
        if (app->page == GAL_PAGE_ERROR) {
            tx_rollback(app);   // 错误页保留，数据状态整体回到推进前
        }
    } else if (out.kind == GAL_LOC_CHOICE) {
        app_stop_auto(app);
        app->sel = 0;
        app_render_choice(app);
    } else if (out.kind == GAL_LOC_OP) {
        app_stop_auto(app);
        app_render_loc(app);
    } else {
        app_stop_auto(app);
        app_progress_write(app);
        app_show_ending(app);
    }
}

static void app_advance_press(gal_app_t *app)
{
    if (app->page != GAL_PAGE_GAME) return;
    if (app->media_fault) {
        set_notice(app, "图像解码失败，先修复内容包");
        return;
    }
    // 契约：打字中按 OK/上/下，同一次按键先补全当前页，然后立刻进入下一页/下一句，
    // 不做“第一次只补全”的吞键。补全后仍按 页→句 推进一次。
    if (gal_ui_typing(&app->ui)) {
        gal_ui_reveal_all(&app->ui);
        app->auto_accum_ms = 0;
    }
    if (app->page_index + 1 < app->page_count) {
        if (!tx_begin(app)) {
            app->media_fault = true;
            app_fail(app, "内存不足：无法保存阅读状态");
            return;
        }
        app->page_index++;
        if (!app_compose_page(app)) {
            // 翻页失败：整体回滚，停 auto/FF，可见报错。
            tx_rollback(app);
            app->auto_mode = false;
            app->fast_forward = false;
            app->media_fault = true;
            if (app->text_unresolved) {
                char msg[192];
                snprintf(msg, sizeof(msg), "正文引用未解析（节点 %u 帧 %u），已停止推进",
                         (unsigned)app->loc.node, (unsigned)app->loc.index);
                app_fail(app, msg);
            } else {
                app_fail(app, "正文解码失败（内容包损坏）；已停止推进");
            }
            return;
        }
        gal_ui_set_text(&app->ui, app->page_text, 0);
        app->auto_accum_ms = 0;
        return;
    }
    app_advance_line(app);
}

static void app_ff_step(gal_app_t *app)
{
    if (app->page != GAL_PAGE_GAME || app->media_fault) {
        app->fast_forward = false;
        return;
    }
    if (gal_ui_typing(&app->ui)) {
        gal_ui_reveal_all(&app->ui);
    }
    app_advance_line(app);
    if (app->page != GAL_PAGE_GAME) {
        app->fast_forward = false;
        app->ff_accum_ms = 0;
    }
}

// ---------------------------------------------------------------- 列表数据

static char s_labels_buf[GAL_SAVE_SLOTS][GAL_LABEL_CAP];
static char s_values_buf[GAL_SAVE_SLOTS][GAL_LABEL_CAP];
static const char *s_labels[GAL_SAVE_SLOTS];
static const char *s_values[GAL_SAVE_SLOTS];
// CG can have up to 401 entries; only the visible rows need text storage.
static char s_cg_labels_buf[GAL_ROWS_MAX][GAL_LABEL_CAP];
static const char *s_cg_labels[GAL_ROWS_MAX];
static char s_header[GAL_LABEL_CAP];

static void list_clear(void)
{
    for (int i = 0; i < GAL_SAVE_SLOTS; i++) {
        s_labels[i] = NULL;
        s_values[i] = NULL;
    }
}

static void list_add(int i, const char *label, const char *value)
{
    if (i < 0 || i >= GAL_SAVE_SLOTS) return;
    snprintf(s_labels_buf[i], GAL_LABEL_CAP, "%s", label ? label : "");
    s_labels[i] = s_labels_buf[i];
    if (value) {
        snprintf(s_values_buf[i], GAL_LABEL_CAP, "%s", value);
        s_values[i] = s_values_buf[i];
    }
}

static int list_count(gal_app_t *app)
{
    switch (app->list_kind) {
    case GAL_LIST_MENU: return MENU_COUNT;
    case GAL_LIST_SETTINGS: return SETTINGS_COUNT;
    case GAL_LIST_SAVE:
    case GAL_LIST_LOAD: return GAL_SAVE_SLOTS;
    case GAL_LIST_GALLERY: return GALLERY_COUNT;
    case GAL_LIST_CG: return app->pack.t.gallery_count;
    case GAL_LIST_MUSIC: return 2;
    case GAL_LIST_STORY:
        if (app->story_section < 0) return SECTION_COUNT;
        if (app->story_section == 3) return WIK_STARTS_COUNT;
        {
            const uint8_t sid = SECTION_IDS[app->story_section];
            int n = 0;
            for (int i = 0; i < app->pack.t.chapter_count; i++) {
                gal_chapter_t c;
                if (gal_chapter_at(&app->pack.t, (uint16_t)i, &c) && c.section == sid) n++;
            }
            return n;
        }
    default: return 0;
    }
}

// 存档槽位必须属于当前内容包，且指向真实节点/合法帧：不做任何归一化。
static bool app_save_slot_valid(const gal_app_t *app, const gal_save_slot_t *slot)
{
    if (!slot || slot->version != GAL_SAVE_VERSION) return false;
    if (slot->pack_crc32 == 0 || slot->pack_crc32 != app->pack.body_crc32) return false;
    if (slot->progression > GAL_PROG_CHAPTER) return false;
    if (slot->node == 0xFFFFu) return false;   // NODE_END 不是可存点
    gal_node_t node;
    if (!gal_node_at(&app->pack.t, slot->node, &node)) return false;
    if (slot->section != node.section) return false;
    if (slot->index > node.frame_count) return false;
    return true;
}

static void app_build_list(gal_app_t *app)
{
    list_clear();
    const int count = list_count(app);
    switch (app->list_kind) {
    case GAL_LIST_MENU:
        snprintf(s_header, sizeof(s_header), "阅读菜单");
        for (int i = 0; i < MENU_COUNT; i++) list_add(i, MENU_ITEMS[i], NULL);
        break;
    case GAL_LIST_SETTINGS: {
        snprintf(s_header, sizeof(s_header), "环境设置");
        static const char *const theme[] = {"跟随进度", "三咲市", "星夜"};
        static const char *const auto_label[] = {"慢速", "标准", "快速"};
        char v[GAL_LABEL_CAP];
        list_add(0, SETTINGS_LABELS[0], app->settings.sound ? "开启" : "关闭");
        list_add(1, SETTINGS_LABELS[1], theme[app->settings.title_theme % 3]);
        list_add(2, SETTINGS_LABELS[2], app->settings.font_large ? "大 (20px)" : "标准 (16px)");
        list_add(3, SETTINGS_LABELS[3], app->settings.text_speed ? "逐字" : "即时");
        list_add(4, SETTINGS_LABELS[4], auto_label[app->settings.auto_speed % 3]);
        snprintf(v, sizeof(v), "%d%%", app->settings.panel_opa);
        list_add(5, SETTINGS_LABELS[5], v);
        list_add(6, SETTINGS_LABELS[6], NULL);
        break;
    }
    case GAL_LIST_SAVE:
    case GAL_LIST_LOAD:
        snprintf(s_header, sizeof(s_header), "%s · 共 30 个浮签",
                 app->list_kind == GAL_LIST_SAVE ? "贴上浮签（保存）" : "寻找浮签（读取）");
        for (int i = 0; i < GAL_SAVE_SLOTS; i++) {
            char title[32];
            snprintf(title, sizeof(title), "浮签 %02d", i + 1);
            if (app->save.valid[i] && app_save_slot_valid(app, &app->save.slots[i])) {
                list_add(i, title, app->save.slots[i].preview);
            } else if (app->save.valid[i]) {
                list_add(i, title, "不属于本内容包或已损坏");
            } else {
                list_add(i, title, "空栏位");
            }
        }
        break;
    case GAL_LIST_GALLERY:
        snprintf(s_header, sizeof(s_header), "阅览鉴赏");
        for (int i = 0; i < GALLERY_COUNT; i++) list_add(i, GALLERY_ITEMS[i], NULL);
        break;
    case GAL_LIST_CG: {
        snprintf(s_header, sizeof(s_header), "CG 鉴赏 · 共 %d 张", app->pack.t.gallery_count);
        const int top = gal_ui_list_window_top(&app->ui, count, app->sel);
        for (int i = 0; i < GAL_ROWS_MAX; i++) {
            const int idx = top + i;
            s_cg_labels[i] = NULL;
            if (idx >= count) continue;
            gal_gallery_t g;
            if (!gal_gallery_at(&app->pack.t, (uint16_t)idx, &g)) continue;
            snprintf(s_cg_labels_buf[i], GAL_LABEL_CAP, "%03d · %s", idx + 1,
                     str_at(app, g.title_off));
            s_cg_labels[i] = s_cg_labels_buf[i];
        }
        gal_ui_set_list_window(&app->ui, s_header, "", s_cg_labels, NULL, count,
                               app->sel, top);
        return;
    }
    case GAL_LIST_MUSIC:
        snprintf(s_header, sizeof(s_header), "音乐鉴赏");
        for (int i = 0; i < 2; i++) list_add(i, MUSIC_LABELS[i], MUSIC_VALUES[i]);
        break;
    case GAL_LIST_STORY:
        if (app->story_section < 0) {
            snprintf(s_header, sizeof(s_header), "篇章选择");
            for (int i = 0; i < SECTION_COUNT; i++) list_add(i, SECTION_LABELS[i], NULL);
        } else if (app->story_section == 3) {
            snprintf(s_header, sizeof(s_header), "番外 · 谁杀了知更鸟");
            for (int i = 0; i < WIK_STARTS_COUNT; i++) list_add(i, WIK_STARTS_LABELS[i], NULL);
        } else {
            const uint8_t sid = SECTION_IDS[app->story_section];
            snprintf(s_header, sizeof(s_header), "%s", SECTION_LABELS[app->story_section]);
            int n = 0;
            for (int i = 0; i < app->pack.t.chapter_count; i++) {
                gal_chapter_t c;
                if (!gal_chapter_at(&app->pack.t, (uint16_t)i, &c) || c.section != sid) continue;
                list_add(n++, str_at(app, c.title_off), NULL);
            }
        }
        break;
    default:
        break;
    }
    gal_ui_set_list(&app->ui, s_header, "", s_labels, s_values, count, app->sel);
}

// ---------------------------------------------------------------- 打开页面

// 入栈当前上下文（page + 列表种类 + 光标 + 章节分组），返回时精确恢复。
static void nav_save(gal_app_t *app)
{
    if (app->nav_depth == (int)(sizeof(app->nav) / sizeof(app->nav[0]))) {
        memmove(&app->nav[0], &app->nav[1], sizeof(app->nav[0]) * (sizeof(app->nav) / sizeof(app->nav[0]) - 1));
        app->nav_depth--;
    }
    app->nav[app->nav_depth].page = (uint8_t)app->page;
    app->nav[app->nav_depth].list_kind = (uint8_t)app->list_kind;
    app->nav[app->nav_depth].sel_kind = (uint8_t)app->sel_kind;
    app->nav[app->nav_depth].story_section = (uint8_t)(app->story_section < 0 ? 255 : app->story_section);
    app->nav[app->nav_depth].sel = (int16_t)app->sel;
    app->nav[app->nav_depth].sel_window = (int16_t)app->sel_window;
    app->nav_depth++;
}

static void app_show_history(gal_app_t *app);

static bool nav_restore(gal_app_t *app)
{
    if (app->nav_depth <= 0) return false;
    app->nav_depth--;
    app->page = (gal_page_t)app->nav[app->nav_depth].page;
    app->list_kind = (gal_list_kind_t)app->nav[app->nav_depth].list_kind;
    app->sel_kind = (gal_sel_t)app->nav[app->nav_depth].sel_kind;
    app->story_section = app->nav[app->nav_depth].story_section == 255
                               ? -1
                               : app->nav[app->nav_depth].story_section;
    app->sel = app->nav[app->nav_depth].sel;
    app->sel_window = app->nav[app->nav_depth].sel_window;
    switch (app->page) {
    case GAL_PAGE_GAME:
        app->page = GAL_PAGE_GAME;
        // 字号可能变了：按当前字体/行宽重新分页并夹取页码，再按真实速度出字。
        if (!app_compose_page(app)) {
            app->media_fault = true;
            if (app->text_unresolved) {
                char msg[192];
                snprintf(msg, sizeof(msg), "正文引用未解析（节点 %u 帧 %u），已停止推进",
                         (unsigned)app->loc.node, (unsigned)app->loc.index);
                app_fail(app, msg);
            } else {
                app_fail(app, "正文解码失败（内容包损坏）；已停止推进");
            }
            return true;
        }
        gal_ui_show_page(&app->ui, GAL_PAGE_GAME);
        if (!app_render_stage(app)) {
            app_fail(app, "图像解码失败（内容包损坏）；已停止推进");
            return true;
        }
        gal_ui_set_text(&app->ui, app->page_text,
                        app->settings.text_speed ? 30u : 0u);
        app_status(app);
        break;
    case GAL_PAGE_CHOICE:
        app_render_choice(app);
        break;
    case GAL_PAGE_LIST:
        if (app->list_kind == GAL_LIST_HISTORY) {
            app_show_history(app);
        } else {
            app_build_list(app);
            gal_ui_show_page(&app->ui, GAL_PAGE_LIST);
        }
        break;
    case GAL_PAGE_TITLE:
        app_paint_title(app);
        break;
    default:
        gal_ui_show_page(&app->ui, app->page);
        break;
    }
    if (!app_sync_music(app)) {
        app_fail(app, "音频失败：已停止，未恢复阅读");
    }
    return true;
}

// 只重绘标题：保留调用方给的光标。共享 stage canvas 可能刚被 CG/OP/阅读覆盖，
// 所以这里必须重新解标题图，不能只切 page。
static void app_paint_title(gal_app_t *app)
{
    static const char *ptrs[TITLE_MENU_COUNT];
    for (int i = 0; i < TITLE_MENU_COUNT; i++) ptrs[i] = TITLE_MENU[i];
    app->return_page = GAL_PAGE_TITLE;
    app->list_kind = GAL_LIST_MENU;
    app->sel_kind = GAL_SEL_TITLE;
    app->media_fault = false;
    app->page = GAL_PAGE_TITLE;
    uint16_t theme = 0;
    if (app->settings.title_theme == 1) theme = 0;       // 三咲市/dawn
    else if (app->settings.title_theme == 2) theme = 1;  // 星夜/night
    else theme = app->clear.clear_main ? 1 : 0;          // 跟随进度
    gal_ui_set_title_stage(&app->ui,
                           app->pack.has_media ? gal_media_title_theme(&app->pack, theme) : NULL);
    gal_ui_set_title_rows(&app->ui, "魔法使之夜", ptrs, TITLE_MENU_COUNT, app->sel);
    if (app->audio_fault) app_title_audio_notice(app);
    gal_pack_text_release(&app->pack);   // 阅读路径结束，释放解压状态
    gal_ui_show_page(&app->ui, GAL_PAGE_TITLE);
}

static void app_show_title(gal_app_t *app)
{
    app->sel = 0;
    app_paint_title(app);
    if (app->audio_fault) {
        app_title_audio_notice(app);
    } else if (!app_sync_music(app)) {
        app_fail(app, "音频失败：已停止");
    }
}
static bool app_progress_position_valid(const gal_app_t *app, const gal_progress_t *p)
{
    if (!p->valid || p->progression != GAL_PROG_STORY) return false;
    if (p->pack_version != app->pack.pack_version || p->pack_size != app->pack.size ||
        p->body_crc32 != app->pack.body_crc32) return false;
    gal_node_t n;
    if (!gal_node_at(&app->pack.t, p->node, &n)) return false;
    if (p->section != n.section) return false;
    if (p->index > n.frame_count) return false;
    return true;
}

static bool app_text_preflight(gal_app_t *app, uint32_t off)
{
    const char *text = gal_pack_text_at(&app->pack, off);
    if (gal_pack_text_result(&app->pack) == GAL_TEXT_DECODE_FAILED) return false;
    if (gal_text_unresolved(text)) return false;
    uint32_t starts[GAL_TEXT_MAX_PAGES + 1];
    uint32_t ends[GAL_TEXT_MAX_PAGES + 1];
    const int pages = gal_text_pages(text, units_per_line(app), lines_per_page(app), starts, ends,
                                     GAL_TEXT_MAX_PAGES + 1);
    if (pages < 1) return false;
    char page[GAL_TEXT_CAP];
    return gal_text_wrap_page(text, starts[0], ends[0], units_per_line(app), lines_per_page(app),
                              page, sizeof(page)) > 0;
}

// 候选位置的真实文本/分页/舞台预检：不改 live VM/历史/NVS。
static bool app_preflight_loc(gal_app_t *app, const gal_loc_t *loc)
{
    if (loc->kind == GAL_LOC_FRAME) {
        gal_node_t n;
        if (!gal_node_at(&app->pack.t, loc->node, &n)) return false;
        if (loc->index >= n.frame_count) return false;
        const gal_frame_t *f = gal_frame_at(&app->pack.t, n.first_frame + loc->index);
        if (!f) return false;
        if (f->text_off != GAL_FRAME_CONTROL && !app_text_preflight(app, f->text_off))
            return false;
        return !app->pack.has_media || gal_media_stage(&app->pack, f->bg, f->art) != NULL;
    }
    if (loc->kind == GAL_LOC_CHOICE) {
        gal_node_t n;
        if (!gal_node_at(&app->pack.t, loc->node, &n)) return false;
        for (uint8_t i = 0; i < loc->visible_count; i++) {
            gal_opt_t o;
            if (!gal_opt_at(&app->pack.t, loc->visible[i], &o)) return false;
            const char *label = gal_pack_str(&app->pack, o.text_off);
            if (!label || !label[0] || gal_text_unresolved(label)) return false;
        }
        if (app->pack.has_media && n.frame_count) {
            const gal_frame_t *f = gal_frame_at(&app->pack.t, n.first_frame);
            if (!f || !gal_media_stage(&app->pack, f->bg, f->art)) return false;
        }
    }
    return true;
}

static void app_continue_progress(gal_app_t *app)
{
    if (!app_progress_position_valid(app, &app->progress)) {
        const bool same_pack = app->progress.valid &&
                               app->progress.pack_version == app->pack.pack_version &&
                               app->progress.pack_size == app->pack.size &&
                               app->progress.body_crc32 == app->pack.body_crc32;
        set_notice(app, !app->progress.valid ? "还没有自动进度" :
                          (same_pack ? "自动进度无法读取" : "自动进度与当前内容包不匹配"));
        return;
    }
    gal_vm_t cand;
    memset(&cand, 0, sizeof(cand));
    cand.progression = app->progress.progression;
    cand.node = app->progress.node;
    cand.index = app->progress.index;
    memcpy(cand.flag, app->progress.flag, sizeof(cand.flag));
    gal_clear_t cclear = app->clear;
    gal_loc_t cloc;
    if (!gal_vm_locate(&app->pack.t, &cand, &cclear, &cloc)) {
        set_notice(app, "自动进度无法读取");
        return;
    }
    if (!app_preflight_loc(app, &cloc)) {
        set_notice(app, "自动进度无法读取（正文或图像不匹配）");
        return;
    }
    if (!tx_begin(app)) {
        app->media_fault = true;
        app_fail(app, "内存不足：无法保存阅读状态");
        return;
    }
    app->vm = cand;
    app->clear = cclear;
    app->loc = cloc;
    app->page_index = 0;
    app->vm_ready = true;
    app->history_count = 0;
    app_render_loc(app);
    if (app->page == GAL_PAGE_ERROR) {
        tx_rollback(app);
        app->page = GAL_PAGE_TITLE;
        app_paint_title(app);
        set_notice(app, "自动进度无法读取（已保留原状态）");
        if (!app_sync_music(app)) app_fail(app, "音频失败：已停止");
    }
}


static void app_open_title(gal_app_t *app)
{
    app->nav_depth = 0;   // 回封面即清空来源栈
    app_show_title(app);
}

static void app_open_menu(gal_app_t *app)
{
    nav_save(app);
    app->return_page = (app->page == GAL_PAGE_CHOICE) ? GAL_PAGE_CHOICE : GAL_PAGE_GAME;
    app->list_kind = GAL_LIST_MENU;
    app->sel_kind = GAL_SEL_MENU;
    app->sel = 0;
    app_build_list(app);
    app->page = GAL_PAGE_LIST;
    gal_ui_show_page(&app->ui, GAL_PAGE_LIST);
}

static void app_open_slots(gal_app_t *app, bool save)
{
    nav_save(app);
    app->return_page = (app->page == GAL_PAGE_GAME || app->page == GAL_PAGE_CHOICE)
                           ? app->page
                           : GAL_PAGE_TITLE;
    app->list_kind = save ? GAL_LIST_SAVE : GAL_LIST_LOAD;
    app->sel_kind = save ? GAL_SEL_SAVE : GAL_SEL_LOAD;
    app->sel = 0;
    app->overwrite_pending = false;
    app_build_list(app);
    app->page = GAL_PAGE_LIST;
    gal_ui_show_page(&app->ui, GAL_PAGE_LIST);
}

static void app_open_settings(gal_app_t *app)
{
    nav_save(app);
    app->return_page = app->page;
    app->list_kind = GAL_LIST_SETTINGS;
    app->sel_kind = GAL_SEL_SETTINGS;
    app->sel = 0;
    app_build_list(app);
    app->page = GAL_PAGE_LIST;
    gal_ui_show_page(&app->ui, GAL_PAGE_LIST);
}

static void app_open_gallery(gal_app_t *app)
{
    nav_save(app);
    app->return_page = app->page;
    app->list_kind = GAL_LIST_GALLERY;
    app->sel_kind = GAL_SEL_GALLERY;
    app->sel = 0;
    app_build_list(app);
    app->page = GAL_PAGE_LIST;
    gal_ui_show_page(&app->ui, GAL_PAGE_LIST);
}

static void app_open_cg_list(gal_app_t *app)
{
    nav_save(app);
    app->return_page = GAL_PAGE_LIST;
    app->list_kind = GAL_LIST_CG;
    app->sel_kind = GAL_SEL_CG;
    app->sel = 0;
    app_build_list(app);
    app->page = GAL_PAGE_LIST;
    gal_ui_show_page(&app->ui, GAL_PAGE_LIST);
}

static void app_open_story(gal_app_t *app, int section)
{
    nav_save(app);
    app->story_section = section;
    app->return_page = GAL_PAGE_LIST;
    app->list_kind = GAL_LIST_STORY;
    app->sel_kind = section < 0 ? GAL_SEL_STORY_SECTION : GAL_SEL_STORY_ENTRY;
    app->sel = 0;
    app_build_list(app);
    app->page = GAL_PAGE_LIST;
    gal_ui_show_page(&app->ui, GAL_PAGE_LIST);
}

static void app_show_history(gal_app_t *app)
{
    snprintf(s_header, sizeof(s_header), "历史记录 · 最近 %d 句", app->history_count);
    list_clear();
    const int n = app->history_count;
    for (int i = 0; i < n && i < GAL_SAVE_SLOTS; i++) {
        const int src = n - 1 - i;
        char line[GAL_LABEL_CAP];
        const char *body = body_at(app, app->history_off[src]);
        snprintf(line, sizeof(line), "%.70s", body ? body : "");
        list_add(i, line, NULL);
    }
    app->list_kind = GAL_LIST_HISTORY;
    app->sel_kind = GAL_SEL_HISTORY;
    gal_ui_set_list(&app->ui, s_header, "", s_labels, s_values, n, 0);
    app->page = GAL_PAGE_LIST;
    gal_ui_show_page(&app->ui, GAL_PAGE_LIST);
}

static void app_open_history(gal_app_t *app)
{
    nav_save(app);
    app->sel = 0;
    app_show_history(app);
    app->page = GAL_PAGE_LIST;
    gal_ui_show_page(&app->ui, GAL_PAGE_LIST);
}

static void app_open_music(gal_app_t *app)
{
    nav_save(app);
    app->return_page = GAL_PAGE_LIST;
    app->list_kind = GAL_LIST_MUSIC;
    app->sel_kind = GAL_SEL_MUSIC;
    app->sel = 0;
    app_build_list(app);
    app->page = GAL_PAGE_LIST;
    gal_ui_show_page(&app->ui, GAL_PAGE_LIST);
    // 音乐鉴赏不自启：进入列表必须停掉标题曲，只有显式点选才播。
    app->music_preview = false;
    app->music_playing_announced = false;
    if (app->audio_fault) {
        gal_ui_set_list_footer(&app->ui, "音频故障：音乐已停用");
    } else if (!app_sync_music(app)) {
        app_audio_fault_state(app);
        set_notice(app, "音频故障：音乐已停用");
    }
}

static void app_open_about(gal_app_t *app)
{
    nav_save(app);
    gal_ui_set_about(&app->ui, ABOUT_TEXT);
    app->return_page = app->page;
    app->sel_kind = GAL_SEL_ABOUT;
    app->page = GAL_PAGE_ABOUT;
    gal_ui_show_page(&app->ui, GAL_PAGE_ABOUT);
}

static void app_start_story(gal_app_t *app, uint16_t node, uint8_t progression)
{
    gal_vm_create(&app->vm, progression);
    app->vm.node = node;
    app->vm.index = 0;
    app->history_count = 0;
    app->vm_ready = true;
    app->fast_forward = false;
    app->auto_mode = false;
    app->ff_accum_ms = 0;
    app->auto_accum_ms = 0;
    if (!app_locate(app)) return;
    app_render_loc(app);
}

static void app_back(gal_app_t *app)
{
    // 统一按来源栈返回：来源 page/列表种类/光标原样恢复，栈空才回封面。
    // 这样 Gallery→CG、菜单→设置/历史 等路径不会互相覆盖成自循环。
    switch (app->page) {
    case GAL_PAGE_TITLE:
    case GAL_PAGE_ENDING:
        app_open_title(app);
        return;
    case GAL_PAGE_CG_VIEW:
    case GAL_PAGE_ABOUT:
    case GAL_PAGE_ERROR:
    case GAL_PAGE_OP:
    case GAL_PAGE_LIST:
    default:
        if (nav_restore(app)) return;
        app_open_title(app);
        return;
    }
}

static void app_fail(gal_app_t *app, const char *text)
{
    snprintf(app->error_text, sizeof(app->error_text), "%s", text ? text : "出现错误");
    gal_ui_set_error(&app->ui, app->error_text);
    gal_ui_show_page(&app->ui, GAL_PAGE_ERROR);
    app->page = GAL_PAGE_ERROR;
    app->fast_forward = false;
    app->auto_mode = false;
    app_status(app);
}

static void app_op_start(gal_app_t *app, bool extra)
{
    if (app->pack.meta.no_op || app->pack.op_count == 0) {
        // 无 OP 包：任何调用都视为普通推进，不播、不占状态。
        app_advance_line(app);
        return;
    }
    (void)extra;
    // 阅览入口：记下返回时的列表页与光标，播完/跳过都回到同一行，
    // 不改 VM/旗标/进度/预览/历史/槽位/自动阅读，也不写 NVS。
    if (extra) {
        app->op_return_kind = app->list_kind;
        app->op_return_sel_kind = app->sel_kind;
        app->op_return_sel = app->sel;
    }
    gal_pack_text_release(&app->pack);   // 播放期间不需要正文解压状态
    app->op_active = true;
    app->op_extra = extra;
    app->op_frame = 0;
    app->op_accum_ms = 0;
    app->op_elapsed_ms = 0;
    const uint16_t frames = gal_media_op_frames(&app->pack);
    const gal_audio_t audio = gal_pack_audio(&app->pack, GAL_MUSIC_OPENING);
    // OP 视频 789 帧 × 250 ms = 197.25 s，音频 199.16 s：按两者较大值计时，
    // 视频先放完就停在最后一帧等音频尾巴，不截断。
    const uint32_t video_ms = (uint32_t)frames * 250u;
    const uint32_t audio_ms = audio.samples / 48u;
    app->op_total_ms = video_ms > audio_ms ? video_ms : audio_ms;
    const lv_image_dsc_t *dsc = app->pack.has_media ? gal_media_op(&app->pack, 0) : NULL;
    if (!dsc) {
        app->op_failed = true;
    }
    gal_ui_set_op(&app->ui, dsc);
    app->page = GAL_PAGE_OP;
    gal_ui_show_page(&app->ui, GAL_PAGE_OP);
    if (!app_sync_music(app)) app_fail(app, "音频失败：OP 未启动");
}

static void app_op_return(gal_app_t *app)
{
    if (!app->op_extra) {
        app_advance_line(app);
        return;
    }
    // 回到阅览列表的 OP 行：重建列表数据但保留光标与过滤条件。
    app->list_kind = app->op_return_kind;
    app->sel_kind = app->op_return_sel_kind;
    app->sel = app->op_return_sel;
    app_build_list(app);
    app->page = GAL_PAGE_LIST;
    gal_ui_show_page(&app->ui, GAL_PAGE_LIST);
    if (!app_sync_music(app)) app_fail(app, "音频失败：未返回列表");
}

static void app_op_finish(gal_app_t *app)
{
    app->op_active = false;
    gal_ui_set_op(&app->ui, NULL);
    const bool stopped = gal_music_stop();
    if (!stopped) {
        gal_metrics_note_fault("OP audio stop timeout");
        if (!app->op_extra) {
            app->media_fault = true;
            app_fail(app, "音频停止失败：OP 未推进剧情");
            return;
        }
        set_notice(app, "音频停止失败，已返回列表");
    }
    if (app->op_failed) {
        app->op_failed = false;
        set_notice(app, "OP 解码失败，已停止");
        if (!app->op_extra) {
            // 剧情 OP 失败：不推进，停在原句。
            app->media_fault = true;
            app->page = GAL_PAGE_GAME;
            gal_ui_show_page(&app->ui, GAL_PAGE_GAME);
            app_render_stage(app);
            gal_ui_set_text(&app->ui, app->page_text, 0);
            return;
        }
    }
    app_op_return(app);
}

// ---------------------------------------------------------------- 按键

static void app_show_cg_view(gal_app_t *app, int idx)
{
    if (!app) return;
    const int count = app->pack.t.gallery_count;
    if (idx < 0 || idx >= count) return;
    gal_gallery_t g = {0};
    (void)gal_gallery_at(&app->pack.t, (uint16_t)idx, &g);
    gal_media_cg_t *cg = app->pack.has_media ? gal_media_cg(&app->pack, g.bg) : NULL;
    const lv_image_dsc_t *dsc = cg ? cg->image : NULL;
    char cap[GAL_LABEL_CAP];
    snprintf(cap, sizeof(cap), "%03d / %d · %s", idx + 1, count, str_at(app, g.title_off));
    gal_ui_set_cg(&app->ui, dsc, cap);
    app->sel = idx;
    if (app->nav_depth > 0 &&
        app->nav[app->nav_depth - 1].page == GAL_PAGE_LIST &&
        app->nav[app->nav_depth - 1].list_kind == GAL_LIST_CG) {
        app->nav[app->nav_depth - 1].sel = (int16_t)idx;
    }
}

static void app_move(gal_app_t *app, int delta)
{
    int count = 0;
    switch (app->page) {
    case GAL_PAGE_TITLE: count = TITLE_MENU_COUNT; break;
    case GAL_PAGE_CHOICE: count = app->loc.visible_count; break;
    case GAL_PAGE_LIST: count = list_count(app); break;
    case GAL_PAGE_CG_VIEW: count = app->pack.t.gallery_count; break;
    default: return;
    }
    if (count <= 0) return;
    const int before = app->sel;
    app->sel += delta;
    if (app->sel < 0) app->sel = 0;
    if (app->sel >= count) app->sel = count - 1;
    if (app->page == GAL_PAGE_CG_VIEW) {
        if (app->sel != before) app_show_cg_view(app, app->sel);
        return;
    }
    if (app->page == GAL_PAGE_TITLE) {
        static const char *ptrs[TITLE_MENU_COUNT];
        for (int i = 0; i < TITLE_MENU_COUNT; i++) ptrs[i] = TITLE_MENU[i];
        gal_ui_set_title_rows(&app->ui, "魔法使之夜", ptrs, TITLE_MENU_COUNT, app->sel);
    } else if (app->page == GAL_PAGE_CHOICE) {
        app_render_choice(app);
    } else if (app->list_kind == GAL_LIST_CG) {
        // Rebuild only the bounded visible window for the 401-entry CG list.
        app_build_list(app);
    } else {
        gal_ui_set_list(&app->ui, s_header, "", s_labels, s_values, count, app->sel);
    }
}

static void app_activate(gal_app_t *app)
{
    switch (app->page) {
    case GAL_PAGE_START:
        app_open_title(app);
        return;
    case GAL_PAGE_TITLE:
        switch (app->sel) {
        case 0:
            app_start_story(app, app->pack.meta.initial, GAL_PROG_STORY);
            return;
        case 1:
            app_continue_progress(app);
            return;
        case 2: app_open_slots(app, false); return;
        case 3: app_open_story(app, -1); return;
        case 4: app_open_settings(app); return;
        case 5: app_open_gallery(app); return;
        case 6: app_open_about(app); return;
        default: return;
        }
    case GAL_PAGE_GAME:
        app_advance_press(app);
        return;
    case GAL_PAGE_CHOICE: {
        if (app->media_fault) {
            set_notice(app, "图像解码失败，先修复内容包");
            return;
        }
        if (app->sel < 0 || app->sel >= app->loc.visible_count) return;
        if (!tx_begin(app)) {
            app->media_fault = true;
            app_fail(app, "内存不足：无法保存阅读状态");
            return;
        }
        gal_loc_t out;
        if (!gal_vm_choose(&app->pack.t, &app->vm, &app->clear, (uint8_t)app->sel, &out)) {
            app_fail(app, "选项状态无效，已停止推进");
            return;
        }
        app->loc = out;
        app->page_index = 0;
        if (out.kind == GAL_LOC_FRAME) {
            app_render_frame(app);
            if (app->page == GAL_PAGE_ERROR) tx_rollback(app);
        } else if (out.kind == GAL_LOC_CHOICE) {
            app->sel = 0;
            app_render_choice(app);
        } else if (out.kind == GAL_LOC_OP) {
            app_render_loc(app);
        } else {
            app_progress_write(app);
            app_show_ending(app);
        }
        return;
    }
    case GAL_PAGE_LIST:
        switch (app->list_kind) {
        case GAL_LIST_MENU:
            switch (app->sel) {
            case 0: app_back(app); return;
            case 1: app_open_slots(app, true); return;
            case 2: app_open_slots(app, false); return;
            case 3: app_open_history(app); return;
            case 4: app_open_settings(app); return;
            case 5: {
                if (!app->vm_ready) return;
                gal_loc_t out;
                if (!gal_vm_skip_chapter(&app->pack.t, &app->vm, &app->clear, &out)) {
                    set_notice(app, "本章无法跳过");
                    return;
                }
                app->loc = out;
                app->page_index = 0;
                if (out.kind == GAL_LOC_FRAME) app_render_frame(app);
                else if (out.kind == GAL_LOC_CHOICE) { app->sel = 0; app_render_choice(app); }
                else if (out.kind == GAL_LOC_OP) app_render_loc(app);
                else { app_progress_write(app); app_show_ending(app); }
                return;
            }
            case 6: app_open_title(app); return;
            default: return;
            }
        case GAL_LIST_SETTINGS:
            switch (app->sel) {
            case 0: app->settings.sound = !app->settings.sound; break;
            case 1: app->settings.title_theme = (uint8_t)((app->settings.title_theme + 1) % 3); break;
            case 2:
                app->settings.font_large = !app->settings.font_large;
                gal_ui_set_font_tier(&app->ui, app->settings.font_large);
                break;
            case 3: app->settings.text_speed = !app->settings.text_speed; break;
            case 4: app->settings.auto_speed = (uint8_t)((app->settings.auto_speed + 1) % 3); break;
            case 5:
                app->settings.panel_opa =
                    app->settings.panel_opa <= 45 ? 90 : (uint8_t)(app->settings.panel_opa - 15);
                gal_ui_set_panel_transparency(&app->ui, (uint8_t)(100 - app->settings.panel_opa));
                break;
            case 6:
                (void)gal_settings_save(&app->settings);
                app_back(app);
                return;
            default: return;
            }
            (void)gal_settings_save(&app->settings);
            app_build_list(app);
            return;
        case GAL_LIST_SAVE: {
            const int idx = app->sel;
            if (idx < 0 || idx >= GAL_SAVE_SLOTS) return;
            if (app->audio_fault || gal_music_fault()) {
                app_audio_fault_state(app);
                set_notice(app, "音频故障：未保存");
                return;
            }
            if (app->save.valid[idx] && !(app->overwrite_pending && app->pending_slot == idx)) {
                app->overwrite_pending = true;
                app->pending_slot = idx;
                set_notice(app, "再按一次 OK 覆盖该浮签");
                return;
            }
            gal_save_slot_t slot;
            memset(&slot, 0, sizeof(slot));
            slot.version = GAL_SAVE_VERSION;
            slot.progression = app->vm.progression;
            slot.node = app->vm.node;
            slot.index = app->vm.index;
            slot.section = app->loc.section;
            slot.pack_crc32 = app->pack.body_crc32;
            memcpy(slot.flag, app->vm.flag, sizeof(slot.flag));
            size_t n = strlen(app->page_text);
            if (n >= GAL_SAVE_PREVIEW) n = GAL_SAVE_PREVIEW - 1;
            slot.preview_len = (uint16_t)n;
            memcpy(slot.preview, app->page_text, n);
            if (gal_save_write(idx, &slot)) {
                app->save.slots[idx] = slot;
                app->save.valid[idx] = 1;
                app->overwrite_pending = false;
                set_notice(app, "已保存");
                app_build_list(app);
            } else {
                set_notice(app, "保存失败，未改动原浮签");
            }
            return;
        }
        case GAL_LIST_LOAD: {
            const int idx = app->sel;
            if (idx < 0 || idx >= GAL_SAVE_SLOTS) return;
            if (!app->save.valid[idx]) {
                set_notice(app, "此栏位尚无浮签");
                return;
            }
            if (!app_save_slot_valid(app, &app->save.slots[idx])) {
                set_notice(app, "此浮签不属于当前内容包或已损坏");
                return;   // 不建事务、不写 NVS、live 原样保留
            }
            // 读档先验证后提交：任何一步失败都整体回滚到读档前的 live 状态。
            if (!tx_begin(app)) {
                app->media_fault = true;
                app_fail(app, "内存不足：无法保存阅读状态");
                return;
            }
            gal_vm_checkpoint_t saved = {.node = app->save.slots[idx].node,
                                         .index = app->save.slots[idx].index,
                                         .progression = app->save.slots[idx].progression};
            memcpy(saved.flag, app->save.slots[idx].flag, sizeof(saved.flag));
            if (!gal_vm_restore(&app->vm, &saved)) {
                tx_rollback(app);
                set_notice(app, "此浮签无法读取");
                return;
            }
            app->vm_ready = true;
            if (!app_locate(app)) {
                tx_rollback(app);
                app_fail(app, "浮签定位失败，已保留原状态");
                return;
            }
            app_render_loc(app);
            if (app->page == GAL_PAGE_ERROR) {
                tx_rollback(app);
                return;
            }
            app->history_count = 0;   // 成功读档才按原设计清历史
            return;
        }
        case GAL_LIST_GALLERY:
            switch (app->sel) {
            case 0: app_open_cg_list(app); return;
            case 1: app_open_story(app, -1); return;
            case 2: app_open_music(app); return;
            case 3: app_open_about(app); return;
            default: return;
            }
        case GAL_LIST_CG: {
            const int idx = app->sel;
            if (idx < 0 || idx >= app->pack.t.gallery_count) return;
            nav_save(app);
            app_show_cg_view(app, idx);
            app->page = GAL_PAGE_CG_VIEW;
            gal_ui_show_page(&app->ui, GAL_PAGE_CG_VIEW);
            return;
        }
        case GAL_LIST_MUSIC: {
            const int track = app->sel == 0 ? GAL_MUSIC_TITLE : GAL_MUSIC_OPENING;
            if (app->audio_fault || gal_music_fault()) {
                app_audio_fault_state(app);
                app->music_preview = false;
                app->music_playing_announced = false;
                set_notice(app, "音频故障：无法播放");
                return;
            }
            if (track < 0 || track >= app->pack.audio_count) {
                set_notice(app, "此内容包没有该曲目");
                return;
            }
            if (app->music_preview) {
                const int req = gal_music_requested_track();
                if (!gal_music_stop()) {
                    app_audio_fault_state(app);
                    set_notice(app, "停止失败，音乐已停用");
                    return;
                }
                app->music_preview = false;
                app->music_playing_announced = false;
                if (req == track || req == GAL_MUSIC_NONE) {
                    set_notice(app, "已停止");
                    return;
                }
                // 切换：旧轨已在本临界区外停止，继续请求新轨。
            }
            gal_music_play(track);
            if (gal_music_fault() || gal_music_requested_track() != track) {
                app->music_preview = false;
                app->music_playing_announced = false;
                app_audio_fault_state(app);
                set_notice(app, "音频故障：无法播放");
                return;
            }
            app->music_preview = true;
            app->music_playing_announced = false;
            set_notice(app, "音频启动中…");
            return;
        }
        case GAL_LIST_STORY:
            if (app->story_section < 0) {
                app_open_story(app, app->sel);
                return;
            }
            if (app->story_section == 3) {
                app_start_story(app, app->pack.meta.wik_starts[app->sel], GAL_PROG_STORY);
                return;
            }
            {
                const uint8_t sid = SECTION_IDS[app->story_section];
                int n = 0;
                for (int i = 0; i < app->pack.t.chapter_count; i++) {
                    gal_chapter_t c;
                    if (!gal_chapter_at(&app->pack.t, (uint16_t)i, &c) || c.section != sid) continue;
                    if (n == app->sel) {
                        // 目录里的所有章节（含本篇）都是试读：不写主线自动进度/通关资格。
                        app_start_story(app, c.node, GAL_PROG_CHAPTER);
                        return;
                    }
                    n++;
                }
            }
            return;
        default:
            return;
        }
    case GAL_PAGE_CG_VIEW:
        app_back(app);
        return;
    case GAL_PAGE_OP:
        // 播放中按 OK = 跳过；播完（非活跃）则是剧情 OP 的推进。
        if (app->op_active) {
            app_op_finish(app);
        } else {
            app_advance_line(app);
        }
        return;
    case GAL_PAGE_ENDING:
    case GAL_PAGE_ABOUT:
    case GAL_PAGE_ERROR:
        app_open_title(app);
        return;
    default:
        return;
    }
}

void gal_app_key(gal_app_t *app, const gal_key_t *key)
{
    if (!key) return;
    app->idle_ms = 0;
    // 晚到的 owner fault 必须先于任何菜单/存读/推进键生效。
    if (gal_music_fault() && !app->audio_fault) {
        app_audio_fault_state(app);
        if (app->page == GAL_PAGE_ERROR) return;
    }
    if (app->notice_ms) {
        app->notice_ms = 0;
        gal_ui_set_notice(&app->ui, "");
    }
    const int b = key->btn;
    if (b < 0 || b > 2) return;

    if (key->ev == BSP_BTN_PRESS) {
        app->suppress_click[b] = false;
        app->ff_button_held = (b == BSP_BTN_UP);
        const bool list_page = (app->page == GAL_PAGE_LIST || app->page == GAL_PAGE_TITLE);
        app->list_held = list_page && (b == BSP_BTN_UP || b == BSP_BTN_DOWN);
        app->list_hold_ms = 0;
        app->list_repeat_ms = 0;
        if (app->list_held) {
            app->list_repeat_dir = (b == BSP_BTN_DOWN) ? 1 : -1;
            app->suppress_click[b] = true;   // the press already moved once
            app_move(app, app->list_repeat_dir);
        }
        return;
    }
    if (key->ev == BSP_BTN_CLICK) {
        if (app->suppress_click[b]) {
            app->suppress_click[b] = false;
            return;
        }
        if ((app->auto_mode || app->fast_forward) && app->page == GAL_PAGE_GAME) {
            app_stop_auto(app);
        }
        // 三键语义：OK 执行；上/下在列表上是移动光标，在正文页与 OK 一样推进。
        if (b != BSP_BTN_OK) {
            if (app->page == GAL_PAGE_GAME) {
                app_advance_press(app);
            } else {
                app_move(app, b == BSP_BTN_DOWN ? 1 : -1);
            }
            return;
        }
        app_activate(app);
        return;
    }
    if (key->ev == BSP_BTN_LONG) {
        app->suppress_click[b] = true;
        switch (app->page) {
        case GAL_PAGE_GAME:
        case GAL_PAGE_CHOICE:
            if (b == BSP_BTN_OK) {
                app_open_menu(app);
            } else if (b == BSP_BTN_DOWN && app->page == GAL_PAGE_GAME) {
                app->auto_mode = !app->auto_mode;
                app->auto_accum_ms = 0;
                if (app->auto_mode) gal_ui_reveal_all(&app->ui);
                app_status(app);
            } else if (b == BSP_BTN_UP && app->page == GAL_PAGE_GAME) {
                app->fast_forward = true;
                app_ff_step(app);   // 当次立即下一句
            }
            return;
        case GAL_PAGE_LIST:
        case GAL_PAGE_TITLE:
        case GAL_PAGE_ABOUT:
        case GAL_PAGE_CG_VIEW:
        case GAL_PAGE_ENDING:
        case GAL_PAGE_OP:
            if (b == BSP_BTN_OK && app->op_active) {
                app_op_finish(app);   // 长按 OK 也是跳过，回到同一入口
            } else if (b == BSP_BTN_OK) {
                app_back(app);
            }
            return;
        case GAL_PAGE_ERROR:
            if (b == BSP_BTN_OK) {
                app_back(app);
            } else {
                app->list_repeat_dir = (b == BSP_BTN_DOWN) ? 1 : -1;
                app_move(app, app->list_repeat_dir);
            }
            return;
        default:
            return;
        }
    }
    if (key->ev == BSP_BTN_RELEASE) {
        if (b == BSP_BTN_UP) {
            app->fast_forward = false;
            app->ff_button_held = false;
        }
        if (b == BSP_BTN_UP || b == BSP_BTN_DOWN) {
            app->list_held = false;
            app->list_hold_ms = 0;
            app->list_repeat_ms = 0;
        }
        app_status(app);
        return;
    }
}

// ---------------------------------------------------------------- tick

void gal_app_tick(gal_app_t *app, uint32_t elapsed_ms)
{
    app->idle_ms += elapsed_ms;

    if (gal_music_fault() && !app->audio_fault) {
        app_audio_fault_state(app);
        if (app->page == GAL_PAGE_ERROR) return;
    }

    // 受理不等于出声：首个有效 sink 成功后才把“音频启动中”改成“播放”。
    if (app->page == GAL_PAGE_LIST && app->list_kind == GAL_LIST_MUSIC && app->music_preview &&
        !app->music_playing_announced && gal_music_playing()) {
        app->music_playing_announced = true;
        set_notice(app, app->sel == 0 ? "播放：魔法使之夜" : "播放：OP");
    }

    if (app->page == GAL_PAGE_GAME && gal_ui_typing(&app->ui)) {
        if (gal_ui_typing_tick(&app->ui, elapsed_ms)) {
            app->auto_accum_ms = 0;
        }
    }

    if (app->op_active && app->page == GAL_PAGE_OP && app->op_failed) {
        // 首帧就解不出来：立刻停止并回到入口，不空转、不推进剧情。
        app_op_finish(app);
    } else if (app->op_active && app->page == GAL_PAGE_OP) {
        app->op_elapsed_ms += elapsed_ms;
        app->op_accum_ms += elapsed_ms;
        const uint16_t frames = gal_media_op_frames(&app->pack);
        while (app->op_accum_ms >= 250u && app->op_active) {
            app->op_accum_ms -= 250u;
            if (app->op_frame + 1 < frames) {
                app->op_frame++;
                const lv_image_dsc_t *dsc = gal_media_op(&app->pack, app->op_frame);
                if (!dsc) {
                    app->op_failed = true;
                    app_op_finish(app);
                    break;
                }
                gal_ui_set_op(&app->ui, dsc);
            }
            // 帧放完就停在最后一帧等音频尾巴，直到 op_total_ms。
        }
        if (app->op_active && app->op_elapsed_ms >= app->op_total_ms) {
            app_op_finish(app);
        }
    }

    if (app->fast_forward && app->page == GAL_PAGE_GAME && app->ff_button_held) {
        // 契约：长按当次先推一句；之后每个控制 tick 最多一句，不按时间累积。
        app_ff_step(app);
    }

    if (app->auto_mode && app->page == GAL_PAGE_GAME && !gal_ui_typing(&app->ui) &&
        !app->fast_forward) {
        app->auto_accum_ms += elapsed_ms;
        if (app->auto_accum_ms >= app->auto_wait_ms) {
            app->auto_accum_ms = 0;
            app_advance_press(app);
            if (app->auto_mode && gal_ui_typing(&app->ui)) {
                gal_ui_reveal_all(&app->ui);
            }
        }
    }

    if (app->list_held && (app->page == GAL_PAGE_LIST || app->page == GAL_PAGE_TITLE)) {
        app->list_hold_ms += elapsed_ms;
        app->list_repeat_ms += elapsed_ms;
        const uint32_t interval = app->list_hold_ms >= LIST_HOLD_ACCEL_MS
                                      ? LIST_REPEAT_FAST_MS
                                      : LIST_REPEAT_MS;
        while (app->list_repeat_ms >= interval) {
            app->list_repeat_ms -= interval;
            app_move(app, app->list_repeat_dir);
        }
    }

    if (app->notice_ms) {
        if (app->notice_ms <= elapsed_ms) {
            app->notice_ms = 0;
            gal_ui_set_notice(&app->ui, "");
            gal_ui_set_list_footer(&app->ui, "");
        } else {
            app->notice_ms -= elapsed_ms;
        }
    }

    app->battery_accum_ms += elapsed_ms;
    if (app->battery_accum_ms >= 30000u) {
        app->battery_accum_ms = 0;
    }
    if (app->progress_dirty && app->progress_accum_ms > 2000u) {
        app->progress_accum_ms = 0;
    }
}

uint32_t gal_app_idle_ms(const gal_app_t *app)
{
    return app->idle_ms;
}

void gal_app_flush(gal_app_t *app)
{
    if (app->vm_ready) {
        app_progress_write(app);
    }
}

void gal_app_show_sleeping(gal_app_t *app)
{
    gal_ui_set_notice(&app->ui, "即将休眠，按任意键唤醒");
    (void)app;
}

void gal_app_force_stop_latches(gal_app_t *app)
{
    app->fast_forward = false;
    app->ff_button_held = false;
    app->list_held = false;
    app->list_hold_ms = 0;
    app->list_repeat_ms = 0;
    app_status(app);
}

bool gal_app_ok(const gal_app_t *app)
{
    return app->pack.t.node_count > 0;
}

// ---------------------------------------------------------------- 初始化

extern const lv_font_t gal_cjk_16;
extern const lv_font_t gal_cjk_20;

bool gal_app_init(gal_app_t *app)
{
    memset(app, 0, sizeof(*app));
    app->battery_percent = -1;
    app->progress.version = GAL_PROGRESS_VERSION;

    gal_settings_load(&app->settings);
    gal_save_load_all(&app->save);

    gal_metrics_init(NULL, NULL);
    gal_metrics_note_phase("boot");
    char err[GAL_PACK_ERR_MSG] = {0};
    if (!gal_pack_mount(&app->pack, err, sizeof(err))) {
        if (!gal_ui_create(&app->ui, &gal_cjk_16, &gal_cjk_20)) {
            return false;
        }
        snprintf(app->error_text, sizeof(app->error_text),
                 "内容包无法读取（%.60s）；请重新烧录完整镜像", err[0] ? err : "未知原因");
        gal_ui_set_error(&app->ui, app->error_text);
        gal_ui_show_page(&app->ui, GAL_PAGE_ERROR);
        app->page = GAL_PAGE_ERROR;
        gal_metrics_note_phase("pack-error");
        ESP_LOGE("gal", "内容包未挂载: %s", err[0] ? err : "未知原因");
        return true;
    }

    gal_progress_load(&app->progress, &app->pack.t, app->pack.pack_version, app->pack.size,
                      app->pack.body_crc32);
    gal_progress_configure(&app->progress, &app->clear);
    if (!gal_ui_create(&app->ui, &gal_cjk_16, &gal_cjk_20)) {
        return false;
    }
    gal_ui_set_font_tier(&app->ui, app->settings.font_large);
    gal_ui_set_panel_transparency(&app->ui, (uint8_t)(100 - app->settings.panel_opa));
    if (!gal_music_init(&app->pack)) {
        app->audio_fault = true;   // 启动失败必须可见，不能静默假播放
        ESP_LOGW("gal", "音乐任务未启动（音频不可用）");
    }
    app->tx = calloc(1, sizeof(gal_tx_t));
    app->tx_live = app->tx != NULL;
    if (!app->tx_live) {
        gal_metrics_note_fault("oom: live-state snapshot");
        ESP_LOGE("gal", "live-state snapshot allocation failed");
    }
    gal_metrics_note_phase("pack-mounted");
    gal_ui_set_brand(&app->ui, "魔法使之夜", "WITCH ON THE HOLY NIGHT");
    gal_ui_set_start_hint(&app->ui, "按 OK 开始");
    app->page = GAL_PAGE_START;
    gal_ui_show_page(&app->ui, GAL_PAGE_START);
    gal_metrics_note_phase("ready");
    return true;
}
