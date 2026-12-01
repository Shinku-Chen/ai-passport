// main/yahbs_vm.c —— 指令执行、事务边界与分页。未知/失败都停在原命令并给出原因。
#include "yahbs_vm.h"

#include "yahbs_audio.h"
#include "yahbs_pack.h"
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

// yahbs_vm_t is too large for the main task stack. Load candidates are built
// in this single-threaded scratch and published only after every check passes.
static yahbs_vm_t s_load_tmp;

static void set_err(char *err, size_t cap, const char *fmt, ...)
{
    if (!err || !cap) return;
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(err, cap, fmt, ap);
    va_end(ap);
}

static uint8_t max_lines_for(const yahbs_vm_t *vm)
{
    int lh = vm->metrics.line_height;
    if (lh <= 0) return 1;
    int n = vm->text_h / lh;
    if (n < 1) n = 1;
    if (n > YAHBS_MAX_LINES) n = YAHBS_MAX_LINES;
    return (uint8_t)n;
}

static void hist_push(yahbs_vm_t *vm, uint16_t scene, uint16_t pc)
{
    vm->hist[vm->hist_head] = (yahbs_hist_t){.scene = scene, .pc = pc};
    vm->hist_head = (uint8_t)((vm->hist_head + 1) % YAHBS_HISTORY);
    if (vm->hist_count < YAHBS_HISTORY) vm->hist_count++;
}

static void gate(yahbs_vm_t *vm, bool fatal, bool to_choice, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(vm->gate, sizeof(vm->gate), fmt, ap);
    va_end(ap);
    vm->phase = YAHBS_VM_GATE;
    vm->gate_fatal = fatal;
    vm->gate_to_choice = to_choice;
}

static const char *scene_name(uint32_t scene)
{
    yahbs_scene_t sc;
    if (!yahbs_pack_scene(scene, &sc)) return "?";
    return yahbs_pack_str(sc.name_off, NULL);
}

static const char *op_name(uint8_t op)
{
    static const char *names[] = {"end", "say", "changeBg", "changeFigure", "bgm",
                                  "playEffect", "playEffect:none", "intro",
                                  "choose", "setVar", "jumpLabel", "changeScene",
                                  "unlockCg", "pixi"};
    return op < sizeof(names) / sizeof(names[0]) ? names[op] : "?";
}

static uint8_t intro_count_lines(const char *s)
{
    uint8_t lines = 1;
    bool escaped = false;
    for (; s && *s; s++) {
        if (escaped) {
            escaped = false;
            continue;
        }
        if (*s == '\\') {
            escaped = true;
        } else if (*s == '|') {
            if (lines < 255) lines++;
        }
    }
    return lines;
}

// CSS ease-out = cubic-bezier(0,0,0.58,1), sampled at 1/32 and linearly
// interpolated.  Generated once from the frozen CSS; the source animation is
// 1500 ms with opacity 0 -> 1.
static const uint8_t k_intro_ease[33] = {
    0, 13, 26, 38, 51, 62, 74, 85, 96, 107, 118, 128, 138, 147, 157, 166,
    175, 183, 191, 199, 206, 213, 219, 226, 231, 236, 241, 245, 248, 251,
    253, 255, 255,
};

static uint8_t intro_ease_out(uint32_t elapsed_ms)
{
    if (elapsed_ms >= 1500u) return 255;
    uint32_t pos = elapsed_ms * 32u;
    uint32_t idx = pos / 1500u;
    uint32_t frac = pos % 1500u;
    if (idx >= 32u) return 255;
    uint32_t a = k_intro_ease[idx];
    uint32_t b = k_intro_ease[idx + 1];
    return (uint8_t)((a * (1500u - frac) + b * frac) / 1500u);
}

static void intro_update_visible(yahbs_vm_t *vm, uint32_t now_ms)
{
    uint8_t shown = 0;
    uint32_t next = UINT32_MAX;
    for (uint8_t i = 0; i < vm->intro_lines; i++) {
        uint32_t at = vm->intro_line_at[i];
        if (at <= now_ms) shown = (uint8_t)(i + 1);
        else if (at < next) next = at;
    }
    vm->intro_shown = shown;
    vm->intro_next_ms = next;
}

