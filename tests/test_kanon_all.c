// tests/test_kanon_all.c -- Host verification for the Kanon KNPK01 B192 pack:
// section/meta reconciliation, all-image decode, OP cue timeline, 11-ending witness
// regression, 1B-lite preview node presence, 30-slot/152-recall metadata.
#include "air_engine.h"
#include "air_image.h"
#include "air_op_dma.h"
#include "air_pack.h"
#include "air_text.h"
#include "kanon_witness_plans.h"
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int g_fail;
#define CHECK(cond, msg) do { if (!(cond)) { fprintf(stderr, "FAIL: %s\n", msg); g_fail++; } } while (0)

static uint16_t g_canvas[AIR_CANVAS_W * AIR_CANVAS_H];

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
static void id_buf(const air_pack_t *p, uint16_t node, char *buf, size_t cap)
{
    const air_node_t *n = air_node(p, node);
    if (!n) { buf[0] = 0; return; }
    air_text_z(p, n->id_off, buf, cap);
}
static bool run_witness(const air_pack_t *p, const kw_plan_t *plan, unsigned *out_steps,
                        unsigned *out_choices, unsigned *out_lines, int32_t *out_flags)
{
    int32_t progress[AIR_FLAG_MAX];
    memset(progress, 0, sizeof(progress));
    if (plan->need_mai) progress[air_flag_find(p, "maiClear")] = 1;
    if (plan->need_nayuki) progress[air_flag_find(p, "nayukiClear")] = 1;
    air_engine_t e;
    air_engine_start(&e, p, (uint16_t)p->meta.initial_node, progress);
    unsigned pi = 0, steps = 0, choices_n = 0, lines = 0;
    while (steps++ < 200000) {
        air_engine_view_t v;
        const air_step_t st = air_engine_view(&e, p, &v);
        char nid[64], text[128];
        id_buf(p, e.node, nid, sizeof(nid));
        if (st == AIR_STEP_ERROR) {
            fprintf(stderr, "engine error node=%s frame=%u err=%u\n", nid, (unsigned)e.frame, (unsigned)e.error);
            return false;
        }
        if (st == AIR_STEP_END) {
            if (strcmp(nid, plan->node) != 0) {
                fprintf(stderr, "witness %s ended at node %s want %s\n", plan->id, nid, plan->node);
                return false;
            }
            const air_ending_t *ae = air_ending(p, v.ending);
            if (!ae || ae->node != e.node) {
                fprintf(stderr, "witness %s ending record mismatch idx=%u\n", plan->id, (unsigned)v.ending);
                return false;
            }
            if (plan->complete[0]) {
                const int fi = air_flag_find(p, plan->complete);
                if (fi < 0 || e.flags[fi] != 1) {
                    fprintf(stderr, "witness %s missing complete flag %s\n", plan->id, plan->complete);
                    return false;
                }
            }
            if (pi != plan->pick_count) {
                fprintf(stderr, "witness %s consumed %u picks want %u\n", plan->id, pi, plan->pick_count);
                return false;
            }
            if (out_steps) *out_steps = steps;
            if (out_choices) *out_choices = choices_n;
            if (out_lines) *out_lines = lines;
            if (out_flags) memcpy(out_flags, e.flags, sizeof(e.flags));
            return true;
        }
        if (st == AIR_STEP_CHOICE) {
            if (pi >= plan->pick_count) { fprintf(stderr, "witness %s plan exhausted at %s\n", plan->id, nid); return false; }
            const kw_pick_t *pick = &plan->picks[pi];
            if (strcmp(nid, pick->node) != 0) {
                fprintf(stderr, "witness %s node got=%s want=%s pick=%u\n", plan->id, nid, pick->node, pi);
                return false;
            }
            if (pick->visible >= v.visible) {
                fprintf(stderr, "witness %s pick %u visible %u >= %u\n", plan->id, pi, pick->visible, v.visible);
                return false;
            }
            const air_choice_t *c = air_choice(p, v.visible_index[pick->visible]);
            if (!c || air_text_z(p, c->text_off, text, sizeof(text)) == 0) {
                fprintf(stderr, "witness %s choice text missing at %s\n", plan->id, nid);
                return false;
            }
            if (strcmp(text, pick->text) != 0) {
                fprintf(stderr, "witness %s choice text got='%s' want='%s' at %s\n", plan->id, text, pick->text, nid);
                return false;
            }
            if (!air_engine_choose(&e, p, (uint8_t)pick->visible)) {
                fprintf(stderr, "witness %s choose failed at %s\n", plan->id, nid); return false;
            }
            pi++; choices_n++;
        } else if (st == AIR_STEP_LINE) {
            const uint32_t n = air_engine_text(p, &e, text, sizeof(text));
            if (n == 0 && air_frame(p, (uint16_t)(air_node(p, e.node)->frame_first + e.frame))->text_len != 0) {
                fprintf(stderr, "witness %s empty text at %s frame %u\n", plan->id, nid, (unsigned)e.frame);
                return false;
            }
            if (!air_engine_advance(&e, p)) { fprintf(stderr, "advance failed at %s\n", nid); return false; }
            lines++;
        } else {
            if (!air_engine_advance(&e, p)) { fprintf(stderr, "advance failed (op) at %s\n", nid); return false; }
        }
    }
    fprintf(stderr, "witness %s steps exceeded\n", plan->id);
    return false;
}

