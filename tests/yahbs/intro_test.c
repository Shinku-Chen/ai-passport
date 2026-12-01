// tests/yahbs/intro_test.c -- CSS delay/fade + hold/userForward state machine.
#include "yahbs_pack.h"
#include "yahbs_vm.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int g_fail;
#define CHECK(cond, ...) do { if (!(cond)) { \
    fprintf(stderr, "FAIL %s:%d: ", __FILE__, __LINE__); \
    fprintf(stderr, __VA_ARGS__); fprintf(stderr, "\n"); g_fail++; } } while (0)

// Minimal link-time boundary for the real VM; this test exercises intro state,
// not stage/audio side effects.
bool yahbs_stage_validate(const yahbs_stage_t *to, char *err, size_t errlen)
{ (void)to; (void)err; (void)errlen; return true; }
bool yahbs_stage_begin(const yahbs_stage_t *to, uint32_t duration_ms,
                       uint32_t now_ms, char *err, size_t errlen)
{ (void)to; (void)duration_ms; (void)now_ms; (void)err; (void)errlen; return true; }
bool yahbs_stage_apply(const yahbs_stage_t *to, char *err, size_t errlen)
{ (void)to; (void)err; (void)errlen; return true; }
void yahbs_stage_get(yahbs_stage_t *out) { if (out) memset(out, 0, sizeof(*out)); }
bool yahbs_stage_busy(void) { return false; }
void yahbs_stage_animate(uint32_t now_ms) { (void)now_ms; }
uint32_t yahbs_stage_generation(void) { return 1; }
const char *yahbs_stage_take_fault(void) { return NULL; }
bool yahbs_audio_play_bgm(int32_t a, uint16_t e, uint8_t v)
{ (void)a; (void)e; (void)v; return true; }
bool yahbs_audio_stop_bgm(uint16_t f) { (void)f; return true; }
bool yahbs_audio_play_amb(int32_t a, uint8_t v, uint16_t f)
{ (void)a; (void)v; (void)f; return true; }
bool yahbs_audio_stop_amb(uint16_t f) { (void)f; return true; }
bool yahbs_audio_play_se(int32_t a, uint8_t v) { (void)a; (void)v; return true; }
bool yahbs_audio_stop_se(uint16_t f) { (void)f; return true; }
bool yahbs_audio_can_enqueue(int n) { (void)n; return true; }
uint32_t yahbs_audio_gen(int ch) { (void)ch; return 1; }
int yahbs_audio_req_poll(uint8_t ch, uint32_t token, bool stop,
                         char *err, size_t errlen)
{ (void)ch; (void)token; (void)stop; (void)err; (void)errlen; return 1; }
bool yahbs_unlock_mark(uint32_t asset, uint16_t *bits, char *err, size_t errlen)
{ (void)asset; (void)bits; (void)err; (void)errlen; return true; }
bool yahbs_unlock_load(uint16_t *bits) { (void)bits; return true; }

static uint8_t g_pack[8 * 1024 * 1024];
static uint8_t g_end_scene;
static uint32_t g_end_pc;

static void reset_intro(yahbs_vm_t *vm, bool hold, bool user)
{
    memset(vm, 0, sizeof(*vm));
    vm->phase = YAHBS_VM_INTRO;
    vm->intro_lines = 3;
    vm->intro_start_ms = 0;
    vm->intro_hold = hold;
    vm->intro_user = user;
    vm->intro_font = 16;
    vm->intro_b_ms = user ? UINT32_MAX : 5500;
    vm->intro_block_until_ms = user ? UINT32_MAX : 5500;
    vm->intro_until_ms = hold || user ? UINT32_MAX : 5500;
    for (int i = 0; i < 3; i++) {
        vm->intro_delay[i] = user && i ? UINT32_MAX : 1500u * i;
        vm->intro_line_at[i] = user && i ? UINT32_MAX : 1500u * i;
    }
    vm->intro_shown = 1;
    vm->scene = g_end_scene;
    vm->pc = g_end_pc;
}

