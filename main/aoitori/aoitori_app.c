// main/aoitori/aoitori_app.c —— 阅读状态机、存读档、鉴赏与 OP。
#include "aoitori_app.h"

#include "aoitori_audio.h"
#include "aoitori_gfx.h"
#include "aoitori_store.h"
#include "aoitori_text.h"
#include "aoitori_ui.h"

#include "bsp_button.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "lvgl.h"

#include <stdio.h>

LV_FONT_DECLARE(gal_cjk_16);
LV_FONT_DECLARE(gal_cjk_20);
#include <string.h>

static const char *TAG = "aoiapp";

typedef enum {
    PAGE_TITLE = 0,
    PAGE_READ,
    PAGE_CHOICE,
    PAGE_MENU,
    PAGE_SAVE,
    PAGE_LOAD,
    PAGE_SETTINGS,
    PAGE_HISTORY,
    PAGE_GALLERY,
    PAGE_CG_LIST,
    PAGE_CG_VIEW,
    PAGE_CHAPTERS,
    PAGE_MUSIC,
    PAGE_OP,
    PAGE_ENDING,
    PAGE_ABOUT,
    PAGE_FAULT,
} page_t;

typedef struct {
    char speaker[24];
    char text[128];
} hist_t;

typedef enum {
    SAVE_SKIPPED = 0,
    SAVE_OK,
    SAVE_FAILED,
} save_result_t;

typedef struct {
    aoi_pack_t *pk;
    aoi_ui_t ui;
    aoi_settings_t settings;
    uint16_t unlock;
    page_t page;
    page_t back;
    uint32_t frame;
    uint16_t node;
    uint16_t chunk;
    bool preview;
    bool auto_on;
    bool ff;
    bool typing;
    bool page_done;
    uint32_t last_activity_ms;
    uint32_t auto_accum;
    uint32_t type_accum;
    uint32_t save_accum;
    size_t page_start;
    size_t page_next;
    char speaker[64];
    char body[384];
    char page_text[384];
    char shown[384];
    size_t shown_len;
    uint16_t cur_visual;
    hist_t hist[24];
    uint8_t hist_count;
    uint8_t hist_head;
    uint8_t hist_offset;
    uint8_t list_cursor;
    uint8_t list_top;
    uint8_t list_count;
    uint8_t choice_cursor;
    uint8_t slot_cursor;
    bool save_mode;
    uint8_t cg_group;
    uint16_t cg_variant;
    uint8_t chapter_cursor;
    uint8_t chapter_top;
    bool chapter_hscene;
    uint8_t chapter_count;
    uint16_t chapter_nodes[128];
    uint8_t music_cursor;
    uint8_t title_cursor;
    uint8_t title_rows;
    bool title_true;
    bool visual_ready;
    uint16_t title_image;
    int op_frame;
    int64_t op_start_us;
    bool op_playing;
    bool op_audio_ok;
    char fault[96];
    uint32_t suppress_until[3];
    uint32_t last_save_ms;          // last successful progress commit
    uint32_t last_save_attempt_ms;  // last attempted commit (success or failure)
    aoi_store_status_t last_store_status;
} app_t;

static app_t s_app;

static uint32_t now_ms(void) { return (uint32_t)(esp_timer_get_time() / 1000); }

static const char *node_str(uint32_t off) { return aoi_pack_str(s_app.pk, off); }

static void copy_chars(char *dst, size_t cap, const char *src, size_t chars)
{
    if (!dst || !cap) return;
    size_t used = 0, n = 0;
    if (src) {
        while (src[n] && used + 1 < cap && chars) {
            size_t l = aoi_utf8_len(src + n, strlen(src + n));
            if (used + l + 1 > cap) break;
            memcpy(dst + used, src + n, l);
            used += l;
            n += l;
            --chars;
        }
    }
    dst[used] = 0;
}

static const aoi_node_t *node_ptr(void) { return aoi_pack_node(s_app.pk, s_app.node); }

static bool save_matches_pack(const aoi_save_t *sv)
{
    if (!sv || !s_app.pk || !s_app.pk->valid) return false;
    if (sv->pack_id != s_app.pk->pack_id || sv->pack_bytes != s_app.pk->total)
        return false;
    if (sv->font_size != 16 && sv->font_size != 20) return false;
    if (sv->page_start > 384 || sv->frame >= s_app.pk->meta->frame_count)
        return false;
    uint16_t chunk = 0, node = 0;
    if (!aoi_pack_node_for_frame(s_app.pk, sv->frame, &chunk, &node))
        return false;
    if (chunk != sv->chunk || node != sv->node) return false;
    if (sv->node >= s_app.pk->meta->node_count ||
        sv->chunk >= s_app.pk->meta->chunk_count) return false;
    return true;
}

static uint32_t glyph_width(void *ctx, uint32_t cp)
{
    const lv_font_t *font = (const lv_font_t *)ctx;
    lv_font_glyph_dsc_t d;
    if (lv_font_get_glyph_dsc(font, &d, cp, 0) && d.adv_w) {
        // The public LVGL glyph descriptor already reports integer pixels;
        // only the generated font's private table uses 1/16-pixel advances.
        return d.adv_w;
    }
    return font ? (uint32_t)font->line_height : 16u;
}

static const lv_font_t *body_font(void)
{
    return s_app.settings.font_size == 20 ? &gal_cjk_20 : &gal_cjk_16;
}

static void hist_add(const char *speaker, const char *body)
{
    hist_t *h = &s_app.hist[s_app.hist_head];
    copy_chars(h->speaker, sizeof(h->speaker), speaker, 6);
    copy_chars(h->text, sizeof(h->text), body, 36);
    s_app.hist_head = (uint8_t)((s_app.hist_head + 1) % 24);
    if (s_app.hist_count < 24) s_app.hist_count++;
}

static void apply_unlock(uint16_t bits)
{
    if (s_app.preview || !bits) return;
    const uint16_t next = (uint16_t)(s_app.unlock | bits);
    if (next != s_app.unlock) {
        s_app.unlock = next;
        (void)aoi_store_save_unlock(next);
    }
}

static bool true_open(void)
{
    return (s_app.unlock & AOI_UNLOCK_TRUE_OPEN) == AOI_UNLOCK_TRUE_OPEN;
}

static uint16_t choose_title_image(void)
{
    const aoi_meta_t *m = s_app.pk->meta;
    uint16_t want = m->title01;
    if (true_open()) want = m->title03;
    else if (s_app.unlock & AOI_UNLOCK_TITLE02) want = m->title02;
    switch (s_app.settings.title_bg) {
    case 1: if (m->title01 != AOI_NONE16) want = m->title01; break;
    case 2: if ((s_app.unlock & AOI_UNLOCK_TITLE02) && m->title02 != AOI_NONE16) want = m->title02; break;
    case 3: if (true_open() && m->title03 != AOI_NONE16) want = m->title03; break;
    default: break;
    }
    return want;
}

static bool play_title_audio(void)
{
    if (!s_app.settings.bgm) return true;
    if (!s_app.pk || !s_app.pk->valid) return false;
    const int track = (s_app.title_image == s_app.pk->meta->title03) ? AOI_AUDIO_TRUE
                                                                   : AOI_AUDIO_TITLE;
    return aoi_audio_play(track, true);
}

static bool stop_audio(void)
{
    if (aoi_audio_stop()) return true;
    snprintf(s_app.fault, sizeof(s_app.fault), "%s", "音乐停止超时");
    s_app.page = PAGE_FAULT;
    s_app.auto_on = false;
    s_app.ff = false;
    s_app.visual_ready = false;
    aoi_ui_show_fault(&s_app.ui, s_app.fault);
    return false;
}

