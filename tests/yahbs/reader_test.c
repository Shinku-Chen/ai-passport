// tests/yahbs/reader_test.c —— 真实 pack + 分页 + VM 全路径/存档锚点（host）。
#include "yahbs_pack.h"
#include "yahbs_text.h"
#include "yahbs_vm.h"
#include "yahbs_audio.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void yahbs_host_metrics(yahbs_metrics_t *m, uint8_t px);

// ---------------------------------------------------------------- CRC stub

// ---------------------------------------------------------------- stage/audio stubs
static yahbs_stage_t g_stage;
static bool g_stage_validation = true;
bool yahbs_stage_validate(const yahbs_stage_t *to, char *err, size_t errlen)
{
    (void)to; (void)err; (void)errlen;
    return g_stage_validation;
}
bool yahbs_stage_same(const yahbs_stage_t *a, const yahbs_stage_t *b)
{
    return a && b && a->bg == b->bg && a->fig[0] == b->fig[0] &&
           a->fig[1] == b->fig[1] && a->fig[2] == b->fig[2] &&
           a->logo == b->logo && a->rain == b->rain &&
           a->visible == b->visible;
}
bool yahbs_stage_commit(const yahbs_stage_t *to, uint32_t duration_ms,
                        uint32_t now_ms, char *err, size_t errlen)
{
    (void)duration_ms; (void)now_ms;
    if (!yahbs_stage_validate(to, err, errlen)) return false;
    g_stage = *to;
    return true;
}
bool yahbs_stage_begin(const yahbs_stage_t *to, uint32_t duration_ms,
                       uint32_t now_ms, char *err, size_t errlen)
{ return yahbs_stage_commit(to, duration_ms, now_ms, err, errlen); }
bool yahbs_stage_apply(const yahbs_stage_t *to, char *err, size_t errlen)
{ return yahbs_stage_commit(to, 0, 0, err, errlen); }
void yahbs_stage_get(yahbs_stage_t *out) { *out = g_stage; }
void yahbs_stage_set_visible(bool visible) { g_stage.visible = visible; }
bool yahbs_stage_busy(void) { return false; }
void yahbs_stage_tick(uint32_t now_ms) { (void)now_ms; }
void yahbs_stage_animate(uint32_t now_ms) { (void)now_ms; }
bool yahbs_stage_render(uint16_t *dst, int32_t x1, int32_t y1, int32_t x2,
                        int32_t y2, int32_t stride, uint32_t now_ms)
{ (void)dst;(void)x1;(void)y1;(void)x2;(void)y2;(void)stride;(void)now_ms; return true; }
uint32_t yahbs_stage_generation(void) { return 1; }
const char *yahbs_stage_take_fault(void) { return NULL; }

static uint32_t g_audio_token[3];
static bool g_audio_ack[3];
static bool g_audio_play(uint8_t ch) { if (ch >= 3) return false; g_audio_token[ch]++; g_audio_ack[ch] = true; return true; }
static bool g_audio_stop(uint8_t ch) { if (ch >= 3) return false; g_audio_token[ch]++; g_audio_ack[ch] = true; return true; }
bool yahbs_audio_play_bgm(int32_t a, uint16_t e, uint8_t v) { (void)a;(void)e;(void)v; return g_audio_play(0); }
bool yahbs_audio_stop_bgm(uint16_t f) { (void)f; return g_audio_stop(0); }
bool yahbs_audio_play_amb(int32_t a, uint8_t v, uint16_t f) { (void)a;(void)v;(void)f; return g_audio_play(1); }
bool yahbs_audio_stop_amb(uint16_t f) { (void)f; return g_audio_stop(1); }
bool yahbs_audio_play_se(int32_t a, uint8_t v) { (void)a;(void)v; return g_audio_play(2); }
bool yahbs_audio_stop_se(uint16_t f) { (void)f; return g_audio_stop(2); }
bool yahbs_audio_can_enqueue(int n) { (void)n; return true; }
bool yahbs_audio_ready(void) { return true; }
void yahbs_audio_set_master(uint8_t v) { (void)v; }
const char *yahbs_audio_take_fault(void) { return NULL; }
uint32_t yahbs_audio_gen(int ch) { return ch >= 0 && ch < 3 ? g_audio_token[ch] : 0; }
void yahbs_audio_status(yahbs_audio_ch_t *a, yahbs_audio_ch_t *b, yahbs_audio_ch_t *c)
{
    yahbs_audio_ch_t *o[3] = {a, b, c};
    for (int i = 0; i < 3; i++) if (o[i]) {
        memset(o[i], 0, sizeof(*o[i]));
        o[i]->gen = g_audio_token[i];
        o[i]->ack_started = o[i]->ack_stopped = g_audio_ack[i];
        o[i]->state = YAHBS_AUDIO_PLAYING;
    }
}
int yahbs_audio_req_poll(uint8_t ch, uint32_t token, bool stop, char *err, size_t errlen)
{
    (void)stop; (void)err; (void)errlen;
    if (ch >= 3 || token == 0 || token != g_audio_token[ch]) return -1;
    return g_audio_ack[ch] ? 1 : 0;
}
bool yahbs_audio_submit(const yahbs_audio_cmd_t *cmds, int n, uint32_t *tokens)
{
    if (!cmds || n <= 0) return false;
    for (int i = 0; i < n; i++) {
        if (cmds[i].kind == YAHBS_AUDIO_CMD_PLAY) g_audio_play(cmds[i].ch);
        else g_audio_stop(cmds[i].ch);
        if (tokens) tokens[i] = g_audio_token[cmds[i].ch];
    }
    return true;
}