int main(int argc, char **argv)
{
    if (argc < 2) { fprintf(stderr, "usage: %s pack.bin\n", argv[0]); return 2; }
    size_t size = 0;
    unsigned char *blob = load_file(argv[1], &size);
    if (!blob) { fprintf(stderr, "pack open failed\n"); return 2; }
    air_pack_t p; const char *err = NULL;
    if (!air_pack_open(&p, blob, (uint32_t)size, &err)) { fprintf(stderr, "pack: %s\n", err ? err : "?"); return 1; }
    const air_pack_meta_t *m = &p.meta;

    // 1) Metadata & section reconciliation.
    CHECK(m->node_count == 1349, "node_count 1349");
    CHECK(m->frame_count == 37547, "frame_count 37547");
    CHECK(m->choice_count == 330, "choice_count 330");
    CHECK(m->edge_count == 1974, "edge_count 1974");
    CHECK(m->flag_count == 79, "flag_count 79");
    CHECK(m->chapter_count == 24, "chapter_count 24 (23 graph + 1B extras)");
    CHECK(m->route_count == 8, "route_count 8");
    CHECK(m->ending_count == 11, "ending_count 11");
    CHECK(m->gallery_tab_count == 7, "gallery tabs 7");
    CHECK(m->gallery_group_count == 152, "gallery groups 152");
    CHECK(m->gallery_item_count == 306, "gallery items 306");
    CHECK(m->memory_count == 152, "memory rows 152");
    CHECK(m->image_count == 1360, "images 1360 (308 scene+380 sprite+2 title+670 op)");
    CHECK(m->audio_count == 2, "audio tracks 2");
    CHECK(m->art_w == 192 && m->art_h == 108, "art 192x108");
    CHECK(m->initial_node < m->node_count, "initial node");
    char init_id[64]; id_buf(&p, (uint16_t)m->initial_node, init_id, sizeof(init_id));
    CHECK(strcmp(init_id, "seen050_000000") == 0, "initial node id");
    uint32_t flag_globals = 0;
    for (uint16_t i = 0; i < m->flag_count; ++i) if (air_flag_is_global(&p, i)) flag_globals++;
    CHECK(flag_globals == 8, "8 global flags");
    const char *globals[] = {"ayuClear","nayukiClear","makotoClear","maiClear","shioriClear","sayuriClear","v_12001","v_12002"};
    for (unsigned i = 0; i < 8; ++i) {
        const int fi = air_flag_find(&p, globals[i]);
        CHECK(fi >= 0 && air_flag_is_global(&p, (uint16_t)fi), "global flag present");
    }

    // Node/frame/visdelta structural walk (all 1349 nodes, 37547 frames).
    uint32_t total_frames = 0, total_choices = 0, total_edges = 0, total_sets = 0, total_complete = 0;
    for (uint16_t i = 0; i < m->node_count; ++i) {
        const air_node_t *n = air_node(&p, i);
        CHECK(n != NULL, "node accessor");
        if (!n) continue;
        CHECK(n->frame_first + n->frame_count <= m->frame_count, "node frame range");
        CHECK(n->exit_delta == AIR_NONE16 || n->exit_delta < m->picture_count, "node exit delta");
        total_frames += n->frame_count;
        total_choices += n->choice_count;
        total_edges += n->edge_count;
        total_sets += n->set_count;
        total_complete += n->complete_count;
        for (uint16_t f = 0; f < n->frame_count; ++f) {
            const air_frame_t *fr = air_frame(&p, (uint16_t)(n->frame_first + f));
            CHECK(fr != NULL, "frame accessor");
            if (!fr) continue;
            CHECK(fr->delta == AIR_NONE16 || fr->delta < m->picture_count, "frame delta range");
            char tmp[256];
            const uint32_t got = air_text_copy(&p, n->text_base + fr->text_off, fr->text_len, tmp, sizeof(tmp));
            CHECK(got > 0 || fr->text_len == 0, "frame text decode");
        }
        for (uint16_t e = 0; e < n->edge_count; ++e) {
            const air_edge_t *ed = air_edge(&p, (uint16_t)(n->edge_first + e));
            CHECK(ed && (ed->to < m->node_count || ed->to == AIR_TARGET_END), "edge target valid");
        }
        for (uint16_t c = 0; c < n->choice_count; ++c) {
            const air_choice_t *ch = air_choice(&p, (uint16_t)(n->choice_first + c));
            char tmp[256];
            CHECK(ch && air_text_z(&p, ch->text_off, tmp, sizeof(tmp)) > 0, "choice text nonempty");
            CHECK(ch && (ch->to < m->node_count || ch->to == AIR_TARGET_END), "choice target valid");
        }
    }
    CHECK(total_frames == 37547, "sum node frames 37547");
    CHECK(total_choices == 330, "sum node choices 330");
    CHECK(total_edges == 1974, "sum node edges 1974");
    CHECK(total_complete == 6, "6 complete flag bindings");
    CHECK(total_sets > 0, "sets present");

    // Layout constants: 320x180 stage + 60px dialogue band / 3 lines (16px) and 20px alternative.
    CHECK(AIR_ART_W == 320 && AIR_ART_H == 180 && AIR_SCREEN_H == 240 && AIR_PANEL_H == 60, "320x180 stage + 60px band");
    CHECK(AIR_LAYOUT_16.lines_per_page == 3 && AIR_LAYOUT_16.px == 16, "16px layout 3 lines");
    CHECK(AIR_LAYOUT_20.px == 20 && AIR_LAYOUT_20.lines_per_page == 2, "20px layout 2 lines");

    // 2) 1B-lite preview node + the two upstream unreachable zero-frame wrappers.
    const int prev_idx = node_index_by_id(&p, "seen120_156474");
    const int un1 = node_index_by_id(&p, "seen090_154244");
    const int un2 = node_index_by_id(&p, "seen180_135040");
    CHECK(prev_idx >= 0, "seen120_156474 present");
    CHECK(un1 >= 0 && air_node(&p, (uint16_t)un1)->frame_count == 0, "seen090_154244 zero frames");
    CHECK(un2 >= 0 && air_node(&p, (uint16_t)un2)->frame_count == 0, "seen180_135040 zero frames");
    if (prev_idx >= 0) {
        const air_node_t *pn = air_node(&p, (uint16_t)prev_idx);
        CHECK(pn->frame_count == 33, "seen120_156474 has 33 frames");
        char tb[1024];
        const air_frame_t *fr = air_frame(&p, pn->frame_first);
        const uint32_t got = air_text_copy(&p, pn->text_base + fr->text_off, fr->text_len, tb, sizeof(tb));
        CHECK(got > 0, "preview first text present");
    }
    const int extras = (int)m->route_count - 1;
    const air_route_t *er = air_route(&p, (uint16_t)extras);
    CHECK(er && er->count == 1, "extras route 1 chapter");
    if (er && er->count == 1) {
        const air_chapter_t *ec = air_chapter(&p, er->first_chapter);
        CHECK(ec && ec->node == (uint16_t)prev_idx, "extras chapter points to seen120_156474");
    }
    // Routes/chapters/endings/memory/gallery metadata.
    uint32_t chapters = 0;
    for (uint16_t r = 0; r < m->route_count; ++r) {
        const air_route_t *rt = air_route(&p, (uint16_t)r);
        CHECK(rt && rt->count > 0, "route has chapters");
        if (rt) {
            chapters += rt->count;
            CHECK(rt->first_chapter + rt->count <= m->chapter_count, "route chapter range");
            for (uint16_t c = 0; c < rt->count; ++c) {
                const air_chapter_t *ch = air_chapter(&p, (uint16_t)(rt->first_chapter + c));
                CHECK(ch && ch->node < m->node_count, "chapter node valid");
                CHECK(ch && (ch->init_delta == AIR_NONE16 || ch->init_delta < m->picture_count), "chapter init delta valid");
            }
        }
    }
    CHECK(chapters == 24, "24 chapters total (23 graph + 1B extras)");
    static const uint16_t tab_groups[7] = {20,17,14,15,17,0,69};
    static const uint16_t tab_items[7] = {35,30,21,25,31,0,164};
    uint32_t gg = 0, gi = 0;
    for (uint16_t t = 0; t < m->gallery_tab_count; ++t) {
        const air_gallery_tab_t *tab = air_gallery_tab(&p, (uint16_t)t);
        CHECK(tab && tab->first_group + tab->count <= m->gallery_group_count, "gallery tab range");
        CHECK(tab && tab->count == tab_groups[t], "gallery tab group count matches source");
        if (!tab) continue;
        uint32_t items = 0;
        for (uint16_t g = 0; g < tab->count; ++g) {
            const air_gallery_group_t *grp = air_gallery_group(&p, (uint16_t)(tab->first_group + g));
            CHECK(grp && grp->count > 0 && grp->first_item + grp->count <= m->gallery_item_count, "gallery group range");
            if (!grp) continue;
            CHECK(grp->tab == t, "gallery group tab index");
            items += grp->count;
            for (uint16_t k = 0; k < grp->count; ++k) {
                const air_gallery_item_t *it = air_gallery_item(&p, (uint16_t)(grp->first_item + k));
                CHECK(it && it->image < m->image_count && air_image(&p, it->image) != NULL, "gallery item image valid");
            }
            gg++;
        }
        CHECK(items == tab_items[t], "gallery tab item count matches source");
        gi += items;
    }
    CHECK(gg == 152 && gi == 306, "gallery group/item totals");
    uint32_t mem_image_only = 0, mem_story = 0;
    for (uint16_t i = 0; i < m->memory_count; ++i) {
        const air_memory_t *mem = air_memory(&p, (uint16_t)i);
        CHECK(mem && mem->group < m->gallery_group_count, "memory group valid");
        if (!mem) continue;
        if (mem->node == AIR_NONE16) mem_image_only++;
        else {
            mem_story++;
            CHECK(mem->node < m->node_count, "memory node valid");
            const air_node_t *mn = air_node(&p, mem->node);
            CHECK(mn && mem->frame < mn->frame_count, "memory frame valid");
        }
    }
    CHECK(mem_image_only == 30, "30 image-only recall groups");
    CHECK(mem_story == 122, "122 story-entry recall groups");

    // 3) All 1360 images probe + full JPEG decode by kind.
    uint32_t kind_count[5] = {0,0,0,0,0};
    uint32_t soft_alpha_faces = 0, opaque_faces = 0;
    for (uint16_t i = 0; i < m->image_count; ++i) {
        const air_image_t *im = air_image(&p, (uint16_t)i);
        CHECK(im != NULL, "image accessor");
        if (!im) continue;
        CHECK(im->kind <= 4, "image kind");
        if (im->kind <= 4) kind_count[im->kind]++;
        CHECK(air_image_probe(&p, (uint16_t)i), "image probe (JPEG header + alpha mask)");
        air_canvas_t cv; memset(&cv, 0, sizeof(cv));
        if (!air_image_bind(&cv, g_canvas)) { CHECK(false, "canvas bind"); break; }
        if (im->kind == AIR_IMG_SCENE || im->kind == AIR_IMG_TITLE) {
            if (im->kind == AIR_IMG_SCENE) CHECK(air_image_stage(&cv, &p, (uint16_t)i), "scene decode");
            else CHECK(air_image_stage(&cv, &p, (uint16_t)i), "title decode");
        } else if (im->kind == AIR_IMG_FACE) {
            CHECK(im->w > 0 && im->h > 0 && im->w <= 192 && im->h <= AIR_ART_H, "sprite dims fit B192 soft alpha");
            CHECK(im->bx > -600 && im->by > -600 && im->bx < 600 && im->by < 600, "sprite origin range");
            if (im->mask_len > 0) {
                soft_alpha_faces++;
                CHECK((im->flags & AIR_IMG_FLAG_ALPHA_RLE) != 0, "sprite alpha RLE flag");
                CHECK(air_image_alpha_bits(im) == 4, "sprite alpha bits 4");
            } else {
                opaque_faces++;
            }
            CHECK(air_image_host_sprite_test(&cv, &p, (uint16_t)i), "sprite full JPEG+alpha decode");
        } else if (im->kind == AIR_IMG_OP) {
            CHECK(air_image_op(&cv, &p, (uint16_t)i), "OP frame decode");
        }
    }
    CHECK(kind_count[AIR_IMG_SCENE] == 308, "308 scene images");
    CHECK(kind_count[AIR_IMG_FACE] == 380, "380 sprite images");
    CHECK(kind_count[AIR_IMG_TITLE] == 2, "2 title images (bg + logo)");
    CHECK(kind_count[AIR_IMG_OP] == 670, "670 OP unique frames");
    CHECK(kind_count[AIR_IMG_BODY] == 0, "0 body images");
    printf("IMAGES total=%u scene=%u face=%u(soft=%u opaque=%u) title=%u op=%u\n",
           (unsigned)m->image_count, kind_count[0], kind_count[2], soft_alpha_faces, opaque_faces,
           kind_count[3], kind_count[4]);

    // Alpha blend formula check: out=(fg*a+bg*(255-a)+127)/255, RGB565 output.
    {
        const uint16_t bg = 0x001F; // RGB565 blue
        const uint16_t fg = 0xF800; // RGB565 red
        CHECK(air_image_host_blend_rgb565(fg, bg, 0) == bg, "alpha 0 keeps bg");
        CHECK(air_image_host_blend_rgb565(fg, bg, 255) == fg, "alpha 255 returns fg");
        const uint16_t mid = air_image_host_blend_rgb565(fg, bg, 128);
        CHECK(((mid >> 11) & 31u) >= 15 && ((mid >> 11) & 31u) <= 16 && (mid & 31u) >= 15 && (mid & 31u) <= 16, "alpha 128 midpoint blend");
    }

    // Start screen logo image decodes via the dedicated start logo path.
    {
        const air_ui_images_t *uii = air_ui_images(&p);
        CHECK(uii && uii->logo < m->image_count, "ui logo index valid");
        air_canvas_t cv; memset(&cv, 0, sizeof(cv)); (void)air_image_bind(&cv, g_canvas);
        CHECK(uii && air_image_start_logo(&cv, &p, uii->logo), "start logo decode");
    }
    // 4) OP cue timeline (768 ticks, 670 unique keyframes, 5 fps, 153.57 s).
    const air_op_t *op = air_op(&p);
    CHECK(op && op->count == 670 && op->fps == 5 && op->duration_ms == 153570, "OP meta 670/5fps/153570ms");
    CHECK(p.op_cue_count == 768, "OP cue count 768");
    uint16_t prev_local = 0;
    uint16_t max_local = 0;
    for (uint16_t k = 0; k < p.op_cue_count; ++k) {
        const uint32_t ms = air_op_cue_ms(&p, k);
        CHECK(ms == (uint32_t)k * 200u, "OP cue interval 200ms");
        const uint16_t local = air_op_frame_at(&p, ms);
        CHECK(local <= op->count, "OP cue local frame in range");
        if (k > 0) CHECK(local >= prev_local, "OP local frame monotonic");
        if (k == 0) CHECK(local == 0, "OP first cue frame 0");
        if (k > 0 && local != prev_local) CHECK(local == max_local + 1, "OP cue advances one unique frame");
        if (local != prev_local || k == 0) max_local = local;
        prev_local = local;
    }
    CHECK(prev_local == op->count - 1, "OP last cue maps to last unique frame 669");
    CHECK(air_op_frame_at(&p, op->duration_ms) == op->count - 1, "OP end clamps to last frame");
    for (uint32_t ms = 0; ms <= op->duration_ms; ms += 50) {
        const uint16_t a = air_op_frame_at(&p, ms);
        const uint16_t b = air_op_frame_at(&p, ms + 50 <= op->duration_ms ? ms + 50 : ms);
        CHECK(a <= b && a < op->count, "OP frame_at monotonic");
    }
    printf("OP frames=%u cues=%u fps=%u duration_ms=%u first_cue=%u last_cue=%u\n",
           (unsigned)op->count, (unsigned)p.op_cue_count, (unsigned)op->fps, (unsigned)op->duration_ms,
           (unsigned)air_op_cue_ms(&p, 0), (unsigned)air_op_cue_ms(&p, (uint16_t)(p.op_cue_count - 1)));

    // OP full strip pipeline over all 670 unique frames.
    {
        // local fake IO needs air_image_op via decode; inline in test_kanon_av instead.
    }

    // 5) Audio metadata (8 kHz mono IMA ADPCM, 4-byte block header + 2048 samples).
    for (uint8_t k = 0; k < 2; ++k) {
        const air_audio_t *au = air_audio(&p, k);
        CHECK(au && au->rate == 8000 && au->channels == 1 && au->kind == k, "audio 8k mono metadata");
        CHECK(au && au->len > 1028 && au->len % 1028u == 0, "ADPCM block alignment");
        if (au) printf("AUDIO kind=%u off=%u bytes=%u blocks=%u samples=%u\n", (unsigned)k,
                       (unsigned)au->off, (unsigned)au->len, (unsigned)(au->len / 1028u),
                       (unsigned)((au->len / 1028u) * 2048u));
    }

    // 5b) Recall start at an arbitrary frame applies all visual deltas incl. the target frame.
    {
        int sn = -1; unsigned sf = 0;
        for (uint16_t ni = 0; ni < m->node_count && sn < 0; ++ni) {
            const air_node_t *n = air_node(&p, ni);
            if (!n) continue;
            for (uint16_t j = 1; j < n->frame_count; ++j) {
                const air_frame_t *f = air_frame(&p, (uint16_t)(n->frame_first + j));
                if (f && f->delta != AIR_NONE16) { sn = ni; sf = j; break; }
            }
        }
        CHECK(sn >= 0, "found node/frame with delta for recall test");
        if (sn >= 0) {
            int32_t zero[AIR_FLAG_MAX]; memset(zero, 0, sizeof(zero));
            air_engine_t a, b;
            air_engine_start_full(&a, &p, (uint16_t)sn, (uint16_t)sf, zero, true, AIR_NONE16);
            air_engine_start_full(&b, &p, (uint16_t)sn, 0, zero, true, AIR_NONE16);
            for (unsigned k = 0; k < sf; ++k) CHECK(air_engine_advance(&b, &p), "advance to recall frame");
            CHECK(a.error == 0 && b.error == 0, "recall start frames valid");
            CHECK(a.vis_bg == b.vis_bg && a.vis_sprite == b.vis_sprite && a.vis_date_off == b.vis_date_off,
                  "recall arbitrary frame visual state matches normal playback");
            air_engine_t c;
            air_engine_start_full(&c, &p, (uint16_t)sn, (uint16_t)(air_node(&p, (uint16_t)sn)->frame_count), zero, true, AIR_NONE16);
            CHECK(c.error != 0, "recall out-of-range frame rejected");
        }
    }

    // 6) 11-ending witness regression through the actual pack engine.
    uint32_t seen_endings_mask = 0;
    unsigned total_steps = 0, total_picks = 0, total_lines = 0;
    for (unsigned i = 0; i < KW_PLAN_COUNT; ++i) {
        const kw_plan_t *plan = &KW_PLANS[i];
        unsigned steps = 0, choices_n = 0, lines = 0;
        CHECK(run_witness(&p, plan, &steps, &choices_n, &lines, NULL), plan->id);
        CHECK(choices_n == plan->pick_count, "witness consumed all choices");
        seen_endings_mask |= 1u << i;
        total_steps += steps; total_picks += choices_n; total_lines += lines;
        printf("WITNESS %-12s node=%s picks=%u steps=%u lines=%u\n", plan->id, plan->node,
               choices_n, steps, lines);
    }
    CHECK(seen_endings_mask == 0x7FFu, "all 11 endings witnessed");
    CHECK(total_picks == 855, "sum witness picks 855");
    printf("WITNESS_TOTAL plans=%u picks=%u steps=%u lines=%u\n", KW_PLAN_COUNT, total_picks, total_steps, total_lines);

    if (g_fail) { fprintf(stderr, "FAILURES: %d\n", g_fail); free(blob); return 1; }
    printf("KANON_PACK_TESTS_OK\n");
    free(blob);
    return 0;
}