static void build_title_rows(aoi_row_t *rows, uint8_t *count, uint8_t *cursor)
{
    uint8_t n = 0;
    rows[n++] = (aoi_row_t){"开始游戏", NULL, true};
    if (true_open()) rows[n++] = (aoi_row_t){"明里篇", NULL, true};
    aoi_save_t prog;
    const bool has_progress = aoi_store_load_progress(&prog) && save_matches_pack(&prog);
    rows[n++] = (aoi_row_t){"继续游戏", NULL, has_progress};
    bool any = false;
    for (uint8_t i = 0; i < 3; ++i) {
        aoi_save_t s;
        if (aoi_store_load_slot(i, &s) && save_matches_pack(&s)) any = true;
    }
    rows[n++] = (aoi_row_t){"读取进度", NULL, any};
    rows[n++] = (aoi_row_t){"鉴赏模式", NULL, true};
    rows[n++] = (aoi_row_t){"系统设定", NULL, true};
    rows[n++] = (aoi_row_t){"关于", NULL, true};
    if (*cursor >= n) *cursor = 0;
    *count = n;
}

static void show_fault(const char *msg);

static void draw_title_menu(void)
{
    if (!s_app.pk || !s_app.pk->valid) return;
    aoi_row_t rows[8];
    uint8_t count = 0, cursor = s_app.title_cursor;
    build_title_rows(rows, &count, &cursor);
    s_app.title_cursor = cursor;
    s_app.title_rows = count;
    aoi_ui_show_title(&s_app.ui, "青鸟", rows, count, cursor,
                      "UP/DOWN 选择 · OK 确认 · 长按 OK 返回");
}

static void show_title(void)
{
    if (!stop_audio()) return;
    // Fault is latched until the app consumes it. Only this explicit
    // recovery point clears it; stop_audio itself never hides a late fault.
    aoi_audio_clear_fault();
    if (!s_app.pk || !s_app.pk->valid) {
        show_fault("内容包缺失");
        return;
    }
    s_app.page = PAGE_TITLE;
    s_app.back = PAGE_TITLE;
    s_app.preview = false;
    s_app.auto_on = false;
    s_app.ff = false;
    s_app.visual_ready = false;
    s_app.title_image = choose_title_image();
    char err[96];
    if (!aoi_gfx_show_image_at(s_app.pk, s_app.title_image, 0, 0, 160, 180, err, sizeof(err))) {
        show_fault(err);
        return;
    }
    if (!play_title_audio()) {
        show_fault("音乐播放失败");
        return;
    }
    draw_title_menu();
}

static void show_fault(const char *msg)
{
    snprintf(s_app.fault, sizeof(s_app.fault), "%s", msg ? msg : "未知错误");
    aoi_ui_show_fault(&s_app.ui, s_app.fault);
    s_app.page = PAGE_FAULT;
    s_app.auto_on = false;
    s_app.ff = false;
    s_app.visual_ready = false;
    s_app.op_playing = false;
    s_app.op_start_us = 0;
    aoi_gfx_invalidate();
    stop_audio();
}

static bool paginate_text_font(const char *body, size_t start, uint8_t font_size,
                               char *page, size_t cap, size_t *next, bool *done,
                               size_t *page_len)
{
    const char layout_lines = font_size == 20 ? 2 : 3;
    const lv_font_t *font = font_size == 20 ? &gal_cjk_20 : &gal_cjk_16;
    aoi_layout_t lay = {304, (uint16_t)layout_lines, 16};
    bool d = false;
    size_t n = start;
    const size_t got = aoi_text_page(body, start, &lay, glyph_width, (void *)font,
                                     page, cap, &n, &d);
    if (!got && !d) return false;
    *next = n;
    *done = d;
    if (page_len) *page_len = got;
    return true;
}

static bool paginate_text(const char *body, size_t start, char *page, size_t cap,
                          size_t *next, bool *done, size_t *page_len)
{
    return paginate_text_font(body, start, s_app.settings.font_size, page, cap,
                              next, done, page_len);
}

static bool anchor_valid(const char *body, size_t anchor, uint8_t font_size)
{
    if (!body || (font_size != 16 && font_size != 20)) return false;
    const size_t len = strlen(body);
    if (anchor > len) return false;
    size_t p = 0;
    while (p < anchor) {
        const size_t n = aoi_utf8_len(body + p, len - p);
        if (!n || p + n > anchor) return false;
        p += n;
    }
    if (p != anchor) return false;
    if (anchor == 0) return true;
    char page[384];
    size_t start = 0;
    for (;;) {
        size_t next = start;
        bool done = false;
        if (!paginate_text_font(body, start, font_size, page, sizeof(page),
                                &next, &done, NULL)) return false;
        if (next == anchor) return true;
        if (done || next <= start || next > anchor) return false;
        start = next;
    }
}

static bool save_candidate_ok(const aoi_save_t *sv)
{
    if (!save_matches_pack(sv)) return false;
    char speaker[64], body[384];
    if (!aoi_pack_text(s_app.pk, sv->frame, speaker, sizeof(speaker),
                       body, sizeof(body))) return false;
    return anchor_valid(body, sv->page_start, sv->font_size);
}

static bool build_page(void)
{
    char page[sizeof(s_app.page_text)];
    size_t next = s_app.page_start;
    bool done = false;
    size_t page_len = 0;
    if (!paginate_text(s_app.body, s_app.page_start, page, sizeof(page),
                       &next, &done, &page_len)) return false;
    s_app.page_next = next;
    s_app.page_done = done;
    snprintf(s_app.page_text, sizeof(s_app.page_text), "%s", page);
    s_app.shown_len = 0;
    s_app.shown[0] = 0;
    if (s_app.settings.text_speed == 0 || s_app.ff) {
        snprintf(s_app.shown, sizeof(s_app.shown), "%s", s_app.page_text);
        s_app.shown_len = strlen(s_app.shown);
        s_app.typing = false;
    } else {
        s_app.typing = page_len > 0;
    }
    s_app.auto_accum = 0;
    s_app.type_accum = 0;
    aoi_ui_reading(&s_app.ui, s_app.speaker, s_app.shown, s_app.auto_on);
    return true;
}

static const char *preview_snippet(void)
{
    static char buf[200];
    char b[96];
    copy_chars(b, sizeof(b), s_app.body, 26);
    snprintf(buf, sizeof(buf), "%s%s", s_app.speaker[0] ? s_app.speaker : "", b);
    return buf;
}

static const char *save_error_text(aoi_store_status_t st)
{
    switch (st) {
    case AOI_STORE_ERR_SET:
    case AOI_STORE_ERR_OPEN:
    case AOI_STORE_ERR_INVALID:
        return "未提交";
    case AOI_STORE_ERR_COMMIT:
        return "提交结果未知";
    case AOI_STORE_ERR_READBACK_QUERY:
    case AOI_STORE_ERR_READBACK_LENGTH:
    case AOI_STORE_ERR_READBACK_DATA:
    case AOI_STORE_ERR_READBACK_COMPARE:
        return "已提交但读回校验失败";
    default:
        return "保存失败";
    }
}

static save_result_t write_progress(bool force, aoi_store_status_t *status_out)
{
    if (status_out) *status_out = AOI_STORE_OK;
    if (s_app.preview || !s_app.pk || !s_app.pk->valid) return SAVE_SKIPPED;
    if (s_app.page != PAGE_READ && s_app.page != PAGE_MENU &&
        s_app.page != PAGE_CHOICE && s_app.page != PAGE_ENDING) return SAVE_SKIPPED;
    if (!anchor_valid(s_app.body, s_app.page_start, s_app.settings.font_size)) {
        s_app.last_store_status = AOI_STORE_ERR_INVALID;
        if (status_out) *status_out = AOI_STORE_ERR_INVALID;
        return SAVE_FAILED;
    }
    const uint32_t ms = now_ms();
    if (!force && ms - s_app.last_save_attempt_ms < 2000) return SAVE_SKIPPED;
    s_app.last_save_attempt_ms = ms;

    aoi_save_t sv;
    memset(&sv, 0, sizeof(sv));
    sv.pack_id = s_app.pk->pack_id;
    sv.pack_bytes = s_app.pk->total;
    sv.frame = s_app.frame;
    sv.node = s_app.node;
    sv.chunk = s_app.chunk;
    sv.flags = s_app.unlock;
    sv.page_start = (uint16_t)s_app.page_start;
    sv.font_size = s_app.settings.font_size;
    sv.stamp = ms;
    const aoi_node_t *n = node_ptr();
    if (n) {
        snprintf(sv.title, sizeof(sv.title), "%s", node_str(n->title_off));
        snprintf(sv.preview, sizeof(sv.preview), "%s", preview_snippet());
    }
    const aoi_store_status_t st = aoi_store_save_progress_status(&sv);
    s_app.last_store_status = st;
    if (status_out) *status_out = st;
    if (st != AOI_STORE_OK) return SAVE_FAILED;
    s_app.last_save_ms = ms;
    return SAVE_OK;
}


