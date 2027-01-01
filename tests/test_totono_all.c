// tests/test_totono_all.c -- Host verification for TOTONO B192 TTPK01 pack.
#include "air_engine.h"
#include "air_image.h"
#include "air_op_dma.h"
#include "air_pack.h"
#include "air_text.h"
#include "totono_witness_plans.h"
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int g_fail;
#define CHECK(cond, msg) do { if (!(cond)) { fprintf(stderr, "FAIL: %s\n", msg); g_fail++; } } while (0)

static uint16_t g_canvas[AIR_CANVAS_W * AIR_CANVAS_H];
static uint16_t g_canvas_tmp[AIR_CANVAS_W * AIR_CANVAS_H];
static unsigned char *load_file(const char *path, size_t *size)
{
    FILE *f = fopen(path, "rb"); if (!f) return NULL;
    fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
    if (n <= 0) { fclose(f); return NULL; }
    unsigned char *b = (unsigned char *)malloc((size_t)n);
    if (!b) { fclose(f); return NULL; }
    if (fread(b, 1, (size_t)n, f) != (size_t)n) { free(b); fclose(f); return NULL; }
    fclose(f); *size = (size_t)n; return b;
}
static int node_index_by_id(const air_pack_t *p, const char *id)
{
    char buf[64];
    for (uint16_t i = 0; i < p->meta.node_count; ++i) {
        const air_node_t *n = air_node(p, i); if (!n) continue;
        air_text_z(p, n->id_off, buf, sizeof(buf));
        if (strcmp(buf, id) == 0) return (int)i;
    }
    return -1;
}
static void carry_globals(const air_pack_t *p, const int32_t *src, int32_t *dst)
{
    memset(dst, 0, sizeof(int32_t) * AIR_FLAG_MAX);
    for (uint16_t i = 0; i < p->meta.flag_count && i < AIR_FLAG_MAX; ++i)
        if (air_flag_is_global(p, i)) dst[i] = src[i];
}
static int flag_idx(const air_pack_t *p, const char *name) { return air_flag_find(p, name); }
static const char *node_id_buf(const air_pack_t *p, uint16_t node)
{
    static char buf[64]; const air_node_t *n = air_node(p, node);
    if (!n) { buf[0] = 0; return buf; }
    air_text_z(p, n->id_off, buf, sizeof(buf)); return buf;
}
static bool run_plan(const air_pack_t *p, int start_node, const int32_t *progress,
                     const tt_pick_t *picks, unsigned pick_count,
                     int expected_ending, const char *stop_node,
                     int32_t *out_progress)
{
    air_engine_t e; air_engine_start(&e, p, (uint16_t)start_node, progress);
    if (out_progress) memcpy(out_progress, e.flags, sizeof(e.flags));
    unsigned pi = 0; int steps = 0;
    while (steps++ < 50000) {
        if (stop_node && strcmp(node_id_buf(p, e.node), stop_node) == 0) {
            if (out_progress) memcpy(out_progress, e.flags, sizeof(e.flags));
            return true;
        }
        air_engine_view_t v; air_step_t st = air_engine_view(&e, p, &v);
        if (st == AIR_STEP_ERROR) { fprintf(stderr, "engine error node=%s\n", node_id_buf(p, e.node)); return false; }
        if (st == AIR_STEP_END) {
            if (expected_ending < 0) return stop_node == NULL;
            if ((int)v.ending != expected_ending) {
                fprintf(stderr, "ending mismatch got %u want %d (node=%s)\n", v.ending, expected_ending, node_id_buf(p, e.node));
                return false;
            }
            if (out_progress) memcpy(out_progress, e.flags, sizeof(e.flags));
            return true;
        }
        if (st == AIR_STEP_CHOICE) {
            const char *nid = node_id_buf(p, e.node);
            if (pi >= pick_count) { fprintf(stderr, "plan exhausted at %s (visible=%u)\n", nid, v.visible); return false; }
            if (strcmp(picks[pi].node, nid) != 0) {
                fprintf(stderr, "plan mismatch node got=%s want=%s step=%u\n", nid, picks[pi].node, pi);
                return false;
            }
            if (picks[pi].choice >= v.visible) { fprintf(stderr, "choice %u out of range at %s (visible=%u)\n", picks[pi].choice, nid, v.visible); return false; }
            if (!air_engine_choose(&e, p, picks[pi].choice)) { fprintf(stderr, "choose failed at %s\n", nid); return false; }
            pi++;
        } else {
            if (!air_engine_advance(&e, p)) { fprintf(stderr, "advance failed at %s\n", node_id_buf(p, e.node)); return false; }
        }
    }
    fprintf(stderr, "steps exceeded\n"); return false;
}
static bool run_eternal(const air_pack_t *p, int start_node, const int32_t *progress)
{
    air_engine_t e; air_engine_start(&e, p, (uint16_t)start_node, progress);
    int steps = 0; int choices = 0;
    while (steps++ < 20000) {
        air_engine_view_t v; air_step_t st = air_engine_view(&e, p, &v);
        if (st == AIR_STEP_ERROR) { fprintf(stderr, "eternal engine error at %s\n", node_id_buf(p, e.node)); return false; }
        if (st == AIR_STEP_END) return v.ending == 4; // eternal_day_reboot
        if (st == AIR_STEP_CHOICE) {
            const char *nid = node_id_buf(p, e.node);
            unsigned idx = 0;
            if (strcmp(nid, "e2031") == 0) idx = 1;       // 世界是错误的
            else if (strcmp(nid, "e1111a") == 0) idx = 0; // 和美雪在一起
            else if (strcmp(nid, "e2005") == 0) idx = 0;  // 日程事件 01
            else if (strcmp(nid, "a7214b") == 0) idx = 0; // 中出
            else if (strcmp(nid, "e2111") == 0) idx = 0;
            else if (strcmp(nid, "e2113") == 0) idx = 0;
            else { fprintf(stderr, "unexpected choice node %s\n", nid); return false; }
            if (idx >= v.visible) { fprintf(stderr, "eternal choice idx %u unavailable at %s visible=%u\n", idx, nid, v.visible); return false; }
            if (!air_engine_choose(&e, p, (uint8_t)idx)) return false;
            choices++;
        } else {
            if (!air_engine_advance(&e, p)) return false;
        }
    }
    fprintf(stderr, "eternal steps exceeded choices=%d\n", choices); return false;
}

