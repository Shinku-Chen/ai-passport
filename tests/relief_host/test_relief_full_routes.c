// Offline full-pack route gate: real full script, real VM, no LVGL/IDF.
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "relief_vm.h"

static uint8_t *read_file(const char *path, size_t *size)
{
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    uint8_t *buf = malloc((size_t)n);
    if (!buf || fread(buf, 1, (size_t)n, f) != (size_t)n) { free(buf); fclose(f); return NULL; }
    fclose(f);
    *size = (size_t)n;
    return buf;
}

static uint8_t visited[24880 / 8 + 1];
static unsigned visited_count;
static uint16_t n_1_2, n_2_1, n_2_2a, n_2_2b, n_2_3_b, n_2_5, n_2_6, n_3_4;
static uint16_t n_hinako_h, n_hinako_end, n_ruka_end, n_momo_end, n_ai_end;

static void mark(uint32_t frame)
{
    if (frame >= 24880) return;
    uint8_t bit = (uint8_t)(1u << (frame & 7));
    if (!(visited[frame >> 3] & bit)) {
        visited[frame >> 3] |= bit;
        ++visited_count;
    }
}

static int plan_pick(const char *route, uint16_t node)
{
    if (node == n_2_1) return strcmp(route, "momo") == 0 ? 0 : 1;
    if (node == n_2_2a) return 0;
    if (node == n_2_2b) return strcmp(route, "ruka") == 0 ? 1 : 0;
    if (node == n_2_6) {
        if (!strcmp(route, "hinako")) return 0;
        if (!strcmp(route, "ruka")) return 1;
        if (!strcmp(route, "momo")) return 2;
        return 3;
    }
    return 0;
}

static bool run_route(relief_vm_t *vm, const char *route, bool adult,
                      uint16_t *end_node, unsigned *frames, bool *saw_h,
                      int *ai_visible)
{
    if (!relief_vm_start(vm, RELIEF_NODE_NONE, false, adult)) return false;
    *saw_h = false;
    *frames = 0;
    uint16_t last = 0xffffu;
    for (int steps = 0; steps < 100000; ++steps) {
        const relief_view_t *v = relief_vm_locate(vm);
        if (!v || v->kind == RELIEF_VM_ERROR) return false;
        if (v->kind == RELIEF_VM_END) { *end_node = last; return true; }
        if (v->kind == RELIEF_VM_CHOICE) {
            if (vm->state.node == n_2_6 && ai_visible) *ai_visible = v->choice_count;
            const int pick = plan_pick(route, vm->state.node);
            if (pick < 0 || pick >= v->choice_count) return false;
            if (!relief_vm_choose(vm, (uint32_t)pick)) return false;
        } else {
            last = vm->state.node;
            if (vm->state.node == n_hinako_h) *saw_h = true;
            mark(v->frame);
            ++*frames;
            if (!relief_vm_advance(vm)) return false;
        }
    }
    return false;
}

static bool run_node(relief_vm_t *vm, uint16_t node, unsigned *frames)
{
    if (!relief_vm_start(vm, node, true, true)) return false;
    *frames = 0;
    for (int steps = 0; steps < 20000; ++steps) {
        const relief_view_t *v = relief_vm_locate(vm);
        if (!v || v->kind == RELIEF_VM_ERROR) return false;
        if (v->kind == RELIEF_VM_END) return true;
        mark(v->frame);
        ++*frames;
        if (!relief_vm_advance(vm)) return false;
    }
    return false;
}