int main(int argc, char **argv)
{
    if (argc < 3) {
        fprintf(stderr, "usage: %s pack intro_ref.txt\n", argv[0]);
        return 2;
    }
    FILE *f = fopen(argv[1], "rb");
    if (!f) { perror("pack"); return 2; }
    size_t n = fread(g_pack, 1, sizeof(g_pack), f);
    fclose(f);
    char err[128] = {0};
    CHECK(yahbs_pack_load(g_pack, (uint32_t)n, err, sizeof(err)), "pack: %s", err);
    bool found = false;
    for (uint32_t sc = 0; sc < yahbs_pack_scene_count() && !found; sc++) {
        yahbs_scene_t scene;
        if (!yahbs_pack_scene(sc, &scene)) continue;
        for (uint32_t pc = 0; pc < scene.count; pc++) {
            yahbs_instr_t in;
            if (yahbs_pack_instr(sc, pc, &in) && in.op == YAHBS_OP_END) {
                g_end_scene = (uint8_t)sc;
                g_end_pc = pc;
                found = true;
                break;
            }
        }
    }
    CHECK(found, "no END instruction");

    yahbs_vm_t vm;
    reset_intro(&vm, false, false);
    f = fopen(argv[2], "r");
    if (!f) { perror("intro_ref"); return 2; }
    char line[256];
    if (!fgets(line, sizeof(line), f)) return 2;
    while (fgets(line, sizeof(line), f)) {
        unsigned t, shown, blocking, a0, a1, a2;
        if (sscanf(line, "%u %u %u %u %u %u", &t, &shown, &blocking,
                   &a0, &a1, &a2) != 6) {
            CHECK(0, "bad intro reference: %s", line);
            break;
        }
        CHECK(yahbs_vm_tick(&vm, t, err, sizeof(err)), "intro tick %u: %s", t, err);
        CHECK(vm.phase == YAHBS_VM_INTRO, "phase at %u = %d", t, (int)vm.phase);
        CHECK(vm.intro_shown == shown, "shown at %u %u != %u", t,
              vm.intro_shown, shown);
        CHECK(yahbs_vm_intro_blocking(&vm, t) == (blocking != 0),
              "blocking at %u", t);
        uint8_t got[3] = {
            yahbs_vm_intro_line_alpha(&vm, 0, t),
            yahbs_vm_intro_line_alpha(&vm, 1, t),
            yahbs_vm_intro_line_alpha(&vm, 2, t),
        };
        CHECK(got[0] == a0 && got[1] == a1 && got[2] == a2,
              "alpha at %u got %u/%u/%u want %u/%u/%u", t,
              got[0], got[1], got[2], a0, a1, a2);
    }
    fclose(f);

    // Normal click reduces each positive delay by one 1500 ms step; two early
    // clicks are required for three lines, as in the source handler.
    reset_intro(&vm, false, false);
    CHECK(yahbs_vm_intro_ok(&vm, 100, err, sizeof(err)), "normal click 1");
    CHECK(vm.phase == YAHBS_VM_INTRO, "normal click 1 advanced");
    CHECK(vm.intro_delay[0] == 0 && vm.intro_delay[1] == 0 &&
          vm.intro_delay[2] == 1500, "normal delays after click 1");
    CHECK(yahbs_vm_intro_ok(&vm, 200, err, sizeof(err)), "normal click 2");
    CHECK(vm.phase == YAHBS_VM_INTRO, "normal click 2 advanced too early");
    CHECK(vm.intro_until_ms == 2700, "normal click 2 end timer %u",
          vm.intro_until_ms);
    CHECK(yahbs_vm_tick(&vm, 2700, err, sizeof(err)), "normal tick end");
    CHECK(vm.phase == YAHBS_VM_END, "normal end timer did not finish");

    // hold keeps the lines after the source block timer, and repeated clicks
    // reduce the remaining delays until the last line reaches zero.
    reset_intro(&vm, true, false);
    CHECK(yahbs_vm_intro_ok(&vm, 100, err, sizeof(err)), "hold click 1");
    CHECK(vm.phase == YAHBS_VM_INTRO && vm.intro_delay[2] == 1500,
          "hold click 1 state");
    CHECK(yahbs_vm_intro_ok(&vm, 200, err, sizeof(err)), "hold click 2");
    CHECK(vm.phase == YAHBS_VM_INTRO && vm.intro_delay[2] == 0,
          "hold click 2 state");
    CHECK(yahbs_vm_intro_ok(&vm, 300, err, sizeof(err)), "hold click 3");
    CHECK(vm.phase == YAHBS_VM_END, "hold click 3 did not finish");

    // userForward: first click starts every line at the same fade instant;
    // second click unmounts, never before.
    reset_intro(&vm, false, true);
    CHECK(yahbs_vm_intro_ok(&vm, 100, err, sizeof(err)), "user click 1");
    CHECK(vm.phase == YAHBS_VM_INTRO && vm.intro_user_revealed,
          "user click 1 state");
    CHECK(vm.intro_line_at[0] == 100 && vm.intro_line_at[1] == 100 &&
          vm.intro_line_at[2] == 100, "user line start times");
    CHECK(yahbs_vm_intro_line_alpha(&vm, 1, 100) == 0, "user alpha start");
    CHECK(yahbs_vm_intro_line_alpha(&vm, 1, 850) == 175,
          "user alpha halfway %u", yahbs_vm_intro_line_alpha(&vm, 1, 850));
    CHECK(yahbs_vm_intro_ok(&vm, 900, err, sizeof(err)), "user click 2");
    CHECK(vm.phase == YAHBS_VM_END, "user click 2 did not finish");

    // A one-line userForward has no positive delay, so the source unmounts on
    // the first interaction rather than inventing a second reveal step.
    memset(&vm, 0, sizeof(vm));
    vm.phase = YAHBS_VM_INTRO;
    vm.intro_lines = 1;
    vm.intro_user = true;
    vm.intro_block_until_ms = UINT32_MAX;
    vm.intro_until_ms = UINT32_MAX;
    vm.intro_line_at[0] = 0;
    vm.scene = g_end_scene;
    vm.pc = g_end_pc;
    CHECK(yahbs_vm_intro_ok(&vm, 10, err, sizeof(err)), "one-line user click");
    CHECK(vm.phase == YAHBS_VM_END, "one-line user did not finish");

    if (g_fail) {
        fprintf(stderr, "%d failure(s)\n", g_fail);
        return 1;
    }
    printf("OK: intro alpha/delay/hold/userForward\n");
    return 0;
}