static bool load_frame(uint32_t frame, bool preview);
static bool load_frame_restore(const aoi_save_t *sv, char *err, size_t cap);

static bool finish_node(void)
{
    const aoi_node_t *n = node_ptr();
    if (!n) {
        show_fault("当前章节不存在");
        return false;
    }
    if (s_app.preview) {
        s_app.page = PAGE_ENDING;
        aoi_ui_show_bottom(&s_app.ui, "试读结束", "本次试读不写入进度/解锁。长按 OK 返回章节。");
        s_app.auto_on = false;
        s_app.ff = false;
        if (!stop_audio()) return false;
        return true;
    }
    if (n->choice_count) {
        s_app.page = PAGE_CHOICE;
        s_app.choice_cursor = 0;
        s_app.auto_on = false;
        s_app.ff = false;
        aoi_row_t rows[8];
        uint8_t count = 0;
        for (uint8_t i = 0; i < n->choice_count && i < 8; ++i) {
            const aoi_choice_t *c = aoi_pack_choice(s_app.pk, (uint16_t)(n->choice_first + i));
            rows[count++] = (aoi_row_t){c ? node_str(c->label_off) : "?", NULL, true};
        }
        aoi_ui_show_list(&s_app.ui, "分支选择", rows, count, s_app.choice_cursor,
                         "UP/DOWN 选择 · OK 确认 · 长按 OK 返回正文");
        return true;
    }
    if (n->next_node != AOI_NONE16) {
        const aoi_node_t *next = aoi_pack_node(s_app.pk, n->next_node);
        if (!next) {
            show_fault("下一章节不存在");
            return false;
        }
        return load_frame(next->first_frame, false);
    }
    s_app.auto_on = false;
    s_app.ff = false;
    if (!stop_audio()) return false;
    const uint16_t old_visual = s_app.cur_visual;
    const bool had_visual = s_app.visual_ready;
    char err[96] = {0};
    if (n->ending_img != AOI_NONE16) {
        if (!aoi_gfx_show_image(s_app.pk, n->ending_img, err, sizeof(err))) {
            // Do not leave a blank/invalid frame or claim completion. Restore
            // the last visible reading scene when it is available.
            if (had_visual) {
                char restore_err[96];
                if (!aoi_gfx_show_visual(s_app.pk, old_visual,
                                         restore_err, sizeof(restore_err)))
                    s_app.visual_ready = false;
            }
            s_app.page = PAGE_READ;
            aoi_ui_show_bottom(&s_app.ui, "结局画面失败",
                               err[0] ? err : "结局图片无法解码");
            return false;
        }
    }
    aoi_store_status_t st = AOI_STORE_OK;
    if (write_progress(true, &st) != SAVE_OK) {
        // A failed save must not turn the ending into a green success. Restore
        // the old visible scene and leave the live reading state in place so
        // the same ending can be retried.
        if (n->ending_img != AOI_NONE16 && had_visual) {
            char restore_err[96];
            if (!aoi_gfx_show_visual(s_app.pk, old_visual,
                                     restore_err, sizeof(restore_err)))
                s_app.visual_ready = false;
        }
        s_app.page = PAGE_READ;
        char msg[160];
        snprintf(msg, sizeof(msg), "%s · 结局未保存：%s",
                 node_str(n->route_off), save_error_text(st));
        aoi_ui_show_bottom(&s_app.ui, "进度保存失败", msg);
        return false;
    }
    s_app.page = PAGE_ENDING;
    char msg[160];
    snprintf(msg, sizeof(msg), "%s · 完结。进度已保存。", node_str(n->route_off));
    aoi_ui_show_bottom(&s_app.ui, node_str(n->title_off), msg);
    return true;
}

static bool load_frame_core(uint32_t frame, bool preview, size_t anchor,
                            uint8_t font_size, const aoi_save_t *expect,
                            bool report, char *err, size_t err_cap)
{
    char speaker[64], body[384], page[sizeof(s_app.page_text)], gerr[96];
    size_t page_next = 0, page_len = 0;
    bool page_done = false;
    uint16_t chunk = 0, node = 0;
    uint16_t visual = 0, old_visual = 0, old_node = 0;
    bool was_visual_ready = false;
    if (err && err_cap) err[0] = 0;
    gerr[0] = 0;

    // Opus borrows the inflation/alpha arena. The decoder must be released,
    // with its generation cancelled, before the first text/cache access.
    if (!stop_audio()) return false;
    if (!s_app.pk || !s_app.pk->valid || frame >= s_app.pk->meta->frame_count) {
        if (err && err_cap) snprintf(err, err_cap, "%s", "剧情帧越界");
        goto fail;
    }
    if (font_size != 16 && font_size != 20) {
        if (err && err_cap) snprintf(err, err_cap, "%s", "存档字号非法");
        goto fail;
    }
    if (!aoi_pack_text(s_app.pk, frame, speaker, sizeof(speaker), body, sizeof(body))) {
        if (err && err_cap) snprintf(err, err_cap, "%s", "正文读取/解压失败");
        goto fail;
    }
    if (!aoi_pack_node_for_frame(s_app.pk, frame, &chunk, &node)) {
        if (err && err_cap) snprintf(err, err_cap, "%s", "章节索引失败");
        goto fail;
    }
    if (expect && (expect->node != node || expect->chunk != chunk)) {
        if (err && err_cap) snprintf(err, err_cap, "%s", "存档节点/分片不一致");
        goto fail;
    }
    // Validate the anchor against the same pagination used by the reader and
    // paginate the restored page before touching any live VM/UI state.
    if (anchor > strlen(body) || !anchor_valid(body, anchor, font_size)) {
        if (err && err_cap) snprintf(err, err_cap, "%s", "存档分页位置非法");
        goto fail;
    }
    if (!paginate_text_font(body, anchor, font_size, page, sizeof(page),
                            &page_next, &page_done, &page_len)) {
        if (err && err_cap) snprintf(err, err_cap, "%s", "正文分页失败");
        goto fail;
    }

    visual = aoi_pack_visual_at(s_app.pk, frame);
    old_visual = s_app.cur_visual;
    old_node = s_app.node;
    was_visual_ready = s_app.visual_ready;
    if ((!was_visual_ready || visual != old_visual) &&
        !aoi_gfx_show_visual(s_app.pk, visual, gerr, sizeof(gerr))) {
        // Roll back the cache to the last good visual; keep VM/page/history.
        if (was_visual_ready) {
            (void)aoi_gfx_show_visual(s_app.pk, old_visual, gerr, sizeof(gerr));
        }
        if (err && err_cap) snprintf(err, err_cap, "%s",
                                     gerr[0] ? gerr : "画面解码失败");
        goto fail;
    }

    // All text, visual and pagination work succeeded. Only now mutate the
    // live frame/page/history and the auto-progress record.
    if (s_app.settings.font_size != font_size) {
        s_app.settings.font_size = font_size;
        aoi_ui_set_font(&s_app.ui, font_size);
    }
    s_app.frame = frame;
    s_app.chunk = chunk;
    s_app.node = node;
    s_app.cur_visual = visual;
    s_app.visual_ready = true;
    s_app.preview = preview;
    snprintf(s_app.speaker, sizeof(s_app.speaker), "%s", speaker);
    snprintf(s_app.body, sizeof(s_app.body), "%s", body);
    s_app.page_start = anchor;
    s_app.page_next = page_next;
    s_app.page_done = page_done;
    snprintf(s_app.page_text, sizeof(s_app.page_text), "%s", page);
    s_app.shown_len = 0;
    s_app.shown[0] = 0;
    if (s_app.settings.text_speed == 0 || s_app.ff) {
        snprintf(s_app.shown, sizeof(s_app.shown), "%s", s_app.page_text);
        s_app.shown_len = strlen(s_app.shown);
        s_app.typing = false;
    } else {
        s_app.typing = page_len > 0;
    }
    s_app.auto_accum = 0;
    s_app.type_accum = 0;
    s_app.page = PAGE_READ;
    aoi_ui_reading(&s_app.ui, s_app.speaker, s_app.shown, s_app.auto_on);
    hist_add(speaker, body);
    if (!preview && ((node != old_node) || !was_visual_ready)) {
        const aoi_node_t *n = node_ptr();
        if (n) apply_unlock(n->unlock_flags);
    }
    if (!preview) (void)write_progress(false, NULL);
    return true;

fail:
    if (report) show_fault(err && err[0] ? err : "读取失败");
    return false;
}

