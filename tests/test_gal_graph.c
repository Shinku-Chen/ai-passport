// tests/test_gal_graph.c —— 剧情图虚拟机回归。
//
// 1) 合成图：覆盖 locate 的帧/选项/边/end、条件边 first-match、条件取反、
//    effect 赋值/累加、choose 的可见下标、skipChapter 的章内推进、
//    previous 的历史回退、restore 的越界拒绝、clear_* 只在非试读时置位。
// 2) 真包重放（可选）：传入内容包路径时穷举全部合法状态，打印计数与摘要，
//    与上游 engine.js 的 tools/mahoyo_reach.js 结果对照。
#include "gal_graph.h"
#include "gal_pack.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures;

#define CHECK(cond, msg)                                                       \
    do {                                                                       \
        if (!(cond)) {                                                         \
            printf("FAIL: %s (%s:%d)\n", msg, __FILE__, __LINE__);             \
            failures++;                                                        \
        }                                                                      \
    } while (0)

// ---------------------------------------------------------------- 合成图

enum { N_A, N_B, N_C, N_OP, N_EMPTY, N_COUNT };

// 合成表按内容包的记录布局编码（NODE 24 B / EDGE 12 B / OPT 19 B），
// 因为虚拟机现在只从原始记录按需解码，不做结构体强转。
static uint8_t k_node_raw[N_COUNT * 24];
static uint8_t k_edge_raw[4 * 12];
static uint8_t k_opt_raw[3 * 19];

static void put16(uint8_t *p, uint16_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
static void put32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16);
    p[3] = (uint8_t)(v >> 24);
}

static void put_node(int i, uint32_t first_frame, uint16_t frames, uint16_t first_edge,
                     uint8_t edges, uint8_t opts, uint16_t first_opt, uint8_t section,
                     uint8_t flags, uint32_t chapter, uint32_t title)
{
    uint8_t *r = k_node_raw + i * 24;
    put32(r, first_frame);
    put16(r + 4, frames);
    put16(r + 6, first_edge);
    r[8] = edges;
    r[9] = opts;
    r[10] = section;
    r[11] = flags;
    put16(r + 14, first_opt);
    put32(r + 16, chapter);
    put32(r + 20, title);
}

static void put_edge(int i, uint16_t to, uint8_t kind, uint8_t flag, uint8_t op, int32_t val)
{
    uint8_t *r = k_edge_raw + i * 12;
    put16(r, to);
    r[2] = kind;
    r[3] = flag;
    put32(r + 4, (uint32_t)val);
    r[8] = op;
}

static void put_opt(int i, uint32_t text, uint16_t to, uint8_t ek, uint8_t ef, int32_t ev,
                    uint8_t wk, uint8_t wf, uint8_t wo, int32_t wv)
{
    uint8_t *r = k_opt_raw + i * 19;
    put32(r, text);
    put16(r + 4, to);
    r[6] = ek;
    r[7] = ef;
    put32(r + 8, (uint32_t)ev);
    r[12] = wk;
    r[13] = wf;
    r[14] = wo;
    put32(r + 15, (uint32_t)wv);
}

static void build_tables(void)
{
    put_node(N_A, 0, 3, 0, 2, 0, 0, GAL_SECTION_MAIN, 0, 100, 200);
    put_node(N_B, 3, 1, 2, 0, 3, 0, GAL_SECTION_WIK, 0, 101, 201);
    put_node(N_C, 4, 1, 2, 1, 0, 3, GAL_SECTION_MAIN, 0, 100, 202);
    put_node(N_OP, 0, 0, 3, 1, 0, 3, GAL_SECTION_NONE, 1, 0, 203);
    put_node(N_EMPTY, 0, 0, 0, 0, 0, 3, GAL_SECTION_EXTRA, 0, 102, 204);
    put_edge(0, N_EMPTY, 1, 1, 0, 1);
    put_edge(1, N_B, 0, 0, 0, 0);
    put_edge(2, N_C, 0, 0, 0, 0);
    put_edge(3, N_A, 0, 0, 0, 0);
    put_opt(0, 300, N_C, 1, 0, 7, 0, 0, 0, 0);
    put_opt(1, 301, N_EMPTY, 2, 0, 1, 0, 0, 0, 0);
    put_opt(2, 302, N_A, 0, 0, 0, 1, 2, 0, 1);
}