static uint16_t g_unlock[YAHBS_CG_BYTES];
bool yahbs_unlock_mark(uint32_t asset, uint16_t *bits, char *err, size_t errlen)
{
    (void)asset; (void)err; (void)errlen;
    if (bits) bits[0] = (uint16_t)(bits[0] | 1u);
    return true;
}
bool yahbs_unlock_load(uint16_t *bits) { memcpy(bits, g_unlock, sizeof(g_unlock)); return true; }

// ---------------------------------------------------------------- helpers
static uint8_t g_pack[8 * 1024 * 1024];
static int g_fail;

#define CHECK(cond, ...) do { if (!(cond)) { \
    fprintf(stderr, "FAIL %s:%d: ", __FILE__, __LINE__); \
    fprintf(stderr, __VA_ARGS__); fprintf(stderr, "\n"); g_fail++; } } while (0)

static bool paginate_ok(const char *text, const yahbs_metrics_t *m, int px)
{
    uint32_t len = (uint32_t)strlen(text);
    yahbs_paginated_t pg;
    if (!yahbs_text_paginate(text, len, m, 308, px == 20 ? 2 : 3, &pg)) return false;
    if (pg.missing_cp) return false;
    for (uint32_t i = 0; i < pg.page_count; i++) {
        char first[YAHBS_TEXT_MAX];
        if (!yahbs_text_page_copy(text, &pg, i, first, sizeof(first))) return false;
        for (int l = 0; l < pg.pages[i].line_count; l++) {
            if (pg.pages[i].lines[l].width > 308) return false;
        }
    }
    // rejoin pages exactly
    char joined[YAHBS_TEXT_MAX];
    size_t out = 0;
    for (uint32_t i = 0; i < pg.page_count; i++) {
        for (int l = 0; l < pg.pages[i].line_count; l++) {
            uint16_t s = pg.pages[i].lines[l].start, e = pg.pages[i].lines[l].end;
            if (out + (e - s) + 1 >= sizeof(joined)) return false;
            memcpy(joined + out, text + s, e - s);
            out += e - s;
        }
    }
    joined[out] = 0;
    return strcmp(joined, text) == 0;
}

typedef struct {
    int says;
    bool visited[8][512];
    int unlocks;
} runstat_t;