static bool load_frame_restore(const aoi_save_t *sv, char *err, size_t cap)
{
    if (!save_matches_pack(sv)) {
        if (err && cap) snprintf(err, cap, "%s", "存档不属于当前内容包");
        return false;
    }
    return load_frame_core(sv->frame, false, sv->page_start, sv->font_size,
                           sv, false, err, cap);
}

static bool load_frame(uint32_t frame, bool preview)
{
    return load_frame_core(frame, preview, 0, s_app.settings.font_size,
                           NULL, true, NULL, 0);
}

static bool advance_line(void)
{
    if (!s_app.pk || !s_app.pk->valid) return false;
    const aoi_chunk_t *c = aoi_pack_chunk(s_app.pk, s_app.chunk);
    const aoi_node_t *n = node_ptr();
    if (!c || !n) return finish_node();
    if (s_app.frame + 1 < (uint32_t)c->first_frame + c->frame_count) {
        return load_frame(s_app.frame + 1, s_app.preview);
    }
    if (s_app.chunk + 1 < (uint16_t)(n->first_chunk + n->chunk_count)) {
        const aoi_chunk_t *nc = aoi_pack_chunk(s_app.pk, (uint16_t)(s_app.chunk + 1));
        if (!nc) return finish_node();
        return load_frame(nc->first_frame, s_app.preview);
    }
    return finish_node();
}

static void advance_page(void)
{
    if (s_app.page != PAGE_READ) return;
    if (s_app.typing) {
        snprintf(s_app.shown, sizeof(s_app.shown), "%s", s_app.page_text);
        s_app.shown_len = strlen(s_app.shown);
        s_app.typing = false;
        s_app.auto_accum = 0;
        aoi_ui_reading(&s_app.ui, s_app.speaker, s_app.shown, s_app.auto_on);
        return;
    }
    if (!s_app.page_done) {
        s_app.page_start = s_app.page_next;
        if (!build_page()) show_fault("正文分页失败");
        return;
    }
    (void)advance_line();
}

static void show_menu(void)
{
    s_app.page = PAGE_MENU;
    s_app.back = PAGE_READ;
    aoi_row_t rows[8] = {
        {"返回游戏", NULL, true},
        {"存档", NULL, !s_app.preview},
        {"读档", NULL, true},
        {"历史记录", NULL, true},
        {"系统设定", NULL, true},
        {"返回标题", NULL, true},
    };
    aoi_ui_show_list(&s_app.ui, "阅读菜单", rows, 6, s_app.list_cursor,
                     "UP/DOWN 选择 · OK 执行 · 长按 OK 返回游戏");
}

static void show_gallery(void)
{
    if (!s_app.pk || !s_app.pk->valid) {
        show_fault("内容包缺失");
        return;
    }
    s_app.page = PAGE_GALLERY;
    s_app.back = PAGE_TITLE;
    if (!stop_audio()) return;
    const aoi_meta_t *m = s_app.pk->meta;
    char c0[48], c1[48], c2[16];
    snprintf(c0, sizeof(c0), "%u 组", (unsigned)m->gallery_group_count);
    snprintf(c1, sizeof(c1), "%u 节", (unsigned)m->node_count);
    snprintf(c2, sizeof(c2), "%u 篇", 9u);
    aoi_row_t rows[8] = {
        {"CG 鉴赏", c0, true},
        {"章节选择", c1, true},
        {"场景回想", c2, true},
        {"音乐鉴赏", "3 曲", true},
        {"OP 动画", "417 帧", true},
    };
    aoi_ui_show_list(&s_app.ui, "鉴赏模式 · EXTRA", rows, 5, s_app.list_cursor,
                     "UP/DOWN 选择 · OK 进入 · 长按 OK 返回标题");
}

static void show_cg_list(bool enter)
{
    if (!s_app.pk || s_app.pk->meta->gallery_group_count == 0) return;
    const aoi_gallery_t *g = aoi_pack_gallery(s_app.pk, s_app.cg_group);
    if (!g) return;
    char err[96];
    if (!aoi_gfx_show_image(s_app.pk, g->base, err, sizeof(err))) {
        show_fault("CG 解码失败");
        return;
    }
    char title[80], info[96];
    snprintf(title, sizeof(title), "%s · 第 %u/%u 组", node_str(g->label_off),
             (unsigned)s_app.cg_group + 1, (unsigned)s_app.pk->meta->gallery_group_count);
    snprintf(info, sizeof(info), "%u 张差分 · %s", (unsigned)g->count,
             enter ? "UP/DOWN 换差分 · 长按 OK 返回" : "OK 查看 · UP/DOWN 换组");
    aoi_ui_show_bottom(&s_app.ui, title, info);
    s_app.page = enter ? PAGE_CG_VIEW : PAGE_CG_LIST;
}

static void cg_show_variant(void)
{
    const aoi_gallery_t *g = aoi_pack_gallery(s_app.pk, s_app.cg_group);
    if (!g || !g->count) return;
    if (s_app.cg_variant >= g->count) s_app.cg_variant = 0;
    const uint16_t item = s_app.pk->gallery_items[g->first_item + s_app.cg_variant];
    char err[96];
    if (!aoi_gfx_show_image(s_app.pk, item, err, sizeof(err))) {
        show_fault("CG 解码失败");
        return;
    }
    char title[80], info[96];
    snprintf(title, sizeof(title), "%s · 第 %u/%u 组", node_str(g->label_off),
             (unsigned)s_app.cg_group + 1, (unsigned)s_app.pk->meta->gallery_group_count);
    snprintf(info, sizeof(info), "差分 %u/%u · OK 下一张 · 长按 OK 返回",
             (unsigned)s_app.cg_variant + 1, (unsigned)g->count);
    aoi_ui_show_bottom(&s_app.ui, title, info);
    s_app.page = PAGE_CG_VIEW;
}

static void chapter_build(bool hs)
{
    s_app.chapter_hscene = hs;
    s_app.chapter_count = 0;
    for (uint16_t i = 0; i < s_app.pk->meta->node_count && s_app.chapter_count < 128; ++i) {
        const aoi_node_t *n = aoi_pack_node(s_app.pk, i);
        if (!n) continue;
        if (hs && n->route_id != AOI_ROUTE_HSCENE) continue;
        s_app.chapter_nodes[s_app.chapter_count++] = i;
    }
    if (s_app.chapter_cursor >= s_app.chapter_count) s_app.chapter_cursor = 0;
    s_app.page = PAGE_CHAPTERS;
    s_app.page_done = false;
    if (!stop_audio()) return;
}

static void chapter_show(void)
{
    if (s_app.page == PAGE_FAULT) return;
    aoi_row_t rows[8];
    char metas[6][48];
    uint8_t count = 0;
    s_app.chapter_top = (uint8_t)(s_app.chapter_cursor / 6 * 6);
    for (uint8_t i = 0; i < 6 && s_app.chapter_top + i < s_app.chapter_count; ++i) {
        const aoi_node_t *n = aoi_pack_node(s_app.pk,
                                            s_app.chapter_nodes[s_app.chapter_top + i]);
        if (!n) continue;
        snprintf(metas[i], sizeof(metas[i]), "%s · %u 行", node_str(n->route_off),
                 (unsigned)n->frame_count);
        rows[count++] = (aoi_row_t){node_str(n->title_off), metas[i], true};
    }
    aoi_ui_show_list(&s_app.ui, s_app.chapter_hscene ? "场景回想" : "章节选择",
                     rows, count, (uint8_t)(s_app.chapter_cursor - s_app.chapter_top),
                     "UP/DOWN 选择 · OK 试读 · 长按 OK 返回鉴赏");
    s_app.page = PAGE_CHAPTERS;
}