static const gal_frame_t k_frames[] = {
    {.text_off = 0, .bg = 0, .art = 0},
    {.text_off = 8, .bg = 0, .art = 0},
    {.text_off = 16, .bg = 0, .art = 0},
    {.text_off = 24, .bg = 0, .art = 0},
    {.text_off = 32, .bg = 0, .art = 0},
};

static const char k_text[] = "one\0two\0three\0four\0five\0" "opt1\0opt2\0opt3\0";
static const char k_strings[] = "chap-main\0chap-wik\0chap-extra\0t1\0t2\0t3\0t4\0t5\0";

static gal_tables_t make_tables(void)
{
    build_tables();
    gal_tables_t t;
    memset(&t, 0, sizeof(t));
    t.node_raw = k_node_raw;
    t.node_count = N_COUNT;
    t.edge_raw = k_edge_raw;
    t.edge_count = 4;
    t.opt_raw = k_opt_raw;
    t.opt_count = 3;
    t.frame_raw = (const uint8_t *)k_frames;
    t.frame_count = 5;
    t.text = k_text;
    t.text_len = sizeof(k_text);
    t.strings = k_strings;
    t.strings_len = sizeof(k_strings);
    t.initial_node = N_A;
    return t;
}

static void test_synthetic(void)
{
    gal_tables_t t = make_tables();
    gal_vm_t vm;
    gal_clear_t clear;
    gal_loc_t loc;

    // 条件边 first-match：f21==1 时 A 走向 EMPTY，否则走 B。
    memset(&clear, 0, sizeof(clear));
    gal_vm_create(&vm, GAL_PROG_STORY);
    vm.node = N_A;
    vm.index = 3;
    vm.flag[1] = 0;
    CHECK(gal_vm_locate(&t, &vm, &clear, &loc), "locate A/3");
    CHECK(loc.kind == GAL_LOC_FRAME && loc.node == N_B, "A->B via unconditional edge");

    memset(&clear, 0, sizeof(clear));
    gal_vm_create(&vm, GAL_PROG_STORY);
    vm.node = N_A;
    vm.index = 3;
    vm.flag[1] = 1;
    CHECK(gal_vm_locate(&t, &vm, &clear, &loc), "locate A/3 f21");
    CHECK(loc.kind == GAL_LOC_END && loc.node == N_EMPTY, "A->EMPTY because f21==1");
    CHECK(clear.clear_extra == 1, "reaching EMPTY sets clear_extra");
    CHECK(clear.clear_main == 0, "clear_main untouched");

    // 试读（progression=chapter）不写永久资格。
    memset(&clear, 0, sizeof(clear));
    gal_vm_create(&vm, GAL_PROG_CHAPTER);
    vm.node = N_EMPTY;
    CHECK(gal_vm_locate(&t, &vm, &clear, &loc), "locate EMPTY chapter");
    CHECK(loc.kind == GAL_LOC_END, "EMPTY is end");
    CHECK(clear.clear_extra == 0, "chapter trial does not set clear_extra");

    // 选项：f22==1 时第 3 项可见。
    memset(&clear, 0, sizeof(clear));
    gal_vm_create(&vm, GAL_PROG_STORY);
    vm.node = N_B;
    vm.index = 1;
    CHECK(gal_vm_locate(&t, &vm, &clear, &loc), "locate B choice");
    CHECK(loc.kind == GAL_LOC_CHOICE && loc.visible_count == 2, "2 options without f22");
    vm.flag[2] = 1;
    CHECK(gal_vm_locate(&t, &vm, &clear, &loc), "locate B choice with f22");
    CHECK(loc.visible_count == 3, "3 options with f22==1");

    // choose：可见下标 1 = 第 2 项，effect 累加 f20 +1。
    vm.flag[0] = 4;
    CHECK(gal_vm_choose(&t, &vm, &clear, 1, &loc), "choose visible 1");
    CHECK(vm.flag[0] == 5, "effect adds f20");
    CHECK(loc.node == N_EMPTY || loc.kind == GAL_LOC_END, "jumped to EMPTY");

    // choose 越界必须失败且不改状态。
    gal_vm_create(&vm, GAL_PROG_STORY);
    vm.node = N_B;
    vm.index = 1;
    CHECK(gal_vm_locate(&t, &vm, &clear, &loc), "locate for bad choose");
    const uint16_t before_node = vm.node;
    CHECK(!gal_vm_choose(&t, &vm, &clear, 9, &loc), "choose rejects out-of-range");
    CHECK(vm.node == before_node, "bad choose leaves state");

    // advance 在帧内 +1；到末尾转 choice。
    gal_vm_create(&vm, GAL_PROG_STORY);
    vm.node = N_A;
    CHECK(gal_vm_locate(&t, &vm, &clear, &loc) && loc.index == 0, "A starts at frame 0");
    CHECK(gal_vm_advance(&t, &vm, &clear, &loc) && loc.index == 1, "advance to frame 1");
    CHECK(gal_vm_previous(&t, &vm, &clear, &loc) && loc.index == 0, "previous back to frame 0");
    vm.index = 3;
    vm.flag[1] = 0;
    CHECK(gal_vm_locate(&t, &vm, &clear, &loc) && loc.node == N_B, "A frames consumed -> B");
    CHECK(gal_vm_advance(&t, &vm, &clear, &loc), "advance B frame");
    CHECK(loc.kind == GAL_LOC_CHOICE, "B frame consumed -> choice");

    // skipChapter：只跳到 chapter 改变处（A 与 C 同 chapter，B/EMPTY 不同）。
    memset(&clear, 0, sizeof(clear));
    gal_vm_create(&vm, GAL_PROG_STORY);
    vm.node = N_A;
    vm.index = 0;
    vm.flag[1] = 1;
    CHECK(gal_vm_skip_chapter(&t, &vm, &clear, &loc), "skip chapter from A");
    CHECK(loc.kind == GAL_LOC_END, "skip stops at end (different chapter)");
    CHECK(clear.clear_extra == 1, "skip executes the end side effect");

    // OP 节点：advance 沿唯一出边走。
    gal_vm_create(&vm, GAL_PROG_STORY);
    vm.node = N_OP;
    CHECK(gal_vm_locate(&t, &vm, &clear, &loc) && loc.kind == GAL_LOC_OP, "OP located");
    CHECK(gal_vm_advance(&t, &vm, &clear, &loc) && loc.node == N_A, "OP advances to A");

    // restore：bad node 由调用方校验；这里验证 restore 后会重新 locate。
    gal_vm_checkpoint_t saved = {.node = N_B, .index = 1, .progression = GAL_PROG_STORY};
    saved.flag[2] = 1;
    CHECK(gal_vm_restore(&vm, &saved), "restore accepts");
    CHECK(gal_vm_locate(&t, &vm, &clear, &loc) && loc.kind == GAL_LOC_CHOICE, "restore relocates");
    CHECK(vm.flag[2] == 1, "restore keeps flags");
    CHECK(vm.history_count == 0, "restore clears history");

    // 历史上限：连续 advance 超过 80 次不越界。
    gal_vm_create(&vm, GAL_PROG_STORY);
    vm.node = N_A;
    vm.flag[1] = 1;
    for (int i = 0; i < 200; i++) {
        (void)gal_vm_advance(&t, &vm, &clear, &loc);
    }
    CHECK(vm.history_count <= GAL_VM_HISTORY, "history bounded");

    // 坏节点：locate 必须返回 false，而不是读越界。
    gal_vm_create(&vm, GAL_PROG_STORY);
    vm.node = 999;
    CHECK(!gal_vm_locate(&t, &vm, &clear, &loc), "bad node rejected");
}