void yahbs_vm_init(yahbs_vm_t *vm, const yahbs_metrics_t *metrics,
                   uint8_t font_px, uint8_t master, int text_w, int text_h)
{
    memset(vm, 0, sizeof(*vm));
    vm->font_px = font_px == 20 ? 20 : 16;
    vm->master = master;
    vm->text_w = text_w;
    vm->text_h = text_h;
    if (metrics) vm->metrics = *metrics;
    if (vm->metrics.advance == NULL) vm->metrics.advance = NULL;
    vm->stage.bg = -1;
    vm->stage.fig[0] = vm->stage.fig[1] = vm->stage.fig[2] = -1;
    vm->stage.logo = -1;
    vm->stage.rain = false;
    vm->stage.visible = true;
    vm->bgm = -1;
}

static bool set_current_text(yahbs_vm_t *vm, uint32_t off, uint32_t len,
                             char *err, size_t errlen)
{
    if (len >= sizeof(vm->text)) {
        set_err(err, errlen, "正文过长(%u)", (unsigned)len);
        return false;
    }
    if (!yahbs_pack_text(off, len, vm->text, sizeof(vm->text))) {
        set_err(err, errlen, "正文 UTF-8/长度校验失败");
        return false;
    }
    vm->text_len = len;
    if (!yahbs_text_paginate(vm->text, len, &vm->metrics, vm->text_w,
                             max_lines_for(vm), &vm->pages)) {
        set_err(err, errlen, "分页失败：缺字 U+%04X 或页数溢出",
                (unsigned)vm->pages.missing_cp);
        return false;
    }
    vm->page = 0;
    return true;
}