int main(int argc, char **argv)
{
    if (argc < 2) { fprintf(stderr, "usage: %s pack.bin\n", argv[0]); return 2; }
    size_t size = 0; unsigned char *blob = load_file(argv[1], &size);
    if (!blob) { fprintf(stderr, "load failed\n"); return 2; }
    air_pack_t p; const char *err = NULL;
    if (!air_pack_open(&p, blob, (uint32_t)size, &err)) { fprintf(stderr, "open failed: %s\n", err); return 1; }
    CHECK(p.meta.node_count == 632, "node_count");
    CHECK(p.meta.frame_count == 14864, "frame_count");
    CHECK(p.meta.choice_count == 229, "choice_count");
    CHECK(p.meta.ending_count == 10, "ending_count");
    CHECK(p.meta.chapter_count == 124, "chapter_count");
    CHECK(p.meta.gallery_tab_count == 5, "gallery_tab_count");
    CHECK(p.meta.gallery_group_count == 209, "gallery_group_count");
    CHECK(p.meta.gallery_item_count == 407, "gallery_item_count");
    CHECK(p.meta.image_count == 1377, "image_count");
    CHECK(p.meta.audio_count == 2, "audio_count");
    CHECK(p.meta.art_w == 192 && p.meta.art_h == 108, "art dims");
    CHECK(p.meta.flag_count <= AIR_FLAG_MAX, "flag count");
    CHECK(size == 6267488u, "actual pack size");

    // 1) all 14,864 frames decode to nonempty UTF-8 text
    uint32_t checked = 0, empty = 0; char tbuf[4096];
    for (uint16_t ni = 0; ni < p.meta.node_count; ++ni) {
        const air_node_t *n = air_node(&p, ni);
        for (uint16_t fi = 0; fi < n->frame_count; ++fi) {
            air_engine_t e; memset(&e, 0, sizeof(e)); e.node = ni; e.frame = fi;
            air_engine_text(&p, &e, tbuf, sizeof(tbuf));
            if (!tbuf[0]) empty++;
            checked++;
        }
    }
    CHECK(checked == 14864, "frames walked");
    CHECK(empty == 0, "empty decoded frames");

    // 2) all images probe (JPEG + alpha mask for sprites)
    unsigned badimg = 0;
    for (uint32_t i = 0; i < p.meta.image_count; ++i) if (!air_image_probe(&p, (uint16_t)i)) badimg++;
    CHECK(badimg == 0, "all images probe");

    // 2b) decode every sprite through the packed-alpha / 8-row soft path
    unsigned sprite_checked = 0, sprite_bad = 0;
    air_canvas_t sprite_canvas; memset(&sprite_canvas, 0, sizeof(sprite_canvas));
    CHECK(air_image_bind(&sprite_canvas, g_canvas_tmp), "bind sprite canvas");
    for (uint32_t i = 0; i < p.meta.image_count; ++i) {
        const air_image_t *im = air_image(&p, (uint16_t)i);
        if (!im || im->kind != AIR_IMG_FACE) continue;
        CHECK(air_image_alpha_bits(im) == 4, "sprite is 4-bit alpha");
        sprite_checked++;
        if (!air_image_host_sprite_test(&sprite_canvas, &p, (uint16_t)i)) sprite_bad++;
        else {
            unsigned nz = 0;
            for (int k = 0; k < AIR_CANVAS_W * AIR_CANVAS_H; ++k) if (g_canvas_tmp[k]) nz++;
            CHECK(nz > 0, "sprite has pixels");
        }
    }
    CHECK(sprite_checked == 450, "all 450 sprites decoded");
    CHECK(sprite_bad == 0, "all sprites composite without error");

    // 2c) 4-bit alpha direction + nibble packed path vs byte expander
    static uint8_t alpha_bytes[192 * 108];
    static uint8_t alpha_packed[192 * 108 / 2];
    unsigned alpha_bad = 0, alpha_checked = 0;
    unsigned sp646_w = 0, sp646_h = 0, sp646_zero = 0, sp646_max = 0;
    for (uint32_t i = 0; i < p.meta.image_count; ++i) {
        const air_image_t *im = air_image(&p, (uint16_t)i);
        if (!im || im->kind != AIR_IMG_FACE) continue;
        int w = 0, h = 0, pw = 0, ph = 0;
        if (!air_alpha_expand(&p, (uint16_t)i, alpha_bytes, sizeof(alpha_bytes), &w, &h)) { alpha_bad++; continue; }
        if (!air_alpha_expand_packed_host(&p, (uint16_t)i, alpha_packed, sizeof(alpha_packed), &pw, &ph)) { alpha_bad++; continue; }
        if (w != pw || h != ph || w != im->w || h != im->h) { alpha_bad++; continue; }
        for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x) {
            const int idx = y * w + x;
            const uint8_t packed_byte = alpha_packed[idx >> 1];
            const uint8_t v = (idx & 1) ? (packed_byte & 0x0Fu) : (packed_byte >> 4);
            const uint8_t expanded = (uint8_t)((v * 255u + 7u) / 15u);
            if (expanded != alpha_bytes[idx]) { alpha_bad++; break; }
        }
        if ((uint16_t)i == 646) {
            sp646_w = (unsigned)w; sp646_h = (unsigned)h;
            for (int k = 0; k < w * h; ++k) {
                if (alpha_bytes[k] == 0) sp646_zero++;
                if (alpha_bytes[k] == 255) sp646_max++;
            }
        }
        alpha_checked++;
    }
    CHECK(alpha_checked == 450 && alpha_bad == 0, "packed alpha matches byte alpha for all 450 sprites");
    CHECK(sp646_w == 50 && sp646_h == 90 && sp646_zero > 0 && sp646_max > 0, "sprite 646 alpha has 0 transparent and 15 opaque pixels");
    CHECK(air_image_host_blend_rgb565(0xFFFFu, 0x0000u, 0) == 0x0000u, "blend a=0 keeps background");
    CHECK(air_image_host_blend_rgb565(0xFFFFu, 0x0000u, 255) == 0xFFFFu, "blend a=255 uses opaque foreground");
    CHECK(air_image_host_blend_rgb565(0xFFFFu, 0x0000u, 128) != 0xFFFFu, "semi alpha must not add full white foreground");
    {
        const uint16_t mid = air_image_host_blend_rgb565(0xFFFFu, 0x0000u, 128);
        const uint32_t mid_r = (mid >> 11) & 31u;
        CHECK(mid_r >= 12 && mid_r <= 20, "half alpha white over black is mid gray");
        const uint16_t low = air_image_host_blend_rgb565(0xFFFFu, 0x0000u, 8);
        CHECK(((low >> 11) & 31u) <= 2, "low alpha white over black stays dark (no white halo)");
        const uint16_t dark_mid = air_image_host_blend_rgb565(0x0000u, 0xFFFFu, 128);
        CHECK(((dark_mid >> 11) & 31u) >= 12, "half alpha black over white is mid gray");
    }

    // 3) render composition: first picture of a0001 (scene) and a sprite picture
    air_canvas_t canvas; memset(&canvas, 0, sizeof(canvas));
    CHECK(air_image_bind(&canvas, g_canvas), "bind canvas");
    const air_node_t *n1 = air_node(&p, (uint16_t)node_index_by_id(&p, "a0121"));
    CHECK(n1 != NULL, "find a0121");
    if (n1) {
        const air_frame_t *fr = air_frame(&p, n1->frame_first);
        CHECK(fr != NULL, "frame a0121");
        if (fr) {
            CHECK(air_image_scene(&canvas, &p, fr->picture), "decode scene+sprite picture");
            unsigned nz = 0; for (int i = 0; i < AIR_CANVAS_W * AIR_CANVAS_H; ++i) if (g_canvas[i]) nz++;
            CHECK(nz > 5000, "picture has pixels");
        }
    }
    const air_op_t *op = air_op(&p);
    CHECK(op && op->count == 393 && op->fps == 5 && op->duration_ms == 79650, "op meta");
    CHECK(air_op_frame_at(&p, 40000) > 0, "op cue index");
    memset(g_canvas, 0, sizeof(g_canvas));
    CHECK(air_image_op(&canvas, &p, (uint16_t)op->first_image), "decode first OP frame");
    {
        unsigned top_nz = 0, win_nz = 0;
        for (int y = 0; y < AIR_OP_VIDEO_Y; ++y)
            for (int x = 0; x < AIR_ART_W; ++x) if (g_canvas[y * AIR_CANVAS_W + x]) top_nz++;
        for (int y = AIR_OP_VIDEO_Y; y < AIR_OP_VIDEO_Y + AIR_OP_VIDEO_H; ++y)
            for (int x = 0; x < AIR_ART_W; ++x) if (g_canvas[y * AIR_CANVAS_W + x]) win_nz++;
        CHECK(top_nz == 0, "OP top bar stays clear");
        CHECK(win_nz > 5000, "OP window has pixels");
    }

    // 4) chapter entries cover all 632 nodes (static closure), incl 1B extras
    bool seen[632]; memset(seen, 0, sizeof(seen));
    int stack[1024]; int sp = 0;
    stack[sp++] = p.meta.initial_node;
    for (uint16_t i = 0; i < p.meta.chapter_count; ++i) { const air_chapter_t *ch = air_chapter(&p, i); if (ch && ch->node < p.meta.node_count) stack[sp++] = ch->node; }
    while (sp) {
        int u = stack[--sp]; if (u < 0 || u >= 632 || seen[u]) continue; seen[u] = true;
        const air_node_t *n = air_node(&p, (uint16_t)u);
        for (uint16_t i = 0; i < n->edge_count && sp < 1000; ++i) { uint16_t to = air_edge(&p, (uint16_t)(n->edge_first + i))->to; if (to < 632) stack[sp++] = to; }
        for (uint16_t i = 0; i < n->choice_count && sp < 1000; ++i) { uint16_t to = air_choice(&p, (uint16_t)(n->choice_first + i))->to; if (to < 632) stack[sp++] = to; }
    }
    int cov = 0; for (int i = 0; i < 632; ++i) if (seen[i]) cov++;
    CHECK(cov == 632, "all 632 reachable from chapters+initial");

    // 5) chapter preview isolation: e3521a sets miyuki_true in normal mode only
    int miyuki_true = flag_idx(&p, "miyuki_true"), world_recreate = flag_idx(&p, "world_recreate");
    int chk = node_index_by_id(&p, "e3521a"); int32_t zero[AIR_FLAG_MAX]; memset(zero, 0, sizeof(zero));
    if (chk >= 0) {
        air_engine_t e; air_engine_start_ex(&e, &p, (uint16_t)chk, zero, true);
        CHECK(miyuki_true >= 0 && e.flags[miyuki_true] == 0, "chapter mode global set suppressed");
        air_engine_t e2; air_engine_start_ex(&e2, &p, (uint16_t)chk, zero, false);
        CHECK(miyuki_true >= 0 && e2.flags[miyuki_true] == 1, "normal mode global set applied");
    }
    (void)world_recreate;

    // 6) fresh start: 26 lines then a0112 choice with 2 visible options
    air_engine_t e0; air_engine_start(&e0, &p, p.meta.initial_node, zero);
    int lines = 0;
    for (;;) {
        air_engine_view_t v; air_step_t st = air_engine_view(&e0, &p, &v);
        if (st == AIR_STEP_LINE || st == AIR_STEP_OP) { lines++; air_engine_advance(&e0, &p); }
        else { CHECK(st == AIR_STEP_CHOICE, "first stop is choice"); CHECK(v.visible == 2, "first choice visible 2"); break; }
        if (lines > 100) break;
    }
    CHECK(lines == 26 && strcmp(node_id_buf(&p, e0.node), "a0112") == 0, "fresh start 26 lines at a0112");

    // 7) 10 ending witness regression
    int32_t prog[AIR_FLAG_MAX], prog_after_miyuki[AIR_FLAG_MAX], prog_after_aoi[AIR_FLAG_MAX], partA[AIR_FLAG_MAX];
    memset(prog, 0, sizeof(prog));
    CHECK(run_plan(&p, p.meta.initial_node, zero, PLAN_normal, PLAN_normal_len, 0, NULL, NULL), "normal_end");
    CHECK(run_plan(&p, p.meta.initial_node, zero, PLAN_bad, PLAN_bad_len, 1, NULL, NULL), "bad_end");
    CHECK(run_plan(&p, p.meta.initial_node, zero, PLAN_miyuki1, PLAN_miyuki1_len, 2, NULL, prog_after_miyuki), "miyuki_1st_end");
    CHECK(run_plan(&p, p.meta.initial_node, zero, PLAN_cheat, PLAN_cheat_len, 9, NULL, NULL), "cheat_complete_end");
    int32_t carry[AIR_FLAG_MAX]; memset(carry, 0, sizeof(carry));
    int ta = flag_idx(&p, "a_route"), ts = flag_idx(&p, "sim_stolen");
    if (ta >= 0) carry[ta] = prog_after_miyuki[ta];
    if (ts >= 0) carry[ts] = prog_after_miyuki[ts];
    CHECK(run_plan(&p, p.meta.initial_node, carry, PLAN_aoi2, PLAN_aoi2_len, 3, NULL, prog_after_aoi), "aoi_2nd_end");

    memset(prog, 0, sizeof(prog));
    int ia = flag_idx(&p, "a_route"), is = flag_idx(&p, "sim_stolen"), ic = flag_idx(&p, "c_route");
    if (ia >= 0) prog[ia] = 1;
    if (is >= 0) prog[is] = 1;
    if (ic >= 0) prog[ic] = 1;
    CHECK(run_plan(&p, p.meta.initial_node, prog, PLAN_partA, PLAN_partA_len, -1, "e1168", partA), "PartA reaches e1168");
    CHECK(world_recreate >= 0 && partA[world_recreate] == 1, "PartA world_recreate=1");

    int32_t after_climax[AIR_FLAG_MAX];
    CHECK(run_plan(&p, p.meta.initial_node, partA, PLAN_miyuki_climax, PLAN_miyuki_climax_len, 5, NULL, after_climax), "miyuki_climax_reboot");
    carry_globals(&p, after_climax, carry);
    CHECK(run_plan(&p, p.meta.initial_node, carry, PLAN_miyuki_true_end, PLAN_miyuki_true_end_len, 7, NULL, NULL), "miyuki_true_end");
    int32_t after_aoi_climax[AIR_FLAG_MAX];
    CHECK(run_plan(&p, p.meta.initial_node, partA, PLAN_aoi_climax, PLAN_aoi_climax_len, 6, NULL, after_aoi_climax), "aoi_climax_reboot");
    carry_globals(&p, after_aoi_climax, carry);
    CHECK(run_plan(&p, p.meta.initial_node, carry, PLAN_aoi_true_end, PLAN_aoi_true_end_len, 8, NULL, NULL), "aoi_true_end");
    CHECK(run_eternal(&p, p.meta.initial_node, partA), "eternal_day_reboot");

    // 8) manifest constants: audio 8k, OP 393, 3 scene+1 sprite title/logo images
    CHECK(p.meta.initial_node == (uint32_t)node_index_by_id(&p, "z1111"), "initial z1111");
    for (uint16_t i = 0; i < p.meta.audio_count; ++i) {
        const air_audio_t *a = air_audio(&p, i);
        CHECK(a && a->rate == 8000 && a->channels == 1, "audio 8k mono");
    }
    const air_ui_images_t *ui = air_ui_images(&p);
    CHECK(ui && ui->title[0] < p.meta.image_count && ui->title[3] < p.meta.image_count && ui->logo < p.meta.image_count, "ui titles+logo");
    if (g_fail) { fprintf(stderr, "FAILURES: %d\n", g_fail); return 1; }
    printf("TOTONO_HOST_TESTS_OK pack=%zu frames=%u images=%u nodes=%d endings=10\n", size, checked, p.meta.image_count, cov);
    free(blob); return 0;
}