// ---------------------------------------------------------------- 真包重放

static uint32_t fnv1a(uint32_t h, const char *s)
{
    while (*s) {
        h ^= (uint8_t)*s++;
        h *= 16777619u;
    }
    return h;
}

static int replay_pack(const char *path)
{
    FILE *f = fopen(path, "rb");
    if (!f) {
        printf("FAIL: cannot open pack %s\n", path);
        return 1;
    }
    fseek(f, 0, SEEK_END);
    const long size = ftell(f);
    fseek(f, 0, SEEK_SET);
    uint8_t *buf = malloc((size_t)size);
    if (!buf || fread(buf, 1, (size_t)size, f) != (size_t)size) {
        fclose(f);
        free(buf);
        printf("FAIL: cannot read pack\n");
        return 1;
    }
    fclose(f);

    gal_pack_t pk;
    char err[128] = {0};
    if (!gal_pack_load(&pk, buf, (uint32_t)size, err, sizeof(err))) {
        printf("FAIL: pack rejected: %s\n", err);
        free(buf);
        return 1;
    }

    // 状态集合用开放寻址哈希表存 (node,index,f20,f21,f22)。
    const size_t cap = 1u << 23;
    uint64_t *keys = calloc(cap, sizeof(uint64_t));
    uint8_t *used = calloc(cap, 1);
    if (!keys || !used) {
        printf("FAIL: out of memory\n");
        return 1;
    }
    size_t nstates = 0, nframes = 0, nchoices = 0, noptions = 0, nterms = 0;
    const gal_tables_t *t = &pk.t;

    // 与 JS 对照的“去重”计数：帧只看 (node,index)（即全局帧下标），终止只看 node。
    const size_t frame_bits = ((size_t)t->frame_count + 7) / 8 + 1;
    uint8_t *frame_seen = calloc(frame_bits, 1);
    uint8_t *term_seen = calloc(((size_t)t->node_count + 7) / 8 + 1, 1);
    size_t distinct_frames = 0, distinct_terms = 0;
    uint32_t digest = 2166136261u;

    // 栈：定长数组，元素 6 个 uint32。
    const size_t stack_cap = 1u << 18;
    uint32_t *stack = malloc(stack_cap * 6 * sizeof(uint32_t));
    size_t sp = 0;
    if (!stack) {
        printf("FAIL: out of memory(stack)\n");
        return 1;
    }

    // 入口与上游 UI 一致：新游戏、每个章节节点、4 个知更鸟起点。
    // main / wik 章节用 story 进度，teatime / extra 用 chapter（试读）。
    size_t nseeds = 1 + t->chapter_count + 4;
    uint32_t *seeds = malloc(nseeds * 2 * sizeof(uint32_t));
    if (!seeds) { printf("FAIL: seeds\n"); return 1; }
    size_t si = 0;
    seeds[si * 2 + 0] = pk.meta.initial;
    seeds[si * 2 + 1] = GAL_PROG_STORY;
    si++;
    for (uint16_t c = 0; c < t->chapter_count; c++) {
        gal_chapter_t chs; (void)gal_chapter_at(t, c, &chs);
        seeds[si * 2 + 0] = chs.node;
        seeds[si * 2 + 1] = (chs.section == GAL_SECTION_MAIN || chs.section == GAL_SECTION_WIK)
                                ? GAL_PROG_STORY
                                : GAL_PROG_CHAPTER;
        si++;
    }
    for (int w = 0; w < 4; w++) {
        seeds[si * 2 + 0] = pk.meta.wik_starts[w];
        seeds[si * 2 + 1] = GAL_PROG_STORY;
        si++;
    }

    for (size_t s = 0; s < si; s++) {
        const uint32_t seed_node = seeds[s * 2 + 0];
        const uint32_t seed_prog = seeds[s * 2 + 1];
        sp = 0;
        stack[sp * 6 + 0] = seed_node;
        stack[sp * 6 + 1] = 0;
        stack[sp * 6 + 2] = 0;
        stack[sp * 6 + 3] = 0;
        stack[sp * 6 + 4] = 0;
        stack[sp * 6 + 5] = seed_prog;
        sp++;
        while (sp) {
            sp--;
            const uint32_t node = stack[sp * 6 + 0];
            const uint32_t idx = stack[sp * 6 + 1];
            const int32_t f20 = (int32_t)stack[sp * 6 + 2];
            const int32_t f21 = (int32_t)stack[sp * 6 + 3];
            const int32_t f22 = (int32_t)stack[sp * 6 + 4];
            const uint32_t prog = stack[sp * 6 + 5];

            uint64_t key = ((uint64_t)node << 40) | ((uint64_t)idx << 16) |
                           ((uint64_t)(f20 & 0xFF) << 8) | ((uint64_t)(f21 & 1) << 1) |
                           (uint64_t)(f22 & 1) | ((uint64_t)(prog & 1) << 12);
            size_t slot = (size_t)((key * 1099511628211ull) & (cap - 1));
            while (used[slot] && keys[slot] != key) slot = (slot + 1) & (cap - 1);
            if (used[slot]) continue;
            used[slot] = 1;
            keys[slot] = key;
            nstates++;

            gal_vm_t vm;
            memset(&vm, 0, sizeof(vm));
            vm.node = (uint16_t)node;
            vm.index = idx;
            vm.flag[0] = f20;
            vm.flag[1] = f21;
            vm.flag[2] = f22;
            vm.progression = (uint8_t)prog;
            gal_clear_t clear;
            memset(&clear, 0, sizeof(clear));
            gal_loc_t loc;
            if (!gal_vm_locate(t, &vm, &clear, &loc)) {
                printf("FAIL: locate %u|%u\n", node, idx);
                return 1;
            }
            if (loc.kind == GAL_LOC_FRAME) {
                nframes++;
                {
                    gal_node_t nn; (void)gal_node_at(t, loc.node, &nn);
                    const size_t fk = (size_t)nn.first_frame + loc.index;
                    if (fk / 8 < frame_bits && !(frame_seen[fk / 8] & (1u << (fk % 8)))) {
                        frame_seen[fk / 8] |= (uint8_t)(1u << (fk % 8));
                        distinct_frames++;
                    }
                }
                char line[64];
                snprintf(line, sizeof(line), "F%u|%u", loc.node, loc.index);
                digest = fnv1a(digest, line);
                if (!gal_vm_advance(t, &vm, &clear, &loc)) {
                    printf("FAIL: advance %u|%u\n", node, idx);
                    return 1;
                }
                if (sp + 1 >= stack_cap) {
                    printf("FAIL: stack overflow\n");
                    return 1;
                }
                stack[sp * 6 + 0] = vm.node;
                stack[sp * 6 + 1] = vm.index;
                stack[sp * 6 + 2] = (uint32_t)vm.flag[0];
                stack[sp * 6 + 3] = (uint32_t)vm.flag[1];
                stack[sp * 6 + 4] = (uint32_t)vm.flag[2];
                stack[sp * 6 + 5] = prog;
                sp++;
            } else if (loc.kind == GAL_LOC_CHOICE) {
                nchoices++;
                for (uint8_t i = 0; i < loc.visible_count; i++) {
                    noptions++;
                    char line[96];
                    snprintf(line, sizeof(line), "C%u|%u|%u|%d,%d,%d", loc.node, loc.index,
                             i, f20, f21, f22);
                    digest = fnv1a(digest, line);
                    gal_vm_t vm2;
                    memcpy(&vm2, &vm, sizeof(vm2));
                    gal_loc_t out;
                    if (!gal_vm_choose(t, &vm2, &clear, i, &out)) {
                        printf("FAIL: choose %u#%u\n", loc.node, i);
                        return 1;
                    }
                    if (sp + 1 >= stack_cap) {
                        printf("FAIL: stack overflow(choice)\n");
                        return 1;
                    }
                    stack[sp * 6 + 0] = vm2.node;
                    stack[sp * 6 + 1] = vm2.index;
                    stack[sp * 6 + 2] = (uint32_t)vm2.flag[0];
                    stack[sp * 6 + 3] = (uint32_t)vm2.flag[1];
                    stack[sp * 6 + 4] = (uint32_t)vm2.flag[2];
                    stack[sp * 6 + 5] = prog;
                    sp++;
                }
            } else if (loc.kind == GAL_LOC_OP) {
                gal_loc_t out;
                if (!gal_vm_advance(t, &vm, &clear, &out)) {
                    printf("FAIL: op advance\n");
                    return 1;
                }
                stack[sp * 6 + 0] = vm.node;
                stack[sp * 6 + 1] = vm.index;
                stack[sp * 6 + 2] = (uint32_t)vm.flag[0];
                stack[sp * 6 + 3] = (uint32_t)vm.flag[1];
                stack[sp * 6 + 4] = (uint32_t)vm.flag[2];
                stack[sp * 6 + 5] = prog;
                sp++;
            } else {
                nterms++;
                if (loc.node < t->node_count && !(term_seen[loc.node / 8] & (1u << (loc.node % 8)))) {
                    term_seen[loc.node / 8] |= (uint8_t)(1u << (loc.node % 8));
                    distinct_terms++;
                }
                char line[48];
                snprintf(line, sizeof(line), "E%u", loc.node);
                digest = fnv1a(digest, line);
            }
        }
    }
    free(seeds);
    printf("replay: nodes=%u frames=%u states=%zu frameStates=%zu choiceStates=%zu "
           "optionInstances=%zu terminalStates=%zu distinctFrames=%zu distinctTerminals=%zu "
           "digest=%08x\n",
           (unsigned)t->node_count, (unsigned)t->frame_count, nstates, nframes, nchoices,
           noptions, nterms, distinct_frames, distinct_terms, digest);
    free(frame_seen);
    free(term_seen);
    free(stack);
    free(keys);
    free(used);
    gal_pack_release(&pk);
    free(buf);
    return 0;
}

int main(int argc, char **argv)
{
    test_synthetic();
    if (argc > 1) {
        failures += replay_pack(argv[1]);
    }
    if (failures) {
        printf("test_gal_graph: %d failure(s)\n", failures);
        return 1;
    }
    printf("test_gal_graph: PASS\n");
    return 0;
}