static bool exec(yahbs_vm_t *vm, uint32_t now_ms, char *err, size_t errlen)
{
    for (int steps = 0; steps < 512; steps++) {
        yahbs_instr_t in;
        if (!yahbs_pack_instr(vm->scene, vm->pc, &in)) {
            gate(vm, true, false, "场景 %s 指令 %u 越界", scene_name(vm->scene),
                 (unsigned)vm->pc);
            return false;
        }
        vm->line = in.line;
        if (in.op == YAHBS_OP_SAY) {
            const char *sp = yahbs_pack_str(in.a, NULL);
            uint32_t slen = sp ? strlen(sp) : 0;
            if (slen >= sizeof(vm->speaker)) {
                gate(vm, true, false, "%s:%u 姓名过长", scene_name(vm->scene), in.line);
                return false;
            }
            memcpy(vm->speaker, sp ? sp : "", slen + 1);
            if (!set_current_text(vm, in.b, in.c, err, errlen)) {
                gate(vm, true, false, "%s:%u %s", scene_name(vm->scene), in.line,
                     err && err[0] ? err : "正文失败");
                return false;
            }
            hist_push(vm, vm->scene, (uint16_t)vm->pc);
            vm->phase = YAHBS_VM_ADVANCE;
            return true;
        }
        if (in.op == YAHBS_OP_CHOOSE) {
            yahbs_choice_t last;
            if (in.b == 0 || in.b > 8 ||
                !yahbs_pack_choice(in.a + in.b - 1u, &last)) {
                gate(vm, true, false, "%s:%u 选项表损坏", scene_name(vm->scene), in.line);
                return false;
            }
            vm->choice_first = in.a;
            vm->choice_count = (uint8_t)in.b;
            vm->choice_sel = 0;
            vm->phase = YAHBS_VM_CHOICE;
            return true;
        }
        if (in.op == YAHBS_OP_INTRO) {
            if (vm->fast_forward) {
                vm->pc++;
                continue;
            }
            const char *s = yahbs_pack_str(in.a, NULL);
            if (!s) {
                gate(vm, true, false, "%s:%u intro 字符串损坏", scene_name(vm->scene), in.line);
                return false;
            }
            size_t n = strlen(s);
            if (n >= sizeof(vm->intro)) {
                gate(vm, true, false, "%s:%u intro 过长", scene_name(vm->scene), in.line);
                return false;
            }
            memcpy(vm->intro, s, n + 1);
            uint8_t lines = intro_count_lines(s);
            if (lines > YAHBS_INTRO_MAX_LINES) {
                gate(vm, true, false, "%s:%u intro 行数超过 %u", scene_name(vm->scene),
                     in.line, (unsigned)YAHBS_INTRO_MAX_LINES);
                return false;
            }
            vm->intro_lines = lines;
            vm->intro_shown = 1;
            vm->intro_hold = (in.flags & YAHBS_F_HOLD) != 0;
            vm->intro_user = (in.flags & YAHBS_F_USERFWD) != 0;
            vm->intro_user_revealed = false;
            vm->intro_font = in.c == 2 ? 20 : (in.c == 0 ? 13 : 16);
            vm->intro_start_ms = now_ms;
            for (uint8_t i = 0; i < YAHBS_INTRO_MAX_LINES; i++) {
                if (i >= lines) {
                    vm->intro_line_at[i] = UINT32_MAX;
                    vm->intro_delay[i] = UINT32_MAX;
                } else if (vm->intro_user) {
                    // Source userForward sets delay=99999999 for every line
                    // after the first; the first click makes all delays 0.
                    vm->intro_delay[i] = i == 0 ? 0 : UINT32_MAX;
                    vm->intro_line_at[i] = i == 0 ? now_ms : UINT32_MAX;
                } else {
                    vm->intro_delay[i] = 1500u * i;
                    vm->intro_line_at[i] = now_ms + 1500u * i;
                }
            }
            vm->intro_block_until_ms =
                vm->intro_user ? UINT32_MAX : now_ms + 1000u + 1500u * lines;
            vm->intro_b_ms = 1000u + 1500u * lines;
            vm->intro_next_ms = vm->intro_line_at[0] == now_ms && lines > 1
                                    ? vm->intro_line_at[1]
                                    : UINT32_MAX;
            vm->intro_until_ms = now_ms + 1000u + 1500u * lines;
            if (vm->intro_hold || vm->intro_user) vm->intro_until_ms = UINT32_MAX;
            vm->phase = YAHBS_VM_INTRO;
            vm->pc++;
            return true;
        }
        if (in.op == YAHBS_OP_END) {
            vm->phase = YAHBS_VM_END;
            return true;
        }
        if (in.op == YAHBS_OP_JUMP) {
            if (in.flags & YAHBS_F_COND) {
                const char *var = NULL;
                const char *want = yahbs_pack_str(in.d, NULL);
                if (!yahbs_pack_var(in.c, &var) || !var || !want || in.c >= 2) {
                    gate(vm, true, false, "%s:%u 变量条件损坏", scene_name(vm->scene), in.line);
                    return false;
                }
                if (strcmp(vm->vars[in.c], want) != 0) {
                    vm->pc++;
                    continue;
                }
            }
            vm->scene = (uint8_t)in.b;
            vm->pc = in.a;
            continue;
        }
        if (in.op == YAHBS_OP_SCENE) {
            vm->scene = (uint8_t)in.a;
            vm->pc = 0;
            continue;
        }
        if (in.op == YAHBS_OP_SETVAR) {
            const char *val = yahbs_pack_str(in.b, NULL);
            if (!val || strlen(val) >= YAHBS_VAR_BYTES || in.a >= 2) {
                gate(vm, true, false, "%s:%u setVar 失败", scene_name(vm->scene), in.line);
                return false;
            }
            strcpy(vm->vars[in.a], val);
            vm->pc++;
            continue;
        }
        if (in.op == YAHBS_OP_BG || in.op == YAHBS_OP_FIG) {
            yahbs_stage_t ns = vm->stage;
            if (in.op == YAHBS_OP_BG) {
                ns.bg = (int32_t)in.a;
            } else {
                if (in.a > 2) {
                    gate(vm, true, false, "%s:%u 立绘槽位 %u", scene_name(vm->scene),
                         in.line, (unsigned)in.a);
                    return false;
                }
                ns.fig[in.a] = in.b == 0xFFFFFFFFu ? -1 : (int32_t)in.b;
            }
            char serr[96] = {0};
            if (!yahbs_stage_validate(&ns, serr, sizeof(serr))) {
                gate(vm, true, false, "%s:%u %s 校验失败: %s", scene_name(vm->scene),
                     in.line, op_name(in.op), serr);
                return false;
            }
            vm->stage = ns;
            // The frozen pack stores the builder defaults for every BG/FIG
            // change (1000/200 ms); the source scripts do not specify a
            // duration.  The product rule is first-frame-complete: map those
            // defaults to an instant commit and keep explicit non-defaults.
            uint16_t fade = (uint16_t)in.d;
            if (in.op == YAHBS_OP_BG && fade == 1000) fade = 0;
            if (in.op == YAHBS_OP_FIG && fade == 200) fade = 0;
            vm->stage_fade_ms = fade;
            vm->pc++;
            if (in.flags & YAHBS_F_NEXT) {
                if (vm->fast_forward) continue;
                vm->phase = YAHBS_VM_TWEEN;
                return true;
            }
            continue;
        }
        if (in.op == YAHBS_OP_BGM) {
            bool stop = in.a == 0xFFFFFFFFu;
            if (!stop) {
                yahbs_asset_t a;
                if (!yahbs_pack_asset(in.a, &a) || a.kind != YAHBS_KIND_BGM) {
                    gate(vm, true, false, "%s:%u BGM 资源类别无效",
                         scene_name(vm->scene), in.line);
                    return false;
                }
            }
            if (vm->fast_forward) {
                vm->bgm = stop ? -1 : (int32_t)in.a;
                vm->pc++;
                continue;
            }
            bool ok = stop ? yahbs_audio_stop_bgm((uint16_t)in.d)
                           : yahbs_audio_play_bgm((int32_t)in.a, (uint16_t)in.d,
                                                  (uint8_t)in.c);
            uint32_t token = yahbs_audio_gen(YAHBS_AUDIO_CH_BGM);
            if (!ok || token == 0) {
                gate(vm, true, false, "%s:%u BGM 命令入队失败",
                     scene_name(vm->scene), in.line);
                return false;
            }
            vm->audio_pending = true;
            vm->audio_token = token;
            vm->audio_deadline_ms = now_ms + 2500u;
            vm->audio_asset = stop ? -1 : (int32_t)in.a;
            vm->audio_ch = YAHBS_AUDIO_CH_BGM;
            vm->audio_stop = stop;
            vm->phase = YAHBS_VM_AUDIO_WAIT;
            return true;
        }
        if (in.op == YAHBS_OP_SE || in.op == YAHBS_OP_STOPSE) {
            const char *id = yahbs_pack_str(in.b, NULL);
            if (!id) id = "";
            bool stop = in.op == YAHBS_OP_STOPSE;
            bool rain = strcmp(id, "rain") == 0;
            if (!stop) {
                yahbs_asset_t a;
                if (!yahbs_pack_asset(in.a, &a) || a.kind != YAHBS_KIND_SE) {
                    gate(vm, true, false, "%s:%u 效果音资源类别无效",
                         scene_name(vm->scene), in.line);
                    return false;
                }
            }
            if (vm->fast_forward) {
                vm->pc++;
                continue;
            }
            bool ok;
            uint8_t ch;
            if (stop) {
                ch = rain ? YAHBS_AUDIO_CH_AMB : YAHBS_AUDIO_CH_SE;
                ok = rain ? yahbs_audio_stop_amb(300) : yahbs_audio_stop_se(300);
            } else if (rain) {
                ch = YAHBS_AUDIO_CH_AMB;
                ok = yahbs_audio_play_amb((int32_t)in.a, (uint8_t)in.c, 300);
            } else {
                ch = YAHBS_AUDIO_CH_SE;
                ok = yahbs_audio_play_se((int32_t)in.a, (uint8_t)in.c);
            }
            uint32_t token = yahbs_audio_gen(ch);
            if (!ok || token == 0) {
                gate(vm, true, false, "%s:%u 效果音入队失败",
                     scene_name(vm->scene), in.line);
                return false;
            }
            vm->audio_pending = true;
            vm->audio_token = token;
            vm->audio_deadline_ms = now_ms + 2500u;
            vm->audio_asset = stop ? -1 : (int32_t)in.a;
            vm->audio_ch = ch;
            vm->audio_stop = stop;
            vm->phase = YAHBS_VM_AUDIO_WAIT;
            return true;
        }
        if (in.op == YAHBS_OP_UNLOCK) {
            char serr[96] = {0};
            if (!yahbs_unlock_mark(in.a, vm->unlock, serr, sizeof(serr))) {
                gate(vm, true, false, "%s:%u unlockCg: %s", scene_name(vm->scene),
                     in.line, serr);
                return false;
            }
            vm->pc++;
            continue;
        }
        if (in.op == YAHBS_OP_PIXI) {
            yahbs_stage_t ns = vm->stage;
            ns.rain = in.a == 1;
            char serr[64] = {0};
            if (!yahbs_stage_validate(&ns, serr, sizeof(serr))) {
                gate(vm, true, false, "%s:%u pixi: %s", scene_name(vm->scene),
                     in.line, serr);
                return false;
            }
            vm->stage = ns;
            vm->stage_fade_ms = 0;
            vm->pc++;
            continue;
        }
        gate(vm, true, false, "%s:%u 未实现指令 %u", scene_name(vm->scene), in.line,
             (unsigned)in.op);
        return false;
    }
    gate(vm, true, false, "场景 %s 连续执行超过上限", scene_name(vm->scene));
    return false;
}