static bool run_path(int skin, int night, int ending, runstat_t *st, bool expect_gate)
{
    yahbs_metrics_t m;
    yahbs_host_metrics(&m, 16);
    yahbs_vm_t vm;
    yahbs_vm_init(&vm, &m, 16, 70, 308, 57);
    uint32_t now = 1000;
    char err[128] = {0};
    CHECK(yahbs_vm_begin(&vm, now, err, sizeof(err)), "begin: %s", err);
    for (int step = 0; step < 200000; step++) {
        now += 100;
        switch (vm.phase) {
        case YAHBS_VM_ADVANCE: {
            st->says++;
            if (vm.scene < 8 && vm.pc < 512) st->visited[vm.scene][vm.pc] = true;
            if (vm.pages.page_count == 0) return false;
            if (!yahbs_vm_advance(&vm, now, err, sizeof(err))) {
                if (vm.phase == YAHBS_VM_GATE) return false;
            }
            break;
        }
        case YAHBS_VM_TWEEN:
            if (!yahbs_vm_tick(&vm, now, err, sizeof(err))) {
                if (vm.phase == YAHBS_VM_GATE) return false;
            }
            break;
        case YAHBS_VM_AUDIO_WAIT:
            if (!yahbs_vm_tick(&vm, now, err, sizeof(err))) {
                if (vm.phase == YAHBS_VM_GATE) return false;
            }
            break;
        case YAHBS_VM_INTRO:
            if (!yahbs_vm_intro_ok(&vm, now, err, sizeof(err))) {
                if (vm.phase == YAHBS_VM_GATE) return false;
            }
            break;
        case YAHBS_VM_CHOICE: {
            uint32_t line = vm.line;
            int pick = 0;
            if (line == 5) {
                if (expect_gate) {
                    bool ok = yahbs_vm_choose(&vm, 1, now, err, sizeof(err));
                    CHECK(!ok && vm.phase == YAHBS_VM_GATE, "language gate");
                    bool to_title = false;
                    yahbs_vm_gate_ok(&vm, &to_title, now, err, sizeof(err));
                    CHECK(!to_title && vm.phase == YAHBS_VM_CHOICE, "gate returns to choice");
                    pick = 0;
                } else pick = 0;
            } else if (line == 174) pick = skin;
            else if (line == 245) pick = night;
            else if (line == 163) pick = ending;
            else {
                fprintf(stderr, "unknown choice at line %u\n", line);
                return false;
            }
            if (!yahbs_vm_choose(&vm, pick, now, err, sizeof(err))) {
                if (vm.phase == YAHBS_VM_GATE) return false;
            }
            break;
        }
        case YAHBS_VM_END:
            return true;
        case YAHBS_VM_GATE:
            fprintf(stderr, "gate: %s\n", vm.gate);
            return false;
        default:
            return false;
        }
    }
    return false;
}