static void show_slots(bool save)
{
    s_app.save_mode = save;
    s_app.page = save ? PAGE_SAVE : PAGE_LOAD;
    if (!stop_audio()) return;
    aoi_row_t rows[8];
    uint8_t count = 0;
    if (!save) {
        aoi_save_t p;
        const bool exists = aoi_store_load_progress(&p);
        const bool valid = exists && save_candidate_ok(&p);
        rows[count++] = (aoi_row_t){"自动进度",
            valid ? "继续阅读" : (exists ? "存档不匹配/损坏" : "无"), valid};
    }
    char labels[3][16], metas[3][48];
    for (uint8_t i = 0; i < 3; ++i) {
        aoi_save_t sv;
        const bool exists = aoi_store_load_slot(i, &sv);
        const bool valid = exists && save_candidate_ok(&sv);
        snprintf(labels[i], sizeof(labels[i]), "档案 %u", (unsigned)i + 1);
        snprintf(metas[i], sizeof(metas[i]), "%s",
                 valid ? sv.title : (exists ? "存档不匹配/损坏" : "空"));
        rows[count++] = (aoi_row_t){labels[i], metas[i], save || valid};
    }
    aoi_ui_show_list(&s_app.ui, save ? "保存进度" : "读取进度", rows, count,
                     s_app.slot_cursor,
                     save ? "OK 保存 · UP/DOWN 选择 · 长按 OK 返回"
                          : "OK 读取 · UP/DOWN 选择 · 长按 OK 返回");
}

static void settings_build(void)
{
    s_app.page = PAGE_SETTINGS;
    if (!stop_audio()) return;
    char f[16], sp[16], au[16], bg[16], tb[24];
    snprintf(f, sizeof(f), "%u px", (unsigned)s_app.settings.font_size);
    snprintf(sp, sizeof(sp), "%s", s_app.settings.text_speed ? "逐字" : "瞬显");
    snprintf(au, sizeof(au), "%s", s_app.settings.auto_speed == 0 ? "慢速" :
             (s_app.settings.auto_speed == 2 ? "快速" : "标准"));
    snprintf(bg, sizeof(bg), "%s", s_app.settings.bgm ? "开启" : "关闭");
    snprintf(tb, sizeof(tb), "%s", s_app.settings.title_bg == 0 ? "随进度" :
             (s_app.settings.title_bg == 1 ? "初夜洋馆" :
              (s_app.settings.title_bg == 2 ? "雪庭昼景" : "青鸟明里")));
    aoi_row_t rows[8] = {
        {"正文字号", f, true},
        {"显示速度", sp, true},
        {"自动播放速度", au, true},
        {"标题/OP 音乐", bg, true},
        {"标题背景", tb, true},
    };
    aoi_ui_show_list(&s_app.ui, "系统设定 · CONFIG", rows, 5, s_app.list_cursor,
                     "OK 切换 · UP/DOWN 选择 · 长按 OK 返回");
}

static void history_show(void)
{
    s_app.page = PAGE_HISTORY;
    const uint8_t total = s_app.hist_count < 24 ? s_app.hist_count : 24;
    if (s_app.hist_offset > (total > 6 ? total - 6 : 0))
        s_app.hist_offset = (total > 6 ? total - 6 : 0);
    aoi_row_t rows[8];
    static char bufs[6][160];
    uint8_t count = 0;
    for (uint8_t i = 0; i < 6 && (uint8_t)(s_app.hist_offset + i) < total; ++i) {
        const int idx = (s_app.hist_head - 1 - (s_app.hist_offset + i) + 24) % 24;
        snprintf(bufs[i], sizeof(bufs[i]), "%s%s%s",
                 s_app.hist[idx].speaker[0] ? s_app.hist[idx].speaker : "",
                 s_app.hist[idx].speaker[0] ? "：" : "", s_app.hist[idx].text);
        rows[count++] = (aoi_row_t){bufs[i], NULL, true};
    }
    aoi_ui_show_list(&s_app.ui, "历史记录", rows, count, 0,
                     "UP/DOWN 翻页 · 长按 OK 返回");
}

static void music_show(void)
{
    s_app.page = PAGE_MUSIC;
    aoi_row_t rows[8];
    for (uint8_t i = 0; i < 3; ++i) {
        const aoi_audio_t *a = aoi_pack_audio(s_app.pk, i);
        rows[i] = (aoi_row_t){node_str(a ? a->name_off : 0),
                              (aoi_audio_track() == i && aoi_audio_playing()) ? "播放中" : "",
                              true};
    }
    rows[3] = (aoi_row_t){"停止播放", NULL, true};
    aoi_ui_show_list(&s_app.ui, "音乐鉴赏", rows, 4, s_app.music_cursor,
                     "OK 播放/停止 · UP/DOWN 选择 · 长按 OK 返回");
}

static void start_op(void)
{
    if (!stop_audio()) return;
    s_app.page = PAGE_OP;
    s_app.op_frame = -1;
    s_app.op_start_us = 0;
    s_app.op_playing = false;
    s_app.auto_on = false;
    s_app.ff = false;
    s_app.op_audio_ok = true;
    if (s_app.settings.bgm) {
        // play() only accepts the request. The start clock and _playing stay
        // false until the worker's first valid decode reaches a successful
        // bsp_audio_write, so a blocked first sink cannot fake playback.
        s_app.op_audio_ok = aoi_audio_play(AOI_AUDIO_OP, false);
        if (!s_app.op_audio_ok || aoi_audio_fault()) {
            show_fault("OP 音乐播放失败");
            return;
        }
        // If the owner already reached its first successful sink (possible
        // on a host/synchronous boundary), that is a real START ACK. A
        // blocked first write leaves _playing false and the clock at zero.
        if (aoi_audio_playing()) {
            s_app.op_playing = true;
            s_app.op_start_us = esp_timer_get_time();
        }
    } else {
        s_app.op_playing = true;
        s_app.op_start_us = esp_timer_get_time();
    }
    char err[96];
    if (!aoi_gfx_show_op(s_app.pk, 0, err, sizeof(err))) {
        show_fault("OP 首帧解码失败");
        return;
    }
    s_app.op_frame = 0;
    aoi_ui_show_op(&s_app.ui, "播放中 · 按 OK 跳过（不写入进度）");
}

static void finish_op(void)
{
    if (s_app.settings.bgm && (!s_app.op_audio_ok || aoi_audio_fault())) {
        show_fault("OP 音乐播放失败");
        return;
    }
    s_app.op_playing = false;
    s_app.op_start_us = 0;
    if (!stop_audio()) return;
    if (s_app.settings.bgm && aoi_audio_fault()) {
        show_fault("OP 音乐播放失败");
        return;
    }
    s_app.list_cursor = 4;
    show_gallery();
}

static void start_preview(uint16_t node_index)
{
    const aoi_node_t *n = aoi_pack_node(s_app.pk, node_index);
    if (!n) return;
    s_app.preview = true;
    if (!load_frame(n->first_frame, true)) {
        s_app.preview = false;
    }
}