bool yahbs_vm_begin(yahbs_vm_t *vm, uint32_t now_ms, char *err, size_t errlen)
{
    vm->scene = 0;
    vm->pc = 0;
    vm->phase = YAHBS_VM_NONE;
    strcpy(vm->vars[0], "none");
    strcpy(vm->vars[1], "none");
    vm->bgm = -1;
    vm->audio_pending = false;
    vm->stage_fade_ms = 0;
    yahbs_unlock_load(vm->unlock);
    yahbs_stage_get(&vm->stage);
    return exec(vm, now_ms, err, errlen);
}

bool yahbs_vm_resume(yahbs_vm_t *vm, uint32_t now_ms, char *err, size_t errlen)
{
    if (vm->phase == YAHBS_VM_GATE || vm->phase == YAHBS_VM_END) return true;
    return exec(vm, now_ms, err, errlen);
}

bool yahbs_vm_advance(yahbs_vm_t *vm, uint32_t now_ms, char *err, size_t errlen)
{
    if (vm->phase != YAHBS_VM_ADVANCE) return true;
    if ((uint32_t)vm->page + 1 < vm->pages.page_count) {
        vm->page++;
        return true;
    }
    vm->pc++;
    return exec(vm, now_ms, err, errlen);
}

bool yahbs_vm_fast_advance(yahbs_vm_t *vm, uint32_t now_ms, char *err, size_t errlen)
{
    if (!vm) return false;
    if (vm->phase == YAHBS_VM_ADVANCE) {
        if ((uint32_t)vm->page + 1 < vm->pages.page_count) {
            vm->page++;
            return true;
        }
        vm->pc++;
    } else if (vm->phase == YAHBS_VM_TWEEN) {
        vm->phase = YAHBS_VM_NONE;   // pc already advanced by BG/FIG
    } else if (vm->phase == YAHBS_VM_AUDIO_WAIT) {
        vm->phase = YAHBS_VM_NONE;
        vm->pc++;
    } else {
        return true;
    }
    vm->fast_forward = true;
    bool ok = exec(vm, now_ms, err, errlen);
    vm->fast_forward = false;
    return ok;
}