// Walk one choice node, then each visible option to the next stop. Covers the
// alternative branch nodes that a single route playthrough cannot visit.
static bool run_choice_branches(relief_vm_t *vm, uint16_t node, bool adult, unsigned *total)
{
    if (!relief_vm_start(vm, node, true, adult)) return false;
    for (int steps = 0; steps < 20000; ++steps) {
        const relief_view_t *v = relief_vm_locate(vm);
        if (!v || v->kind == RELIEF_VM_ERROR) return false;
        if (v->kind == RELIEF_VM_CHOICE) {
            const int visible = v->choice_count;
            if (visible <= 0) return false;
            for (int option = 0; option < visible; ++option) {
                if (!relief_vm_start(vm, node, true, adult)) return false;
                for (;;) {
                    const relief_view_t *c = relief_vm_locate(vm);
                    if (!c || c->kind == RELIEF_VM_ERROR) return false;
                    if (c->kind == RELIEF_VM_CHOICE) break;
                    if (c->kind == RELIEF_VM_END) return false;
                    mark(c->frame); ++*total;
                    if (!relief_vm_advance(vm)) return false;
                }
                if (!relief_vm_choose(vm, (uint32_t)option)) return false;
                for (;;) {
                    const relief_view_t *c = relief_vm_locate(vm);
                    if (!c || c->kind == RELIEF_VM_ERROR) return false;
                    if (c->kind == RELIEF_VM_CHOICE || c->kind == RELIEF_VM_END) break;
                    mark(c->frame); ++*total;
                    if (!relief_vm_advance(vm)) return false;
                }
            }
            return true;
        }
        if (v->kind == RELIEF_VM_END) return false;
        mark(v->frame); ++*total;
        if (!relief_vm_advance(vm)) return false;
    }
    return false;
}

static int find_node(relief_pack_t *pack, const char *name)
{
    int n = relief_pack_find_node(pack, name);
    if (n < 0) fprintf(stderr, "missing node %s\n", name);
    return n;
}