static void title_activate(uint8_t index)
{
    (void)index;
    // Rebuilt title rows map depends on true_open; resolve by label text.
    aoi_row_t rows[8];
    uint8_t count = 0, cursor = index;
    build_title_rows(rows, &count, &cursor);
    const char *label = (index < count) ? rows[index].label : "";
    if (!strcmp(label, "开始游戏")) {
        if (!aoi_store_clear_progress()) {
            show_fault("清除旧进度失败");
            return;
        }
        const aoi_node_t *n = aoi_pack_node(s_app.pk, s_app.pk->meta->start_node);
        if (n) {
            s_app.preview = false;
            (void)load_frame(n->first_frame, false);
        }
    } else if (!strcmp(label, "明里篇")) {
        const aoi_node_t *n = aoi_pack_node(s_app.pk, s_app.pk->meta->true_node);
        if (n) {
            s_app.preview = false;
            (void)load_frame(n->first_frame, false);
        }
    } else if (!strcmp(label, "继续游戏")) {
        aoi_save_t p;
        if (aoi_store_load_progress(&p) && save_matches_pack(&p)) {
            s_app.preview = false;
            char err[96];
            if (!load_frame_restore(&p, err, sizeof(err))) show_fault(err);
        }
    } else if (!strcmp(label, "读取进度")) {
        s_app.slot_cursor = 0;
        s_app.back = PAGE_TITLE;
        show_slots(false);
    } else if (!strcmp(label, "鉴赏模式")) {
        s_app.list_cursor = 0;
        show_gallery();
    } else if (!strcmp(label, "系统设定")) {
        s_app.list_cursor = 0;
        s_app.back = PAGE_TITLE;
        settings_build();
    } else if (!strcmp(label, "关于")) {
        s_app.page = PAGE_ABOUT;
        s_app.back = PAGE_TITLE;
        s_app.list_cursor = 0;
        aoi_row_t rows2[8] = {
            {"青鸟 / AOI TORI", NULL, true},
            {"AI Passport 离线阅读器", NULL, true},
            {"上游：xuanyide01/aoitori-rw5", NULL, true},
            {"提交 cdc3c51878b221c16c8", NULL, true},
            {"非官方同人移植", NULL, true},
            {"素材版权归原权利方", NULL, true},
        };
        aoi_ui_show_list(&s_app.ui, "关于", rows2, 6, 0,
                         "UP/DOWN 滚动 · 长按 OK 返回标题");
    }
}

static void settings_activate(uint8_t index)
{
    switch (index) {
    case 0:
        s_app.settings.font_size = s_app.settings.font_size == 20 ? 16 : 20;
        aoi_ui_set_font(&s_app.ui, s_app.settings.font_size);
        if (s_app.page == PAGE_SETTINGS && s_app.frame < s_app.pk->meta->frame_count &&
            s_app.body[0]) {
            s_app.page_start = 0;
            (void)build_page();
        }
        break;
    case 1:
        s_app.settings.text_speed = s_app.settings.text_speed ? 0 : 24;
        break;
    case 2:
        s_app.settings.auto_speed = (uint8_t)((s_app.settings.auto_speed + 1) % 3);
        break;
    case 3:
        s_app.settings.bgm = !s_app.settings.bgm;
        if (!s_app.settings.bgm && !stop_audio()) return;
        break;
    case 4: {
        uint8_t max = 1;
        if (s_app.unlock & AOI_UNLOCK_TITLE02) max = 2;
        if (true_open()) max = 3;
        s_app.settings.title_bg = (uint8_t)((s_app.settings.title_bg + 1) % (max + 1));
        break;
    }
    default: break;
    }
    if (!aoi_store_save_settings(&s_app.settings)) {
        show_fault("设定保存失败");
        return;
    }
    settings_build();
}

static void activate_row(void)
{
    switch (s_app.page) {
    case PAGE_TITLE:
        title_activate(s_app.title_cursor);
        break;
    case PAGE_MENU:
        switch (s_app.list_cursor) {
        case 0: s_app.page = PAGE_READ; aoi_ui_reading(&s_app.ui, s_app.speaker, s_app.shown,
                                                        s_app.auto_on); break;
        case 1:
            if (s_app.preview) break;  // preview never writes a manual slot
            s_app.slot_cursor = 0; s_app.back = PAGE_MENU; show_slots(true); break;
        case 2: s_app.slot_cursor = 0; s_app.back = PAGE_MENU; show_slots(false); break;
        case 3: s_app.back = PAGE_MENU; s_app.hist_offset = 0; history_show(); break;
        case 4: s_app.list_cursor = 0; s_app.back = PAGE_MENU; settings_build(); break;
        case 5: {
            // A gallery preview is deliberately not part of the save record.
            // Leaving it must not turn SAVE_SKIPPED into a global read fault.
            if (s_app.preview) {
                s_app.preview = false;
                show_title();
                break;
            }
            aoi_store_status_t st = AOI_STORE_OK;
            if (write_progress(true, &st) != SAVE_OK) {
                char msg[128];
                snprintf(msg, sizeof(msg), "进度保存失败：%s", save_error_text(st));
                show_fault(msg);
                break;
            }
            show_title();
            break;
        }
        default: break;
        }
        break;
    case PAGE_GALLERY:
        switch (s_app.list_cursor) {
        case 0: s_app.cg_group = 0; s_app.cg_variant = 0; show_cg_list(false); break;
        case 1: chapter_build(false); chapter_show(); break;
        case 2: chapter_build(true); chapter_show(); break;
        case 3: s_app.music_cursor = 0; music_show(); break;
        case 4: start_op(); break;
        default: break;
        }
        break;
    case PAGE_CG_LIST:
        s_app.cg_variant = 0;
        cg_show_variant();
        break;
    case PAGE_CG_VIEW:
        s_app.cg_variant++;
        cg_show_variant();
        break;
    case PAGE_CHAPTERS:
        if (s_app.chapter_cursor < s_app.chapter_count) {
            start_preview(s_app.chapter_nodes[s_app.chapter_cursor]);
        }
        break;
    case PAGE_MUSIC: {
        const uint8_t selected = s_app.music_cursor;
        if (selected < 3) {
            if (aoi_audio_track() == selected && aoi_audio_playing()) {
                if (!stop_audio()) return;
            } else {
                if (!stop_audio()) return;
                if (!aoi_audio_play(selected, true)) {
                    show_fault("音乐播放失败");
                    return;
                }
            }
            music_show();
        } else {
            if (!stop_audio()) return;
            music_show();
        }
        break;
    }
    case PAGE_SETTINGS:
        settings_activate(s_app.list_cursor);
        break;
    case PAGE_SAVE: {
        if (s_app.preview) {
            aoi_ui_show_bottom(&s_app.ui, "回想预览", "不写入手动存档");
            break;
        }
        uint8_t slot = s_app.slot_cursor;
        aoi_save_t sv;
        memset(&sv, 0, sizeof(sv));
        sv.pack_id = s_app.pk->pack_id;
        sv.pack_bytes = s_app.pk->total;
        sv.frame = s_app.frame;
        sv.node = s_app.node;
        sv.chunk = s_app.chunk;
        sv.flags = s_app.unlock;
        sv.page_start = (uint16_t)s_app.page_start;
        sv.font_size = s_app.settings.font_size;
        sv.stamp = now_ms();
        if (!anchor_valid(s_app.body, s_app.page_start, s_app.settings.font_size)) {
            show_fault("当前分页位置非法，未写入存档");
            break;
        }
        const aoi_node_t *n = node_ptr();
        if (n) {
            snprintf(sv.title, sizeof(sv.title), "%s", node_str(n->title_off));
            snprintf(sv.preview, sizeof(sv.preview), "%s", preview_snippet());
        }
        const aoi_store_status_t slot_status = aoi_store_save_slot_status(slot, &sv);
        if (slot_status != AOI_STORE_OK) {
            char msg[128];
            snprintf(msg, sizeof(msg), "存档写入失败：%s", save_error_text(slot_status));
            show_fault(msg);
            break;
        }
        show_slots(true);
        s_app.slot_cursor = slot;
        break;
    }
    case PAGE_LOAD: {
        const bool auto_row = s_app.slot_cursor == 0;
        aoi_save_t sv;
        bool ok = auto_row ? aoi_store_load_progress(&sv)
                           : aoi_store_load_slot((uint8_t)(s_app.slot_cursor - 1), &sv);
        if (ok && !save_matches_pack(&sv)) {
            // Keep the live reading state, stage and NVS untouched; the
            // load page stays put and shows why this slot is unusable.
            aoi_ui_show_bottom(&s_app.ui, "读取失败", "存档不属于当前内容包");
            break;
        }
        if (ok) {
            char err[96];
            if (!load_frame_restore(&sv, err, sizeof(err))) {
                // Keep live VM/page/visual/history untouched; show the reason
                // on the load page instead of entering the global fault page.
                aoi_ui_show_bottom(&s_app.ui, "读取失败", err);
            }
        }
        break;
    }
    case PAGE_ENDING:
        if (s_app.preview) {
            s_app.preview = false;
            chapter_build(s_app.chapter_hscene);
            chapter_show();
        } else {
            show_title();
        }
        break;
    case PAGE_FAULT:
        show_title();
        break;
    case PAGE_ABOUT:
        show_title();
        break;
    default:
        break;
    }
}