bool yahbs_vm_choose(yahbs_vm_t *vm, int idx, uint32_t now_ms, char *err, size_t errlen)
{
    if (vm->phase != YAHBS_VM_CHOICE || idx < 0 || idx >= vm->choice_count) {
        return false;
    }
    yahbs_choice_t c;
    if (!yahbs_pack_choice(vm->choice_first + (uint32_t)idx, &c)) {
        gate(vm, true, false, "选项 %d 读取失败", idx);
        return false;
    }
    if (c.flags & YAHBS_CHOICE_GATE) {
        gate(vm, false, true,
             "该选项指向未移植的翻译剧本（en/ 或 zh_TW/）；本移植只包含简体中文源。");
        return false;
    }
    if (c.flags & YAHBS_CHOICE_SCENE) {
        vm->scene = (uint8_t)c.scene;
        vm->pc = 0;
    } else {
        vm->scene = (uint8_t)c.scene;
        vm->pc = c.pc;
    }
    vm->choice_sel = (uint8_t)idx;
    vm->phase = YAHBS_VM_NONE;
    return exec(vm, now_ms, err, errlen);
}

uint8_t yahbs_vm_intro_line_alpha(const yahbs_vm_t *vm, uint8_t line,
                                  uint32_t now_ms)
{
    if (!vm || vm->phase != YAHBS_VM_INTRO || line >= vm->intro_lines) return 0;
    uint32_t start = vm->intro_line_at[line];
    if (start == UINT32_MAX || now_ms < start) return 0;
    return intro_ease_out(now_ms - start);
}