int main(int argc, char **argv)
{
    if (argc != 2) { fprintf(stderr, "usage: %s relief_script.bin\n", argv[0]); return 2; }
    size_t size = 0;
    uint8_t *data = read_file(argv[1], &size);
    if (!data) return 2;
    relief_pack_t pack;
    if (!relief_pack_open(&pack, data, size)) { fprintf(stderr, "pack open failed\n"); return 1; }
    relief_vm_t vm;
    if (!relief_vm_init(&vm, &pack)) return 1;

    printf("pack nodes=%u frames=%u chapters=%u endings=%u gallery=%u keys=%u\n",
           (unsigned)pack.node_count, (unsigned)pack.frame_count,
           (unsigned)pack.chapter_count, (unsigned)pack.ending_count,
           (unsigned)pack.gallery_count, (unsigned)pack.key_count);

    unsigned choice_nodes = 0;
    for (uint32_t i = 0; i < pack.node_count; ++i) {
        relief_node_t n;
        if (!relief_pack_node(&pack, (uint16_t)i, &n)) return 1;
        if (n.choice_count) ++choice_nodes;
    }
    printf("choice_nodes=%u\n", choice_nodes);
    if (pack.node_count != 115 || pack.frame_count != 24880 ||
        pack.chapter_count != 101 || pack.ending_count != 4 ||
        pack.gallery_count != 1136 || choice_nodes != 8) return 1;

    n_1_2 = (uint16_t)find_node(&pack, "1_2");
    n_2_1 = (uint16_t)find_node(&pack, "2_1");
    n_2_2a = (uint16_t)find_node(&pack, "2_2a");
    n_2_2b = (uint16_t)find_node(&pack, "2_2b");
    n_2_3_b = (uint16_t)find_node(&pack, "2_3_b");
    n_2_5 = (uint16_t)find_node(&pack, "2_5");
    n_2_6 = (uint16_t)find_node(&pack, "2_6");
    n_3_4 = (uint16_t)find_node(&pack, "3_4");
    n_hinako_h = (uint16_t)find_node(&pack, "hinako_1401H");
    n_hinako_end = (uint16_t)find_node(&pack, "hinako_17");
    n_ruka_end = (uint16_t)find_node(&pack, "ruka_10");
    n_momo_end = (uint16_t)find_node(&pack, "momo_15");
    n_ai_end = (uint16_t)find_node(&pack, "7_0");
    if (n_1_2 == 0xffffu || n_2_1 == 0xffffu || n_2_6 == 0xffffu ||
        n_hinako_end == 0xffffu || n_ruka_end == 0xffffu ||
        n_momo_end == 0xffffu || n_ai_end == 0xffffu) return 1;

    const int ai_key = relief_pack_find_key(&pack, "ai");
    if (ai_key < 0) { fprintf(stderr, "missing ai key\n"); return 1; }

    const char *routes[] = { "hinako", "ruka", "momo", "ai" };
    uint16_t ends[] = { n_hinako_end, n_ruka_end, n_momo_end, n_ai_end };
    unsigned route_frames[4] = {0};
    for (int i = 0; i < 4; ++i) {
        uint16_t end = 0xffffu; unsigned frames = 0; bool saw_h = false; int ai_vis = -1;
        if (!run_route(&vm, routes[i], true, &end, &frames, &saw_h, &ai_vis)) {
            fprintf(stderr, "route %s failed\n", routes[i]); return 1;
        }
        route_frames[i] = frames;
        printf("route %-6s frames=%u end_id=%u saw_h=%d ai_choices=%d hinako=%d ruka=%d momo=%d trueClear=%d ai=%d\n",
               routes[i], frames, end, saw_h, ai_vis,
               (int)relief_vm_condition_value(&vm, pack.hinako_key),
               (int)relief_vm_condition_value(&vm, pack.ruka_key),
               (int)relief_vm_condition_value(&vm, pack.momo_key),
               (int)relief_vm_condition_value(&vm, pack.true_clear_key),
               (int)relief_vm_condition_value(&vm, (uint16_t)ai_key));
        if (end != ends[i]) { fprintf(stderr, "route %s end mismatch %u != %u\n", routes[i], end, ends[i]); return 1; }
        if (!strcmp(routes[i], "ai")) {
            if (ai_vis != 4) { fprintf(stderr, "Ai trueClear choice not visible (%d)\n", ai_vis); return 1; }
            if (relief_vm_condition_value(&vm, (uint16_t)ai_key) != 1) return 1;
        }
        if (!strcmp(routes[i], "hinako") && !saw_h) return 1;
    }
    if (relief_vm_condition_value(&vm, pack.true_clear_key) != 1) return 1;

    // All-age Hinako: H node must be skipped while the ending remains reachable.
    {
        uint16_t end = 0xffffu; unsigned frames = 0; bool saw_h = false; int ai_vis = -1;
        if (!run_route(&vm, "hinako", false, &end, &frames, &saw_h, &ai_vis)) return 1;
        printf("route hinako allage frames=%u end_id=%u saw_h=%d ai_choices=%d\n",
               frames, end, saw_h, ai_vis);
        if (saw_h || end != n_hinako_end) return 1;
    }

    // Branch coverage: every visible option at all 8 choice nodes.
    const uint16_t choice_nodes_ids[] = { n_1_2, n_2_1, n_2_2a, n_2_2b, n_2_3_b, n_2_5, n_2_6, n_3_4 };
    unsigned branch_frames = 0;
    for (unsigned i = 0; i < 8; ++i) {
        if (!run_choice_branches(&vm, choice_nodes_ids[i], true, &branch_frames)) {
            fprintf(stderr, "branch coverage failed at %u\n", (unsigned)choice_nodes_ids[i]);
            return 1;
        }
    }

    // Five omake nodes cover the memory frames.
    const char *omake[] = { "hinako_omake", "ruka_omake", "momo_omake", "ai_omake", "yuu_omake" };
    unsigned omake_frames = 0;
    for (unsigned i = 0; i < 5; ++i) {
        int idx = find_node(&pack, omake[i]);
        if (idx < 0) return 1;
        unsigned frames = 0;
        if (!run_node(&vm, (uint16_t)idx, &frames)) { fprintf(stderr, "omake %s failed\n", omake[i]); return 1; }
        omake_frames += frames;
        printf("omake %-12s frames=%u\n", omake[i], frames);
    }
    printf("visited unique frames=%u/%u route_frames=%u,%u,%u,%u branch=%u omake=%u\n",
           visited_count, (unsigned)pack.frame_count,
           route_frames[0], route_frames[1], route_frames[2], route_frames[3],
           branch_frames, omake_frames);
    if (visited_count != pack.frame_count) {
        fprintf(stderr, "frame coverage incomplete: %u/%u\n", visited_count, (unsigned)pack.frame_count);
        return 1;
    }

    printf("PASS full routes: 115 nodes, 24880 frames, 8 choices, 4 endings, trueClear/Ai, 5 omake\n");
    return 0;
}