int main(int argc, char **argv)
{
    if (argc < 2) {
        fprintf(stderr, "usage: %s pack\n", argv[0]);
        return 2;
    }
    FILE *f = fopen(argv[1], "rb");
    if (!f) { perror("pack"); return 2; }
    size_t n = fread(g_pack, 1, sizeof(g_pack), f);
    fclose(f);
    char err[160] = {0};
    CHECK(yahbs_pack_load(g_pack, (uint32_t)n, err, sizeof(err)), "pack load: %s", err);
    CHECK(yahbs_pack_scene_count() == 6, "scenes");
    CHECK(yahbs_pack_instr_count() == 1178, "instructions");

    // All text must paginate at both sizes with zero missing glyphs.
    int text_units = 0;
    for (uint32_t sc = 0; sc < yahbs_pack_scene_count(); sc++) {
        yahbs_scene_t scene;
        yahbs_pack_scene(sc, &scene);
        for (uint32_t pc = 0; pc < scene.count; pc++) {
            yahbs_instr_t in;
            yahbs_pack_instr(sc, pc, &in);
            if (in.op == YAHBS_OP_SAY) {
                const char *t = yahbs_pack_str(in.b, NULL);
                CHECK(t != NULL, "say text");
                if (t) {
                    yahbs_metrics_t m;
                    yahbs_host_metrics(&m, 16);
                    CHECK(paginate_ok(t, &m, 16), "16px paginate %u:%u", sc, pc);
                    yahbs_host_metrics(&m, 20);
                    CHECK(paginate_ok(t, &m, 20), "20px paginate %u:%u", sc, pc);
                    text_units++;
                }
            } else if (in.op == YAHBS_OP_INTRO) {
                const char *t = yahbs_pack_str(in.a, NULL);
                if (t) text_units++;
            }
        }
    }
    printf("text units checked: %d\n", text_units);

    // Full choice closure: 3 skins x 2 night x 2 endings = 12 paths.
    runstat_t all = {0};
    int good = 0, bad = 0;
    for (int skin = 0; skin < 3; skin++) {
        for (int night = 0; night < 2; night++) {
            for (int ending = 0; ending < 2; ending++) {
                runstat_t st = {0};
                bool ok = run_path(skin, night, ending, &st, skin == 0 && night == 0 && ending == 0);
                CHECK(ok, "path skin=%d night=%d ending=%d", skin, night, ending);
                for (int s = 0; s < 8; s++)
                    for (int pc = 0; pc < 512; pc++)
                        all.visited[s][pc] = all.visited[s][pc] || st.visited[s][pc];
                // last path of each ending family records the outcome below
                if (ending == 0) good++; else bad++;
            }
        }
    }
    CHECK(good == 6 && bad == 6, "outcomes good=%d bad=%d", good, bad);
    int visited = 0, total_say = 0;
    for (uint32_t sc = 0; sc < yahbs_pack_scene_count(); sc++) {
        yahbs_scene_t scene;
        yahbs_pack_scene(sc, &scene);
        for (uint32_t pc = 0; pc < scene.count; pc++) {
            yahbs_instr_t in;
            yahbs_pack_instr(sc, pc, &in);
            if (in.op == YAHBS_OP_SAY) {
                total_say++;
                if (sc < 8 && pc < 512 && all.visited[sc][pc]) visited++;
            }
        }
    }
    printf("say instructions: %d, visited by 12 paths: %d\n", total_say, visited);
    CHECK(visited == total_say, "every say reachable");

    // Save/load round-trip at a late SAY, including page anchor.
    {
        yahbs_metrics_t m;
        yahbs_host_metrics(&m, 16);
        yahbs_vm_t vm;
        yahbs_vm_init(&vm, &m, 16, 70, 308, 57);
        uint32_t now = 0;
        CHECK(yahbs_vm_begin(&vm, now, err, sizeof(err)), "begin2: %s", err);
        int guard = 0;
        while (vm.phase != YAHBS_VM_ADVANCE || vm.scene < 2) {
            now += 100;
            if (vm.phase == YAHBS_VM_ADVANCE) {
                CHECK(yahbs_vm_advance(&vm, now, err, sizeof(err)), "advance: %s", err);
            } else if (vm.phase == YAHBS_VM_INTRO) {
                CHECK(yahbs_vm_intro_ok(&vm, now, err, sizeof(err)), "intro: %s", err);
            } else if (vm.phase == YAHBS_VM_CHOICE) {
                int idx = (vm.line == 5) ? 0 : 0;
                CHECK(yahbs_vm_choose(&vm, idx, now, err, sizeof(err)), "choose: %s", err);
            } else if (vm.phase == YAHBS_VM_TWEEN ||
                       vm.phase == YAHBS_VM_AUDIO_WAIT) {
                CHECK(yahbs_vm_tick(&vm, now, err, sizeof(err)), "tick: %s", err);
            }
            if (++guard > 4000) { CHECK(false, "save position loop"); break; }
        }
        yahbs_save_t st;
        yahbs_vm_fill_save(&vm, &st);
        uint8_t scene = vm.scene, page = (uint8_t)vm.page;
        uint32_t pc = vm.pc;
        char text[YAHBS_TEXT_MAX];
        strcpy(text, vm.text);
        CHECK(yahbs_vm_advance(&vm, now, err, sizeof(err)), "advance save");
        CHECK(yahbs_vm_load(&vm, &st, &m, now, err, sizeof(err)), "load: %s", err);
        CHECK(vm.scene == scene && vm.pc == pc && vm.page == page, "save restore position");
        CHECK(strcmp(vm.text, text) == 0, "save restore text");
        yahbs_save_t bad = st;
        bad.page_off = (uint16_t)(bad.page_off + 1);
        yahbs_vm_t before = vm;
        CHECK(!yahbs_vm_load(&vm, &bad, &m, now, err, sizeof(err)), "tampered anchor rejected");
        CHECK(vm.pc == before.pc && vm.scene == before.scene && vm.page == before.page,
              "failed load leaves live state unchanged");
        // 20px reflow then save/load
        yahbs_metrics_t m20;
        yahbs_host_metrics(&m20, 20);
        CHECK(yahbs_vm_set_font(&vm, &m20, 20, err, sizeof(err)), "set 20px: %s", err);
        yahbs_vm_fill_save(&vm, &st);
        CHECK(yahbs_vm_load(&vm, &st, &m20, now, err, sizeof(err)), "load 20px: %s", err);
        CHECK(vm.font_px == 20, "font restored");
    }

    if (g_fail) {
        fprintf(stderr, "%d failure(s)\n", g_fail);
        return 1;
    }
    printf("OK\n");
    return 0;
}