bool yahbs_vm_intro_blocking(const yahbs_vm_t *vm, uint32_t now_ms)
{
    return vm && vm->phase == YAHBS_VM_INTRO &&
           now_ms < vm->intro_block_until_ms;
}

bool yahbs_vm_intro_ok(yahbs_vm_t *vm, uint32_t now_ms, char *err, size_t errlen)
{
    if (!vm || vm->phase != YAHBS_VM_INTRO) return false;
    if (vm->intro_user) {
        bool any_future = false;
        for (uint8_t i = 0; i < vm->intro_lines; i++)
            if (vm->intro_delay[i] > 0) any_future = true;
        if (any_future && !vm->intro_user_revealed) {
            vm->intro_user_revealed = true;
            for (uint8_t i = 0; i < vm->intro_lines; i++) {
                vm->intro_delay[i] = 0;
                vm->intro_line_at[i] = now_ms;
            }
            intro_update_visible(vm, now_ms);
            return true;
        }
        vm->phase = YAHBS_VM_NONE;
        return exec(vm, now_ms, err, errlen);
    }
    uint32_t last_old = vm->intro_delay[vm->intro_lines - 1];
    for (uint8_t i = 0; i < vm->intro_lines; i++) {
        if (vm->intro_delay[i] > 0) {
            vm->intro_delay[i] = vm->intro_delay[i] > 1500u
                                     ? vm->intro_delay[i] - 1500u
                                     : 0;
            vm->intro_line_at[i] = vm->intro_start_ms + vm->intro_delay[i];
        }
    }
    // The source T() checks the *old* last-line delay: pe === 0 unmounts
    // immediately; pe > 0 schedules its A timeout after b.  Do not conflate
    // "all delays are now zero" with the source unmount edge.
    if (last_old == 0) {
        vm->phase = YAHBS_VM_NONE;
        return exec(vm, now_ms, err, errlen);
    }
    vm->intro_b_ms = vm->intro_b_ms > 1500u ? vm->intro_b_ms - 1500u : 0;
    vm->intro_block_until_ms = now_ms + vm->intro_b_ms;
    if (!vm->intro_hold) vm->intro_until_ms = vm->intro_block_until_ms;
    intro_update_visible(vm, now_ms);
    return true;
}

static bool finish_audio(yahbs_vm_t *vm, uint32_t now_ms, char *err,
                         size_t errlen)
{
    int r = yahbs_audio_req_poll(vm->audio_ch, vm->audio_token,
                                 vm->audio_stop, err, errlen);
    if (r == 0) {
        if (now_ms >= vm->audio_deadline_ms) {
            gate(vm, true, false, "%s:%u 音频起播/停止超时",
                 scene_name(vm->scene), vm->line);
            return false;
        }
        return true;
    }
    if (r < 0) {
        gate(vm, true, false, "%s:%u %s", scene_name(vm->scene), vm->line,
             err && err[0] ? err : "音频请求失败");
        return false;
    }
    if (vm->audio_ch == YAHBS_AUDIO_CH_BGM) {
        vm->bgm = vm->audio_stop ? -1 : vm->audio_asset;
    }
    vm->audio_pending = false;
    vm->pc++;
    vm->phase = YAHBS_VM_NONE;
    return exec(vm, now_ms, err, errlen);
}