static void move_cursor(int delta)
{
    if (delta == 0) return;
    switch (s_app.page) {
    case PAGE_TITLE:
        if (delta < 0 && s_app.title_cursor > 0) s_app.title_cursor--;
        else if (delta > 0 && s_app.title_cursor + 1 < s_app.title_rows) s_app.title_cursor++;
        draw_title_menu();
        break;
    case PAGE_MENU:
        if (delta < 0 && s_app.list_cursor > 0) s_app.list_cursor--;
        else if (delta > 0 && s_app.list_cursor < 5) s_app.list_cursor++;
        show_menu();
        break;
    case PAGE_GALLERY:
        if (delta < 0 && s_app.list_cursor > 0) s_app.list_cursor--;
        else if (delta > 0 && s_app.list_cursor < 4) s_app.list_cursor++;
        show_gallery();
        break;
    case PAGE_CG_LIST:
        if (delta < 0) s_app.cg_group = (uint8_t)((s_app.cg_group + s_app.pk->meta->gallery_group_count - 1) % s_app.pk->meta->gallery_group_count);
        else s_app.cg_group = (uint8_t)((s_app.cg_group + 1) % s_app.pk->meta->gallery_group_count);
        s_app.cg_variant = 0;
        show_cg_list(false);
        break;
    case PAGE_CG_VIEW:
        if (delta < 0 && s_app.cg_variant > 0) s_app.cg_variant--;
        else if (delta > 0) s_app.cg_variant++;
        cg_show_variant();
        break;
    case PAGE_CHAPTERS:
        if (delta < 0 && s_app.chapter_cursor > 0) s_app.chapter_cursor--;
        else if (delta > 0 && s_app.chapter_cursor + 1 < s_app.chapter_count) s_app.chapter_cursor++;
        chapter_show();
        break;
    case PAGE_MUSIC:
        if (delta < 0 && s_app.music_cursor > 0) s_app.music_cursor--;
        else if (delta > 0 && s_app.music_cursor < 3) s_app.music_cursor++;
        aoi_ui_list_cursor(&s_app.ui, s_app.music_cursor);
        break;
    case PAGE_SETTINGS:
        if (delta < 0 && s_app.list_cursor > 0) s_app.list_cursor--;
        else if (delta > 0 && s_app.list_cursor < 4) s_app.list_cursor++;
        settings_build();
        break;
    case PAGE_HISTORY: {
        const uint8_t total = s_app.hist_count < 24 ? s_app.hist_count : 24;
        const uint8_t max = total > 6 ? (uint8_t)(total - 6) : 0;
        if (delta < 0 && s_app.hist_offset < max) s_app.hist_offset++;
        else if (delta > 0 && s_app.hist_offset > 0) s_app.hist_offset--;
        history_show();
        break;
    }
    case PAGE_SAVE:
    case PAGE_LOAD: {
        const uint8_t max = s_app.page == PAGE_LOAD ? 3 : 2;
        if (delta < 0 && s_app.slot_cursor > 0) s_app.slot_cursor--;
        else if (delta > 0 && s_app.slot_cursor < max) s_app.slot_cursor++;
        show_slots(s_app.page == PAGE_SAVE);
        break;
    }
    case PAGE_CHOICE:
        if (delta < 0 && s_app.choice_cursor > 0) s_app.choice_cursor--;
        else if (delta > 0) {
            const aoi_node_t *n = node_ptr();
            if (n && s_app.choice_cursor + 1 < n->choice_count) s_app.choice_cursor++;
        }
        // Keep the existing option objects and body; only move the selection
        // styling. Rebuilding the full page here caused a visible flash.
        aoi_ui_list_cursor(&s_app.ui, s_app.choice_cursor);
        break;
    default:
        break;
    }
}

static void choose_option(void)
{
    const aoi_node_t *n = node_ptr();
    if (!n || s_app.choice_cursor >= n->choice_count) return;
    const aoi_choice_t *c = aoi_pack_choice(s_app.pk, n->choice_first + s_app.choice_cursor);
    if (!c) return;
    const aoi_node_t *target = aoi_pack_node(s_app.pk, c->target);
    if (!target) return;
    if (!load_frame(target->first_frame, false)) return;
}

static void back_from_page(void)
{
    switch (s_app.page) {
    case PAGE_READ:
        s_app.list_cursor = 0;
        show_menu();
        break;
    case PAGE_MENU:
        s_app.page = PAGE_READ;
        aoi_ui_reading(&s_app.ui, s_app.speaker, s_app.shown, s_app.auto_on);
        break;
    case PAGE_CHOICE:
        s_app.page = PAGE_READ;
        aoi_ui_reading(&s_app.ui, s_app.speaker, s_app.shown, s_app.auto_on);
        break;
    case PAGE_SAVE:
    case PAGE_LOAD:
    case PAGE_SETTINGS:
    case PAGE_HISTORY:
        if (s_app.back == PAGE_TITLE) {
            show_title();
        } else {
            s_app.list_cursor = 0;
            show_menu();
        }
        break;
    case PAGE_GALLERY:
        show_title();
        break;
    case PAGE_CG_LIST:
        show_gallery();
        break;
    case PAGE_CG_VIEW:
        show_cg_list(false);
        break;
    case PAGE_CHAPTERS:
        show_gallery();
        break;
    case PAGE_MUSIC:
        if (!stop_audio()) return;
        show_gallery();
        break;
    case PAGE_OP:
        finish_op();
        break;
    case PAGE_ENDING:
        if (s_app.preview) {
            s_app.preview = false;
            chapter_build(s_app.chapter_hscene);
            chapter_show();
        } else {
            show_title();
        }
        break;
    case PAGE_FAULT:
        show_title();
        break;
    case PAGE_ABOUT:
        show_title();
        break;
    default:
        break;
    }
}

void aoi_app_key(const aoi_key_t *key)
{
    if (!key || !s_app.pk) return;
    // Consume an audio fault before a key can leave the pending/playing
    // screen and silently clear it in stop_audio().
    if (s_app.settings.bgm && aoi_audio_fault() &&
        (s_app.page == PAGE_TITLE || s_app.page == PAGE_MUSIC ||
         s_app.page == PAGE_OP)) {
        show_fault(s_app.page == PAGE_OP ? "OP 音乐播放失败" : "音乐播放失败");
        return;
    }
    s_app.last_activity_ms = now_ms();
    const uint8_t btn = key->btn & 3u;
    if (btn < 3) {
        if (key->ev == BSP_BTN_PRESS) s_app.suppress_until[btn] = 0;
        if (key->ev == BSP_BTN_LONG) s_app.suppress_until[btn] = now_ms() + 450;
        if (key->ev == BSP_BTN_CLICK && s_app.suppress_until[btn] > now_ms()) return;
    }
    if (key->ev == BSP_BTN_RELEASE) {
        if (btn == BSP_BTN_UP && s_app.ff) s_app.ff = false;
        return;
    }
    if (key->ev == BSP_BTN_PRESS) return;

    // Any key exits auto-read and is consumed.
    if (s_app.page == PAGE_READ && s_app.auto_on &&
        (key->ev == BSP_BTN_CLICK || key->ev == BSP_BTN_LONG)) {
        s_app.auto_on = false;
        aoi_ui_set_auto(&s_app.ui, false);
        return;
    }

    if (s_app.page == PAGE_OP && (key->ev == BSP_BTN_CLICK || key->ev == BSP_BTN_LONG)) {
        if (btn == BSP_BTN_OK) finish_op();
        return;
    }

    if (key->ev == BSP_BTN_LONG) {
        switch (s_app.page) {
        case PAGE_READ:
            if (btn == BSP_BTN_OK) { s_app.list_cursor = 0; show_menu(); }
            else if (btn == BSP_BTN_UP) {
                s_app.ff = true;
                (void)advance_line();
            } else if (btn == BSP_BTN_DOWN) {
                s_app.auto_on = !s_app.auto_on;
                aoi_ui_set_auto(&s_app.ui, s_app.auto_on);
                s_app.auto_accum = 0;
            }
            break;
        case PAGE_CHOICE:
        case PAGE_MENU:
        case PAGE_SAVE:
        case PAGE_LOAD:
        case PAGE_SETTINGS:
        case PAGE_HISTORY:
        case PAGE_CG_LIST:
        case PAGE_CG_VIEW:
        case PAGE_CHAPTERS:
        case PAGE_MUSIC:
        case PAGE_ENDING:
        case PAGE_FAULT:
        case PAGE_ABOUT:
        case PAGE_GALLERY:
            if (btn == BSP_BTN_OK) back_from_page();
            break;
        default:
            break;
        }
        return;
    }

    if (key->ev == BSP_BTN_CLICK) {
        if (btn == BSP_BTN_UP) move_cursor(-1);
        else if (btn == BSP_BTN_DOWN) move_cursor(1);
        else {
            if (s_app.page == PAGE_READ) advance_page();
            else if (s_app.page == PAGE_CHOICE) choose_option();
            else activate_row();
        }
    }
}