bool yahbs_vm_tick(yahbs_vm_t *vm, uint32_t now_ms, char *err, size_t errlen)
{
    if (vm->phase == YAHBS_VM_AUDIO_WAIT) {
        if (!finish_audio(vm, now_ms, err, errlen)) return false;
        return true;
    }
    if (vm->phase == YAHBS_VM_TWEEN) {
        yahbs_stage_animate(now_ms);
        if (!yahbs_stage_busy()) return exec(vm, now_ms, err, errlen);
        return true;
    }
    if (vm->phase == YAHBS_VM_INTRO) {
        intro_update_visible(vm, now_ms);
        if (!vm->intro_hold && !vm->intro_user && now_ms >= vm->intro_until_ms) {
            vm->phase = YAHBS_VM_NONE;
            return exec(vm, now_ms, err, errlen);
        }
    }
    return true;
}

void yahbs_vm_gate_ok(yahbs_vm_t *vm, bool *to_title, uint32_t now_ms,
                      char *err, size_t errlen)
{
    if (vm->phase != YAHBS_VM_GATE) return;
    if (vm->gate_to_choice) {
        vm->phase = YAHBS_VM_CHOICE;
        return;
    }
    if (vm->gate_fatal) {
        if (to_title) *to_title = true;
        return;
    }
    vm->phase = YAHBS_VM_NONE;
    exec(vm, now_ms, err, errlen);
}

bool yahbs_vm_set_font(yahbs_vm_t *vm, const yahbs_metrics_t *metrics,
                       uint8_t px, char *err, size_t errlen)
{
    if ((px != 16 && px != 20) || !metrics) return false;
    uint16_t start = 0;
    if (vm->pages.page_count > vm->page &&
        vm->pages.pages[vm->page].line_count > 0) {
        start = vm->pages.pages[vm->page].lines[0].start;
    }
    yahbs_metrics_t nm = *metrics;
    int lh = nm.line_height > 0 ? nm.line_height : 1;
    int maxl = vm->text_h / lh;
    if (maxl < 1) maxl = 1;
    if (maxl > YAHBS_MAX_LINES) maxl = YAHBS_MAX_LINES;
    yahbs_paginated_t pg;
    if (!yahbs_text_paginate(vm->text, vm->text_len, &nm, vm->text_w, maxl, &pg)) {
        set_err(err, errlen, "换字号后分页失败 (U+%04X)", (unsigned)pg.missing_cp);
        return false;
    }
    vm->font_px = px;
    vm->metrics = nm;
    vm->pages = pg;
    vm->page = 0;
    for (uint32_t i = 0; i < pg.page_count; i++) {
        if (pg.pages[i].line_count > 0 && pg.pages[i].lines[0].start == start) {
            vm->page = (uint16_t)i;
            break;
        }
        if (pg.pages[i].line_count > 0 && pg.pages[i].lines[0].start < start &&
            start < pg.pages[i].end) {
            vm->page = (uint16_t)i;
        }
    }
    return true;
}

bool yahbs_vm_fill_save(const yahbs_vm_t *vm, yahbs_save_t *st)
{
    if (!vm || !st) return false;
    memset(st, 0, sizeof(*st));
    st->scene = vm->scene;
    st->pc = vm->pc;
    st->page = vm->page;
    st->page_off = (vm->pages.page_count > vm->page &&
                    vm->pages.pages[vm->page].line_count > 0)
                       ? vm->pages.pages[vm->page].lines[0].start
                       : 0;
    st->bg = vm->stage.bg;
    for (int i = 0; i < 3; i++) st->fig[i] = vm->stage.fig[i];
    st->bgm = vm->bgm;
    st->rain = vm->stage.rain;
    st->font_px = vm->font_px;
    st->master = vm->master;
    snprintf(st->night, sizeof(st->night), "%s", vm->vars[0]);
    snprintf(st->skin, sizeof(st->skin), "%s", vm->vars[1]);
    memcpy(st->unlock, vm->unlock, sizeof(st->unlock));
    return true;
}

bool yahbs_vm_load(yahbs_vm_t *vm, const yahbs_save_t *st,
                   const yahbs_metrics_t *metrics, uint32_t now_ms,
                   char *err, size_t errlen)
{
    if (!vm || !st || !metrics) return false;
    yahbs_vm_t *tmp = &s_load_tmp;
    *tmp = *vm;
    tmp->scene = st->scene;
    tmp->pc = st->pc;
    tmp->font_px = (st->font_px == 20) ? 20 : 16;
    tmp->master = st->master;
    tmp->metrics = *metrics;
    strncpy(tmp->vars[0], st->night, sizeof(tmp->vars[0]) - 1);
    strncpy(tmp->vars[1], st->skin, sizeof(tmp->vars[1]) - 1);
    tmp->vars[0][sizeof(tmp->vars[0]) - 1] = 0;
    tmp->vars[1][sizeof(tmp->vars[1]) - 1] = 0;
    yahbs_instr_t in;
    if (!yahbs_pack_instr(st->scene, st->pc, &in) || in.op != YAHBS_OP_SAY) {
        set_err(err, errlen, "存档位置不是对白指令");
        return false;
    }
    const char *sp = yahbs_pack_str(in.a, NULL);
    if (!sp || strlen(sp) >= sizeof(tmp->speaker)) {
        set_err(err, errlen, "存档姓名无效");
        return false;
    }
    strcpy(tmp->speaker, sp);
    if (!set_current_text(tmp, in.b, in.c, err, errlen)) return false;
    if (st->page >= tmp->pages.page_count) {
        set_err(err, errlen, "存档页号超出正文分页");
        return false;
    }
    uint16_t start = tmp->pages.pages[st->page].line_count
                         ? tmp->pages.pages[st->page].lines[0].start
                         : 0;
    if (start != st->page_off) {
        set_err(err, errlen, "存档页锚点与重新分页不一致");
        return false;
    }
    tmp->page = st->page;
    tmp->line = in.line;
    yahbs_stage_t ns;
    memset(&ns, 0, sizeof(ns));
    ns.bg = st->bg;
    for (int i = 0; i < 3; i++) ns.fig[i] = st->fig[i];
    ns.logo = -1;
    ns.rain = st->rain;
    ns.visible = true;
    char serr[96] = {0};
    if (!yahbs_stage_validate(&ns, serr, sizeof(serr))) {
        set_err(err, errlen, "存档舞台资源校验失败: %s", serr);
        return false;
    }
    if (st->bgm < -1) {
        set_err(err, errlen, "存档 BGM 资源号无效");
        return false;
    }
    if (st->bgm >= 0) {
        yahbs_asset_t a;
        if (!yahbs_pack_asset((uint32_t)st->bgm, &a) || a.kind != YAHBS_KIND_BGM) {
            set_err(err, errlen, "存档 BGM 无效");
            return false;
        }
    }
    if (st->rain) {
        uint32_t rain = 0;
        yahbs_asset_t a;
        if (!yahbs_pack_find_asset("rain.mp3", &rain) ||
            !yahbs_pack_asset(rain, &a) || a.kind != YAHBS_KIND_SE) {
            set_err(err, errlen, "存档雨声资源无效");
            return false;
        }
    }
    if (!yahbs_audio_can_enqueue(2)) {
        set_err(err, errlen, "音频命令队列忙，暂不能载入存档");
        return false;
    }
    tmp->stage = ns;
    tmp->bgm = st->bgm;
    tmp->phase = YAHBS_VM_ADVANCE;
    tmp->audio_pending = false;
    tmp->stage_fade_ms = 0;
    tmp->hist_count = 0;
    tmp->hist_head = 0;
    tmp->fast_forward = false;
    *vm = *tmp;
    (void)now_ms;
    return true;
}

const char *yahbs_vm_scene_name(const yahbs_vm_t *vm)
{
    return scene_name(vm ? vm->scene : 0);
}

bool yahbs_vm_is_good_end(const yahbs_vm_t *vm)
{
    return vm && strcmp(scene_name(vm->scene), "good_end") == 0;
}