void aoi_app_tick(uint32_t elapsed_ms)
{
    if (!s_app.pk) return;
    const uint32_t now = now_ms();
    if (s_app.settings.bgm && (s_app.page == PAGE_TITLE || s_app.page == PAGE_MUSIC) &&
        aoi_audio_fault()) {
        show_fault("音乐播放失败");
        return;
    }
    if (s_app.page == PAGE_OP) {
        if (s_app.settings.bgm && (!s_app.op_audio_ok || aoi_audio_fault())) {
            show_fault("OP 音乐播放失败");
            return;
        }
        if (!s_app.op_playing) {
            if (!s_app.settings.bgm) {
                s_app.op_playing = true;
                s_app.op_start_us = esp_timer_get_time();
            } else if (aoi_audio_playing()) {
                s_app.op_playing = true;
                // Production leaves the clock zero until the first sink ACK.
                // Preserve a non-zero controlled-host clock for frame tests.
                if (s_app.op_start_us == 0) s_app.op_start_us = esp_timer_get_time();
            } else if (aoi_audio_pending()) {
                return;
            } else {
                show_fault("OP 音乐未开始");
                return;
            }
        }
        const aoi_meta_t *m = s_app.pk->meta;
        const int64_t elapsed_us = esp_timer_get_time() - s_app.op_start_us;
        int idx = 0;
        if (m->op_duration_ms && m->op_count) {
            const int64_t clamped = elapsed_us > 0 ? elapsed_us : 0;
            idx = (int)((clamped * (int64_t)m->op_count) /
                        ((int64_t)m->op_duration_ms * 1000));
        } else if (m->op_count) {
            idx = (int)m->op_count - 1;
        }
        if (idx < 0) idx = 0;
        if (m->op_count && idx >= (int)m->op_count) idx = (int)m->op_count - 1;
        if (idx < s_app.op_frame) idx = s_app.op_frame;
        // Decode every intervening frame, not just the rounded target. A
        // delayed GUI tick must still reach EOF and cover 0..op_count-1.
        while (s_app.op_frame < idx) {
            const int next = s_app.op_frame + 1;
            char err[96];
            if (!aoi_gfx_show_op(s_app.pk, (uint16_t)next, err, sizeof(err))) {
                show_fault("OP 帧解码失败");
                return;
            }
            s_app.op_frame = next;
        }
        if ((int64_t)m->op_duration_ms * 1000 <= elapsed_us) {
            finish_op();
            return;
        }
    }
    if (s_app.page != PAGE_READ) return;

    if (s_app.ff) {
        (void)advance_line();
        return;
    }
    if (s_app.typing) {
        s_app.type_accum += elapsed_ms;
        const uint32_t interval = s_app.auto_on ? 30u : (s_app.settings.text_speed ? s_app.settings.text_speed : 24u);
        while (s_app.typing && s_app.type_accum >= interval) {
            s_app.type_accum -= interval;
            size_t l = aoi_utf8_len(s_app.page_text + s_app.shown_len,
                                    strlen(s_app.page_text + s_app.shown_len));
            if (s_app.shown_len + l + 1 >= sizeof(s_app.shown)) break;
            memcpy(s_app.shown + s_app.shown_len, s_app.page_text + s_app.shown_len, l);
            s_app.shown_len += l;
            s_app.shown[s_app.shown_len] = 0;
            if (!s_app.page_text[s_app.shown_len]) s_app.typing = false;
        }
        aoi_ui_reading(&s_app.ui, s_app.speaker, s_app.shown, s_app.auto_on);
        if (s_app.typing) return;
    }
    if (s_app.auto_on) {
        s_app.auto_accum += elapsed_ms;
        uint32_t base = s_app.settings.auto_speed == 0 ? 2600u :
                        (s_app.settings.auto_speed == 2 ? 800u : 1500u);
        size_t chars = 0;
        for (size_t p = 0; s_app.page_text[p]; p += aoi_utf8_len(s_app.page_text + p, strlen(s_app.page_text + p))) chars++;
        uint32_t extra = chars > 60 ? (uint32_t)(chars - 60) * 55u : 0;
        if (extra > 5000) extra = 5000;
        if (s_app.auto_accum >= base + extra) {
            s_app.auto_accum = 0;
            advance_page();
        }
    }
    if (now - s_app.last_save_attempt_ms > 2000) (void)write_progress(false, NULL);
}

bool aoi_app_flush(void)
{
    aoi_store_status_t st = AOI_STORE_OK;
    const save_result_t r = write_progress(true, &st);
    if (r == SAVE_FAILED) {
        char msg[128];
        snprintf(msg, sizeof(msg), "进度保存失败：%s", save_error_text(st));
        show_fault(msg);
        return false;
    }
    return true;
}

void aoi_app_force_stop(void)
{
    s_app.ff = false;
    s_app.auto_on = false;
    aoi_ui_set_auto(&s_app.ui, false);
}

uint32_t aoi_app_idle_ms(void)
{
    if (!s_app.pk) return 0;
    if (s_app.auto_on || s_app.ff || s_app.typing ||
        s_app.page == PAGE_OP) return 0;
    const uint32_t now = now_ms();
    return now > s_app.last_activity_ms ? now - s_app.last_activity_ms : 0;
}

bool aoi_app_busy(void)
{
    return s_app.auto_on || s_app.ff || s_app.typing ||
           s_app.page == PAGE_OP;
}

bool aoi_app_init(aoi_pack_t *pk, const char *pack_err)
{
    memset(&s_app, 0, sizeof(s_app));
    s_app.pk = pk;
    s_app.last_activity_ms = now_ms();
    s_app.frame = 0;
    s_app.node = 0xFFFF;
    s_app.chunk = 0xFFFF;
    s_app.page = PAGE_TITLE;
    s_app.title_cursor = 0;
    aoi_store_defaults(&s_app.settings);
    (void)aoi_store_load_settings(&s_app.settings);
    (void)aoi_store_load_unlock(&s_app.unlock);
    if (!aoi_ui_init(&s_app.ui)) {
        ESP_LOGE(TAG, "ui init failed");
        return false;
    }
    aoi_ui_set_font(&s_app.ui, s_app.settings.font_size);
    if (!pk || !pk->valid) {
        show_fault(pack_err && pack_err[0] ? pack_err : "内容包缺失");
        return true;
    }
    s_app.last_save_ms = now_ms();
    s_app.last_save_attempt_ms = s_app.last_save_ms;
    s_app.last_store_status = AOI_STORE_OK;
    show_title();
    return true;
}

void aoi_app_shutdown(void)
{
    // Never unmap a pack while the worker may still read its packets.
    if (aoi_audio_shutdown()) aoi_pack_unmount(s_app.pk);
}
