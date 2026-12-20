// tests/test_hamidashi_all.c -- Host verification of the final five HMPK01 packs.
#include "air_engine.h"
#include "air_font_metrics.h"
#include "air_image.h"
#include "air_pack.h"
#include "air_route_policy.h"
#include "air_text.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    const char *name;
    const char *path;
    int route;
    uint32_t nodes, frames, choices, endings, memories;
    uint32_t groups, items, chapters;
} pkg_spec_t;

static const pkg_spec_t k_specs[5] = {
    { "common", NULL, 0,  93, 10300, 16, 1, 0,  7,  47, 46 },
    { "hiy",    NULL, 1,  52,  5464,  4, 1, 6, 22, 184, 21 },
    { "kan",    NULL, 2,  50,  5638,  4, 1, 5, 21, 161, 20 },
    { "asu",    NULL, 3,  56,  5888,  8, 1, 5, 21, 176, 22 },
    { "shi",    NULL, 4,  42,  4805,  2, 1, 5, 22, 160, 20 },
};

static const char *route_clear_name(uint16_t route)
{
    switch (route) {
    case 0: return "normalClear";
    case 1: return "hiyClear";
    case 2: return "kanClear";
    case 3: return "asuClear";
    case 4: return "shiClear";
    default: return NULL;
    }
}

static unsigned char *load_file(const char *path, size_t *size)
{
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (n <= 0) { fclose(f); return NULL; }
    unsigned char *buf = (unsigned char *)malloc((size_t)n);
    if (!buf) { fclose(f); return NULL; }
    if (fread(buf, 1, (size_t)n, f) != (size_t)n) { free(buf); fclose(f); return NULL; }
    fclose(f);
    *size = (size_t)n;
    return buf;
}

static uint64_t fnv1a(const void *data, size_t len)
{
    const unsigned char *p = (const unsigned char *)data;
    uint64_t h = 1469598103934665603ULL;
    for (size_t i = 0; i < len; ++i) {
        h ^= p[i];
        h *= 1099511628211ULL;
    }
    return h;
}

static uint64_t state_hash(const air_engine_t *e)
{
    uint64_t h = fnv1a(e, sizeof(*e));
    h ^= h >> 33;
    h *= 0xff51afd7ed558ccdULL;
    h ^= h >> 33;
    return h ? h : 1u;
}

typedef struct {
    uint64_t *slots;
    size_t cap;
    size_t used;
} hashset_t;

static bool hashset_init(hashset_t *s, size_t cap)
{
    memset(s, 0, sizeof(*s));
    s->slots = (uint64_t *)calloc(cap, sizeof(uint64_t));
    if (!s->slots) return false;
    s->cap = cap;
    return true;
}

static bool hashset_add(hashset_t *s, uint64_t key)
{
    if (s->used * 10 >= s->cap * 6) {
        const size_t ncap = s->cap * 2;
        uint64_t *nslots = (uint64_t *)calloc(ncap, sizeof(uint64_t));
        if (!nslots) return false;
        for (size_t i = 0; i < s->cap; ++i) {
            if (!s->slots[i]) continue;
            size_t j = (size_t)(s->slots[i] & (ncap - 1));
            while (nslots[j]) j = (j + 1) & (ncap - 1);
            nslots[j] = s->slots[i];
        }
        free(s->slots);
        s->slots = nslots;
        s->cap = ncap;
    }
    size_t i = (size_t)(key & (s->cap - 1));
    while (s->slots[i]) {
        if (s->slots[i] == key) return false;
        i = (i + 1) & (s->cap - 1);
    }
    s->slots[i] = key;
    s->used++;
    return true;
}

static void hashset_free(hashset_t *s)
{
    free(s->slots);
    memset(s, 0, sizeof(*s));
}

typedef struct {
    air_engine_t *items;
    size_t count;
    size_t cap;
} eng_stack_t;

static bool stack_push(eng_stack_t *st, const air_engine_t *e)
{
    if (st->count == st->cap) {
        size_t ncap = st->cap ? st->cap * 2 : 64;
        air_engine_t *n = (air_engine_t *)realloc(st->items, ncap * sizeof(*n));
        if (!n) return false;
        st->items = n;
        st->cap = ncap;
    }
    st->items[st->count++] = *e;
    return true;
}

typedef struct {
    uint8_t node_seen[512];
    uint64_t choice_seen;
    uint8_t ending_seen[32];
    uint8_t handoff_seen[8];
    uint32_t frames_visited;
    uint32_t states_visited;
    uint32_t end_count;
} explore_stats_t;

static void mark_bit(uint8_t *bits, uint32_t index)
{
    bits[index >> 3] |= (uint8_t)(1u << (index & 7u));
}

static bool get_bit(const uint8_t *bits, uint32_t index)
{
    return (bits[index >> 3] & (1u << (index & 7u))) != 0;
}

static int explore_pack(const air_pack_t *pack, uint16_t start_node, uint32_t clear_mask,
                        bool chapter_mode, bool memory_mode, explore_stats_t *st,
                        hashset_t *seen, eng_stack_t *stack)
{
    memset(st, 0, sizeof(*st));
    memset(seen, 0, sizeof(*seen));
    memset(stack, 0, sizeof(*stack));
    if (!hashset_init(seen, 1u << 15)) return 1;
    air_engine_t start;
    air_engine_start_ex(&start, pack, start_node, clear_mask, chapter_mode, memory_mode);
    if (start.error || !stack_push(stack, &start)) { hashset_free(seen); return 1; }

    while (stack->count) {
        air_engine_t eng = stack->items[--stack->count];
        for (uint32_t steps = 0; ; ++steps) {
            if (steps > 200000u) {
                fprintf(stderr, "explore exceeded step limit node=%u\n", (unsigned)eng.node);
                goto fail;
            }
            if (!hashset_add(seen, state_hash(&eng))) break;
            st->states_visited++;
            air_engine_view_t view;
            const air_step_t step = air_engine_view(&eng, pack, &view);
            if (step == AIR_STEP_ERROR) {
                char id[64] = "?";
                const air_node_t *n = air_node(pack, eng.node);
                if (n) air_text_z(pack, n->id_off, id, sizeof(id));
                fprintf(stderr, "engine error at node %u (%s) frame %u\n",
                        (unsigned)eng.node, id, (unsigned)eng.frame);
                goto fail;
            }
            if (step == AIR_STEP_END) {
                mark_bit(st->node_seen, view.node);
                st->end_count++;
                if (view.ending != AIR_NONE16) {
                    mark_bit(st->ending_seen, view.ending);
                    const air_ending_t *en = air_ending(pack, view.ending);
                    const uint16_t route = en ? en->route : 0xFFFFu;
                    const char *flag_name = route_clear_name(route);
                    int16_t fi = flag_name ? air_flag_find(pack, flag_name) : -1;
                    if (fi >= 0) {
                        const int32_t val = air_engine_flag_value(&eng, (uint16_t)fi);
                        if (chapter_mode) {
                            if (val != 0) {
                                fprintf(stderr, "chapter/memory mode set clear flag %s\n", flag_name);
                                goto fail;
                            }
                        } else if (val != 1) {
                            fprintf(stderr, "normal ending did not set clear flag %s (val=%d)\n",
                                    flag_name, (int)val);
                            goto fail;
                        }
                    }
                }
                break;
            }
            if (step == AIR_STEP_HANDOFF) {
                mark_bit(st->node_seen, view.node);
                if (view.handoff_route < 8) mark_bit(st->handoff_seen, view.handoff_route);
                break;
            }
            if (step == AIR_STEP_LINE || step == AIR_STEP_OP) {
                mark_bit(st->node_seen, view.node);
                st->frames_visited++;
                if (!air_engine_advance(&eng, pack)) {
                    fprintf(stderr, "advance failed node=%u frame=%u\n",
                            (unsigned)eng.node, (unsigned)eng.frame);
                    goto fail;
                }
                continue;
            }
            if (step == AIR_STEP_CHOICE) {
                mark_bit(st->node_seen, view.node);
                for (uint8_t i = 0; i < view.visible; ++i) {
                    const uint16_t idx = view.visible_index[i];
                    if (idx >= 64) {
                        fprintf(stderr, "choice index too large: %u\n", (unsigned)idx);
                        goto fail;
                    }
                    st->choice_seen |= (1ULL << idx);
                    air_engine_t branch = eng;
                    if (!air_engine_choose(&branch, pack, i)) {
                        fprintf(stderr, "choose failed node=%u idx=%u\n",
                                (unsigned)eng.node, (unsigned)idx);
                        goto fail;
                    }
                    if (!stack_push(stack, &branch)) goto fail;
                }
                break;
            }
            goto fail;
        }
    }
    free(stack->items);
    stack->items = NULL;
    stack->cap = 0;
    hashset_free(seen);
    return 0;

fail:
    free(stack->items);
    stack->items = NULL;
    stack->cap = 0;
    hashset_free(seen);
    return 1;
}

static int page_width_ok(const char *page, int max_lines, int max_width)
{
    int lines = 1;
    int width = 0;
    for (size_t i = 0; page[i];) {
        const unsigned char c = (unsigned char)page[i];
        uint32_t cp = 0;
        size_t n = 1;
        if (c < 0x80u) {
            cp = c;
        } else if ((c & 0xE0u) == 0xC0u && page[i + 1]) {
            cp = ((uint32_t)(c & 0x1Fu) << 6) | ((unsigned char)page[i + 1] & 0x3Fu);
            n = 2;
        } else if ((c & 0xF0u) == 0xE0u && page[i + 1] && page[i + 2]) {
            cp = ((uint32_t)(c & 0x0Fu) << 12) |
                 ((uint32_t)((unsigned char)page[i + 1] & 0x3Fu) << 6) |
                 ((unsigned char)page[i + 2] & 0x3Fu);
            n = 3;
        } else if ((c & 0xF8u) == 0xF0u && page[i + 1] && page[i + 2] && page[i + 3]) {
            cp = ((uint32_t)(c & 0x07u) << 18) |
                 ((uint32_t)((unsigned char)page[i + 1] & 0x3Fu) << 12) |
                 ((uint32_t)((unsigned char)page[i + 2] & 0x3Fu) << 6) |
                 ((unsigned char)page[i + 3] & 0x3Fu);
            n = 4;
        } else {
            cp = '?';
        }
        i += n;
        if (cp == '\n') {
            if (++lines > max_lines) return 0;
            width = 0;
            continue;
        }
        width += air_font_advance_px(cp);
        if (width > max_width) return 0;
    }
    return 1;
}

static int check_layout(const char *text, const air_layout_t *layout, int max_width)
{
    if (!text || !text[0]) return 1;
    uint32_t offs[AIR_MAX_PAGES + 1];
    char page[AIR_PAGE_TEXT_CAP];
    const int count = air_text_pages(text, layout, offs, AIR_MAX_PAGES + 1);
    if (count < 1 || count >= AIR_MAX_PAGES) return 0;
    for (int i = 0; i < count; ++i) {
        uint32_t s = 0, e = 0;
        if (!air_text_page_text(text, layout, i, &s, &e, page, sizeof(page))) return 0;
        if (page[0] == 0) return 0;
        if (!page_width_ok(page, layout->lines_per_page, max_width)) return 0;
    }
    return 1;
}

static int check_all_text(const air_pack_t *pack, uint32_t *frames_checked, uint32_t *pages16, uint32_t *pages20)
{
    char text[AIR_PAGE_TEXT_CAP];
    for (uint16_t n = 0; n < pack->meta.node_count; ++n) {
        const air_node_t *node = air_node(pack, n);
        if (!node) return 1;
        for (uint16_t i = 0; i < node->frame_count; ++i) {
            const air_frame_t *f = air_frame(pack, (uint16_t)(node->frame_first + i));
            if (!f) return 1;
            air_text_copy(pack, node->text_base + f->text_off, f->text_len, text, sizeof(text));
            if (!check_layout(text, &AIR_LAYOUT_16, 306) ||
                !check_layout(text, &AIR_LAYOUT_20, 243)) {
                char id[64] = "?";
                air_text_z(pack, node->id_off, id, sizeof(id));
                fprintf(stderr, "pagination failed node=%s frame=%u\n", id, (unsigned)i);
                return 1;
            }
            (*frames_checked)++;
            if (text[0]) {
                uint32_t offs[AIR_MAX_PAGES + 1];
                *pages16 += (uint32_t)air_text_pages(text, &AIR_LAYOUT_16, offs, AIR_MAX_PAGES + 1);
                *pages20 += (uint32_t)air_text_pages(text, &AIR_LAYOUT_20, offs, AIR_MAX_PAGES + 1);
            }
        }
    }
    return 0;
}

static int check_gallery(const air_pack_t *pack, uint32_t *groups_out, uint32_t *items_out,
                         uint16_t *first_scene_item)
{
    if (pack->meta.gallery_tab_count != 1) return 1;
    const air_gallery_tab_t *tab = air_gallery_tab(pack, 0);
    if (!tab || tab->count == 0) return 1;
    uint32_t items = 0;
    for (uint16_t g = 0; g < tab->count; ++g) {
        const air_gallery_group_t *grp = air_gallery_group(pack, (uint16_t)(tab->first_group + g));
        if (!grp || grp->count == 0) return 1;
        for (uint16_t j = 0; j < grp->count; ++j) {
            const air_gallery_item_t *it = air_gallery_item(pack, (uint16_t)(grp->first_item + j));
            if (!it || it->image >= pack->meta.image_count) return 1;
            if (!air_image_probe(pack, it->image)) {
                fprintf(stderr, "gallery image probe failed item=%u image=%u\n",
                        (unsigned)j, (unsigned)it->image);
                return 1;
            }
            if (first_scene_item && *first_scene_item == AIR_NONE16) *first_scene_item = it->image;
            items++;
        }
    }
    *groups_out += tab->count;
    *items_out += items;
    return 0;
}

static int check_op(const air_pack_t *pack, uint32_t *op_frame_count, char *op_node_id, size_t id_cap,
                    uint16_t *op_local_frame)
{
    const air_op_t *op = air_op(pack);
    if (!op || op->count != 177 || op->fps != 2 || op->duration_ms != 89690) {
        fprintf(stderr, "unexpected OP metadata count=%u fps=%u duration=%u\n",
                op ? (unsigned)op->count : 0u, op ? (unsigned)op->fps : 0u,
                op ? (unsigned)op->duration_ms : 0u);
        return 1;
    }
    uint32_t prev = 0;
    for (uint16_t i = 0; i < op->count; ++i) {
        const uint32_t ms = air_op_cue_ms(pack, i);
        if (i > 0 && ms < prev) { fprintf(stderr, "OP cues not monotonic\n"); return 1; }
        prev = ms;
    }
    if (pack->meta.audio_count != 2) return 1;
    const air_audio_t *a0 = air_audio(pack, 0);
    const air_audio_t *a1 = air_audio(pack, 1);
    if (!a0 || !a1 || a0->rate != 8000 || a1->rate != 8000 || a0->channels != 1 || a1->channels != 1) {
        fprintf(stderr, "unexpected audio metadata\n");
        return 1;
    }
    for (uint16_t n = 0; n < pack->meta.node_count; ++n) {
        const air_node_t *node = air_node(pack, n);
        for (uint16_t i = 0; i < node->frame_count; ++i) {
            const air_frame_t *f = air_frame(pack, (uint16_t)(node->frame_first + i));
            if (f && (f->flags & AIR_FRAME_OP)) {
                (*op_frame_count)++;
                air_text_z(pack, node->id_off, op_node_id, id_cap);
                *op_local_frame = i;
            }
        }
    }
    return 0;
}

typedef struct {
    uint8_t node_seen[512];
    uint64_t choice_seen;
    uint8_t ending_seen[32];
    uint8_t handoff_seen[8];
    uint32_t frames_visited;
    uint32_t states_visited;
    uint32_t end_count;
} union_stats_t;

static void union_add(union_stats_t *u, const explore_stats_t *s, uint32_t end_count)
{
    for (size_t i = 0; i < sizeof(u->node_seen); ++i) u->node_seen[i] |= s->node_seen[i];
    u->choice_seen |= s->choice_seen;
    for (size_t i = 0; i < sizeof(u->ending_seen); ++i) u->ending_seen[i] |= s->ending_seen[i];
    for (size_t i = 0; i < sizeof(u->handoff_seen); ++i) u->handoff_seen[i] |= s->handoff_seen[i];
    u->frames_visited += s->frames_visited;
    u->states_visited += s->states_visited;
    u->end_count += end_count;
}

int main(int argc, char **argv)
{
    if (argc != 6) {
        fprintf(stderr, "usage: %s common.bin hiy.bin kan.bin asu.bin shi.bin\n", argv[0]);
        return 2;
    }
    unsigned char *bufs[5] = {0};
    size_t sizes[5] = {0};
    air_pack_t packs[5];
    memset(packs, 0, sizeof(packs));
    static const uint32_t route_chapters[5] = { 46, 21, 20, 22, 20 };

    uint32_t total_nodes = 0, total_frames = 0, total_choices = 0, total_endings = 0;
    uint32_t total_memories = 0, total_groups = 0, total_items = 0, total_chapters = 0;
    uint32_t total_installed_chapters = 0, total_text_frames = 0, pages16 = 0, pages20 = 0;
    uint32_t total_op_flags = 0;
    char op_node_id[64] = "";
    uint16_t op_local_frame = 0;
    static char node_ids[320][64];
    uint32_t node_id_count = 0;

    for (int i = 0; i < 5; ++i) {
        bufs[i] = load_file(argv[i + 1], &sizes[i]);
        if (!bufs[i]) { fprintf(stderr, "load failed: %s\n", argv[i + 1]); return 2; }
        const char *err = NULL;
        if (!air_pack_open(&packs[i], bufs[i], (uint32_t)sizes[i], &err)) {
            fprintf(stderr, "pack open failed (%s): %s\n", k_specs[i].name, err ? err : "?");
            return 1;
        }
        const air_pack_t *p = &packs[i];
        const pkg_spec_t *sp = &k_specs[i];
        if (p->meta.node_count != sp->nodes || p->meta.frame_count != sp->frames ||
            p->meta.choice_count != sp->choices || p->meta.ending_count != sp->endings ||
            p->meta.memory_count != sp->memories || p->meta.gallery_group_count != sp->groups ||
            p->meta.gallery_item_count != sp->items || p->meta.chapter_count != 129 ||
            p->meta.route_count != 5 || p->meta.gallery_tab_count != 1) {
            fprintf(stderr, "count mismatch for %s\n", sp->name);
            return 1;
        }
        total_nodes += p->meta.node_count;
        total_frames += p->meta.frame_count;
        total_choices += p->meta.choice_count;
        total_endings += p->meta.ending_count;
        total_memories += p->meta.memory_count;

        for (uint16_t n = 0; n < p->meta.node_count; ++n) {
            const air_node_t *node = air_node(p, n);
            char id[64] = "";
            air_text_z(p, node->id_off, id, sizeof(id));
            for (uint32_t j = 0; j < node_id_count; ++j) {
                if (strcmp(node_ids[j], id) == 0) {
                    fprintf(stderr, "duplicate node id %s\n", id);
                    return 1;
                }
            }
            if (node_id_count < 320) {
                memcpy(node_ids[node_id_count], id, strlen(id) + 1);
                node_id_count++;
            }
        }

        uint32_t t16 = 0, t20 = 0;
        if (check_all_text(p, &total_text_frames, &t16, &t20)) return 1;
        pages16 += t16;
        pages20 += t20;
        if (check_gallery(p, &total_groups, &total_items, NULL)) return 1;
        static uint8_t alpha_scratch[10240];
        uint32_t faces_checked = 0;
        const uint8_t expected_face_bits = sp->route == 0 ? 3 : 4;
        for (uint16_t im = 0; im < p->meta.image_count; ++im) {
            const air_image_t *entry = air_image(p, im);
            if (!entry) return 1;
            if (entry->kind == AIR_IMG_BODY && entry->flags != 0) {
                fprintf(stderr, "body flags changed pack=%s image=%u\n", sp->name, (unsigned)im);
                return 1;
            }
            if (entry->kind == AIR_IMG_FACE && entry->mask_len > 0) {
                if (!(entry->flags & AIR_IMG_FLAG_ALPHA_RLE) ||
                    air_image_alpha_bits(entry) != expected_face_bits) {
                    fprintf(stderr, "face alpha flags bad pack=%s image=%u flags=0x%02x\n",
                            sp->name, (unsigned)im, (unsigned)entry->flags);
                    return 1;
                }
                int aw = 0, ah = 0;
                if (!air_alpha_expand(p, im, alpha_scratch, sizeof(alpha_scratch), &aw, &ah) ||
                    aw != entry->w || ah != entry->h) {
                    fprintf(stderr, "alpha expand failed pack=%s image=%u\n",
                            sp->name, (unsigned)im);
                    return 1;
                }
                uint32_t nonzero = 0;
                for (int i = 0; i < aw * ah; ++i) nonzero += alpha_scratch[i] != 0;
                if (nonzero == 0) {
                    fprintf(stderr, "empty face alpha pack=%s image=%u\n",
                            sp->name, (unsigned)im);
                    return 1;
                }
                faces_checked++;
            }
            if (!air_image_probe(p, im)) {
                fprintf(stderr, "image probe failed pack=%s image=%u\n", sp->name, (unsigned)im);
                return 1;
            }
        }
        printf("pack %s sprite flags/alpha: body=1bpp faces=%u bits=%u\n",
               sp->name, (unsigned)faces_checked, (unsigned)expected_face_bits);

        uint32_t op_here = 0;
        if (check_op(p, &op_here, op_node_id, sizeof(op_node_id), &op_local_frame)) return 1;
        total_op_flags += op_here;

        uint32_t installed = 0;
        uint32_t chapter_rows = 0;
        for (uint16_t r = 0; r < p->meta.route_count; ++r) {
            const air_route_t *row = air_route(p, r);
            if (!row || row->count != route_chapters[r] || row->first_chapter != chapter_rows) {
                fprintf(stderr, "route %u chapter metadata mismatch in %s\n", (unsigned)r, sp->name);
                return 1;
            }
            const bool route_installed = (row->flags & 1u) && row->entry_node != AIR_NONE16;
            const bool should_install = (int)r == sp->route;
            if (route_installed != should_install) {
                fprintf(stderr, "route installed flag mismatch pack=%s route=%u\n", sp->name, (unsigned)r);
                return 1;
            }
            if (should_install && row->entry_node >= p->meta.node_count) {
                fprintf(stderr, "route entry invalid pack=%s\n", sp->name);
                return 1;
            }
            for (uint16_t c = 0; c < row->count; ++c) {
                const air_chapter_t *ch = air_chapter(p, (uint16_t)(row->first_chapter + c));
                if (!ch || (ch->route != r && ch->route != 0xFFFFu)) {
                    fprintf(stderr, "chapter row invalid pack=%s route=%u c=%u\n", sp->name, (unsigned)r, (unsigned)c);
                    return 1;
                }
                const bool ch_installed = (ch->flags & 1u) && ch->node != AIR_NONE16;
                if (ch_installed != should_install) {
                    fprintf(stderr, "chapter install mismatch pack=%s route=%u c=%u\n", sp->name, (unsigned)r, (unsigned)c);
                    return 1;
                }
                if (ch_installed) installed++;
                chapter_rows++;
            }
        }
        if (chapter_rows != 129 || installed != sp->chapters) {
            fprintf(stderr, "chapter totals pack=%s rows=%u installed=%u\n", sp->name,
                    (unsigned)chapter_rows, (unsigned)installed);
            return 1;
        }
        total_chapters += chapter_rows;
        total_installed_chapters += installed;

        for (uint16_t m = 0; m < p->meta.memory_count; ++m) {
            const air_memory_t *mem = air_memory(p, m);
            if (!mem || mem->node >= p->meta.node_count) {
                fprintf(stderr, "memory record invalid pack=%s\n", sp->name);
                return 1;
            }
            if (air_node(p, mem->node)->route != (uint16_t)sp->route) {
                fprintf(stderr, "memory node route mismatch pack=%s\n", sp->name);
                return 1;
            }
        }
        printf("pack %s size=%zu nodes=%u frames=%u choices=%u memories=%u groups=%u items=%u chapters=%u/129\n",
               sp->name, sizes[i], (unsigned)p->meta.node_count, (unsigned)p->meta.frame_count,
               (unsigned)p->meta.choice_count, (unsigned)p->meta.memory_count,
               (unsigned)p->meta.gallery_group_count, (unsigned)p->meta.gallery_item_count,
               (unsigned)installed);
    }

    if (total_nodes != 293 || total_frames != 32095 || total_choices != 34 ||
        total_endings != 5 || total_memories != 21 || total_groups != 93 ||
        total_items != 728 || total_installed_chapters != 129 || total_chapters != 645) {
        fprintf(stderr, "cross-pack totals mismatch nodes=%u frames=%u choices=%u endings=%u memories=%u groups=%u items=%u chapters=%u/%u\n",
                total_nodes, total_frames, total_choices, total_endings, total_memories,
                total_groups, total_items, total_installed_chapters, total_chapters);
        return 1;
    }
    if (total_text_frames != 32095) {
        fprintf(stderr, "text frames checked %u != 32095\n", total_text_frames);
        return 1;
    }
    if (total_op_flags != 1 || strcmp(op_node_id, "com_24") != 0 || op_local_frame != 192) {
        fprintf(stderr, "OP frame flag check failed count=%u node=%s local=%u\n",
                total_op_flags, op_node_id, (unsigned)op_local_frame);
        return 1;
    }
    printf("gallery total: %u groups / %u items; chapters: %u installed across 5 routes; text frames: %u (pages16=%u pages20=%u)\n",
           total_groups, total_items, total_installed_chapters, total_text_frames, pages16, pages20);

    union_stats_t all[5];
    memset(all, 0, sizeof(all));
    explore_stats_t st;
    hashset_t seen;
    eng_stack_t stack;
    memset(&seen, 0, sizeof(seen));
    memset(&stack, 0, sizeof(stack));

    const air_route_t *r0 = air_route(&packs[0], 0);
    if (!r0 || r0->entry_node == AIR_NONE16) { fprintf(stderr, "common entry invalid\n"); return 1; }
    if (explore_pack(&packs[0], r0->entry_node, 0, false, false, &st, &seen, &stack)) return 1;
    uint8_t common_handoffs[8];
    memcpy(common_handoffs, st.handoff_seen, sizeof(common_handoffs));
    const bool common_normal_end = get_bit(st.ending_seen, 0);
    union_add(&all[0], &st, st.end_count);
    if (!common_normal_end) { fprintf(stderr, "common normal ending unreachable\n"); return 1; }
    for (int r = 1; r <= 4; ++r) {
        if (!get_bit(common_handoffs, (uint32_t)r)) {
            fprintf(stderr, "common handoff route %d unreachable\n", r);
            return 1;
        }
    }
    printf("common normal game: end=%u handoffs=%u/%u/%u/%u states=%u frames=%u\n",
           common_normal_end ? 1u : 0u,
           get_bit(common_handoffs, 1) ? 1u : 0u, get_bit(common_handoffs, 2) ? 1u : 0u,
           get_bit(common_handoffs, 3) ? 1u : 0u, get_bit(common_handoffs, 4) ? 1u : 0u,
           st.states_visited, st.frames_visited);

    uint16_t unlocked_mask = 0;
    uint32_t route_normal_ends = 0;
    for (int r = 1; r <= 4; ++r) {
        unlocked_mask |= (uint16_t)(1u << r);
        const air_route_t *rr = air_route(&packs[r], (uint16_t)r);
        if (!rr || rr->entry_node == AIR_NONE16) {
            fprintf(stderr, "route %d entry invalid\n", r); return 1;
        }
        if (explore_pack(&packs[r], rr->entry_node, 0, false, false, &st, &seen, &stack)) return 1;
        if (!get_bit(st.ending_seen, 0)) {
            fprintf(stderr, "route %d normal ending unreachable\n", r); return 1;
        }
        if (st.handoff_seen[0] || st.handoff_seen[1] || st.handoff_seen[2] || st.handoff_seen[3] ||
            st.handoff_seen[4]) {
            fprintf(stderr, "route pack %d unexpectedly handed off\n", r); return 1;
        }
        route_normal_ends++;
        union_add(&all[r], &st, st.end_count);
        printf("cross-package route %s: common handoff bit=1 unlocked_mask=0x%04x entry=%u ending=1 states=%u frames=%u\n",
               k_specs[r].name, (unsigned)unlocked_mask, (unsigned)rr->entry_node,
               st.states_visited, st.frames_visited);
    }
    if ((unlocked_mask & 0x1Eu) != 0x1Eu || route_normal_ends != 4) {
        fprintf(stderr, "route flag simulation failed\n"); return 1;
    }
    uint32_t endings_reached = (common_normal_end ? 1u : 0u) + route_normal_ends;
    if (endings_reached != 5) { fprintf(stderr, "endings reached %u != 5\n", endings_reached); return 1; }

    // Standalone route packages with prog all zero: unlocked_mask=0, clear_mask=0,
    // selected_route=0, handoff=0. Each route package must still start its own route
    // from the entry node and reach its ending in normal mode; finishing the route
    // writes clear_mask only, and the shared unlock record stays readable.
    printf("standalone route packs (prog all-zero: clear_mask=0 unlocked_mask=0 selected_route=0 handoff=0):\n");
    for (int r = 1; r <= 4; ++r) {
        const air_pack_t *p = &packs[r];
        const air_route_t *rr = air_route(p, (uint16_t)r);
        if (!rr || rr->entry_node == AIR_NONE16 || !(rr->flags & 1u)) {
            fprintf(stderr, "standalone %s entry invalid\n", k_specs[r].name);
            return 1;
        }
        const bool own_installed = (rr->flags & 1u) != 0;
        if (!air_route_policy_playable((uint8_t)r, (uint8_t)r, own_installed, 0, 0)) {
            fprintf(stderr, "standalone %s own route not playable with prog all zero\n", k_specs[r].name);
            return 1;
        }
        if (air_route_policy_playable(0, (uint8_t)r, own_installed, 0, 0)) {
            fprintf(stderr, "standalone %s common package would reject locked route\n", k_specs[r].name);
            return 1;
        }
        for (uint16_t other = 0; other < p->meta.route_count; ++other) {
            if (other == (uint16_t)r) continue;
            const air_route_t *orow = air_route(p, other);
            const bool oinst = orow && (orow->flags & 1u) && orow->entry_node != AIR_NONE16;
            if (oinst || air_route_policy_playable((uint8_t)r, (uint8_t)other, oinst, 0, 0)) {
                fprintf(stderr, "standalone %s other route %u unexpectedly available\n",
                        k_specs[r].name, (unsigned)other);
                return 1;
            }
        }
        air_engine_t seng;
        air_engine_start(&seng, p, rr->entry_node, 0);
        int steps = 0, choices = 0, ended = 0;
        unsigned ending_idx = 0;
        for (int guard = 0; guard < 100000; ++guard) {
            air_engine_view_t sview;
            const air_step_t sstep = air_engine_view(&seng, p, &sview);
            if (sstep == AIR_STEP_ERROR) {
                fprintf(stderr, "standalone %s error at %s\n", k_specs[r].name,
                        air_engine_node_id(p, &seng));
                return 1;
            }
            if (sstep == AIR_STEP_HANDOFF) {
                fprintf(stderr, "standalone %s unexpected handoff\n", k_specs[r].name);
                return 1;
            }
            if (sstep == AIR_STEP_END) { ended = 1; ending_idx = (unsigned)sview.ending; break; }
            if (sstep == AIR_STEP_CHOICE) {
                if (sview.visible < 1 || !air_engine_choose(&seng, p, 0)) {
                    fprintf(stderr, "standalone %s choose failed at %s\n", k_specs[r].name,
                            air_engine_node_id(p, &seng));
                    return 1;
                }
                choices++;
                continue;
            }
            if (sstep == AIR_STEP_LINE || sstep == AIR_STEP_OP) {
                steps++;
                if (!air_engine_advance(&seng, p)) {
                    fprintf(stderr, "standalone %s advance failed at %s\n", k_specs[r].name,
                            air_engine_node_id(p, &seng));
                    return 1;
                }
                continue;
            }
        }
        if (!ended || ending_idx >= p->meta.ending_count) {
            fprintf(stderr, "standalone %s did not reach ending\n", k_specs[r].name);
            return 1;
        }
        const air_ending_t *se = air_ending(p, (uint16_t)ending_idx);
        if (!se || se->route != (uint16_t)r) {
            fprintf(stderr, "standalone %s ending route %u expected %d\n", k_specs[r].name,
                    se ? (unsigned)se->route : 999u, r);
            return 1;
        }
        const uint16_t resulting_clear = (uint16_t)(1u << r);
        if (!air_route_policy_cleared((uint8_t)r, resulting_clear) ||
            !air_route_policy_shared_unlocked((uint8_t)r, 0, resulting_clear) ||
            !air_route_policy_playable(0, (uint8_t)r, true, 0, resulting_clear)) {
            fprintf(stderr, "standalone %s clear_mask shared propagation failed\n", k_specs[r].name);
            return 1;
        }
        printf("standalone zero-prog route %s: PASS entry=%u ending=%u ending_route=%u steps=%d choices=%d unlocked_mask=0x0000 -> clear_mask=0x%04x\n",
               k_specs[r].name, (unsigned)rr->entry_node, ending_idx, (unsigned)se->route,
               steps, choices, (unsigned)resulting_clear);
    }

    uint32_t explored_chapters = 0;
    for (int i = 0; i < 5; ++i) {
        const air_pack_t *p = &packs[i];
        for (uint16_t r = 0; r < p->meta.route_count; ++r) {
            const air_route_t *row = air_route(p, r);
            for (uint16_t c = 0; c < row->count; ++c) {
                const air_chapter_t *ch = air_chapter(p, (uint16_t)(row->first_chapter + c));
                if (!ch || ch->node == AIR_NONE16 || !(ch->flags & 1u)) continue;
                if (explore_pack(p, ch->node, 0, true, false, &st, &seen, &stack)) {
                    fprintf(stderr, "chapter explore failed pack=%s route=%u chapter=%u\n",
                            k_specs[i].name, (unsigned)r, (unsigned)c);
                    return 1;
                }
                union_add(&all[i], &st, st.end_count);
                explored_chapters++;
            }
        }
    }
    if (explored_chapters != 129) {
        fprintf(stderr, "explored chapters %u != 129\n", explored_chapters);
        return 1;
    }
    printf("chapters: explored=%u/129 in chapter mode (clear flags suppressed)\n", explored_chapters);

    uint32_t memories_done = 0;
    for (int i = 0; i < 5; ++i) {
        const air_pack_t *p = &packs[i];
        const int16_t scene_idx = air_flag_find(p, "is_scene");
        for (uint16_t m = 0; m < p->meta.memory_count; ++m) {
            const air_memory_t *mem = air_memory(p, m);
            air_engine_t probe;
            air_engine_start_ex(&probe, p, mem->node, 0, true, true);
            if (probe.error || !probe.chapter_mode ||
                (scene_idx < 0 || air_engine_flag_value(&probe, (uint16_t)scene_idx) != 1)) {
                fprintf(stderr, "memory mode setup failed pack=%s memory=%u\n", k_specs[i].name, (unsigned)m);
                return 1;
            }
            if (explore_pack(p, mem->node, 0, true, true, &st, &seen, &stack)) {
                fprintf(stderr, "memory explore failed pack=%s memory=%u\n", k_specs[i].name, (unsigned)m);
                return 1;
            }
            if (st.end_count == 0) {
                fprintf(stderr, "memory did not reach @end pack=%s memory=%u\n", k_specs[i].name, (unsigned)m);
                return 1;
            }
            union_add(&all[i], &st, st.end_count);
            memories_done++;
        }
    }
    if (memories_done != 21) { fprintf(stderr, "memories done %u != 21\n", memories_done); return 1; }
    printf("memories: %u/21 replayed in is_scene chapter mode and reached @end\n", memories_done);

    uint32_t choices_reached = 0;
    uint32_t nodes_viewed = 0;
    for (int i = 0; i < 5; ++i) {
        const air_pack_t *p = &packs[i];
        const uint32_t cc = p->meta.choice_count;
        const uint64_t mask = cc >= 64 ? ~0ULL : ((1ULL << cc) - 1ULL);
        const uint64_t got = all[i].choice_seen & mask;
        if (got != mask) {
            fprintf(stderr, "pack %s missing choices: got=0x%llx want=0x%llx\n",
                    k_specs[i].name, (unsigned long long)got, (unsigned long long)mask);
            return 1;
        }
        choices_reached += (uint32_t)__builtin_popcountll(got);
        uint32_t seen_nodes = 0;
        for (uint16_t n = 0; n < p->meta.node_count; ++n) {
            if (get_bit(all[i].node_seen, n)) seen_nodes++;
        }
        nodes_viewed += seen_nodes;
        printf("pack %s coverage: choices=%u/%u memories=%u/%u nodes_with_view=%u/%u\n",
               k_specs[i].name, (unsigned)__builtin_popcountll(got), (unsigned)cc,
               (unsigned)p->meta.memory_count, (unsigned)p->meta.memory_count,
               (unsigned)seen_nodes, (unsigned)p->meta.node_count);
    }
    if (choices_reached != 34) { fprintf(stderr, "choices reached %u != 34\n", choices_reached); return 1; }
    printf("choices: %u/34 reached across normal, chapter and memory modes; nodes_with_view=%u/%u\n",
           choices_reached, nodes_viewed, total_nodes);

    uint16_t com24 = AIR_NONE16;
    for (uint16_t n = 0; n < packs[0].meta.node_count; ++n) {
        char id[64] = "";
        air_text_z(&packs[0], air_node(&packs[0], n)->id_off, id, sizeof(id));
        if (strcmp(id, "com_24") == 0) { com24 = n; break; }
    }
    if (com24 == AIR_NONE16) { fprintf(stderr, "com_24 missing\n"); return 1; }
    air_engine_t eng;
    air_engine_start_ex(&eng, &packs[0], com24, 0, true, false);
    air_engine_view_t view;
    bool saw_op = false;
    for (int s = 0; s < 500; ++s) {
        const air_step_t step = air_engine_view(&eng, &packs[0], &view);
        if (step == AIR_STEP_OP) { saw_op = true; break; }
        if (step != AIR_STEP_LINE) { fprintf(stderr, "unexpected step before OP: %d\n", (int)step); return 1; }
        if (!air_engine_advance(&eng, &packs[0])) { fprintf(stderr, "advance before OP failed\n"); return 1; }
    }
    if (!saw_op || view.frame != 192) {
        fprintf(stderr, "OP trigger step not reached (saw=%d frame=%u)\n", saw_op ? 1 : 0, (unsigned)view.frame);
        return 1;
    }
    if (!air_engine_advance(&eng, &packs[0]) || eng.error) {
        fprintf(stderr, "advance after OP failed\n"); return 1;
    }
    if (air_engine_view(&eng, &packs[0], &view) == AIR_STEP_OP) {
        fprintf(stderr, "OP step did not advance\n"); return 1;
    }
    printf("OP trigger: com_24 frame 192 -> AIR_STEP_OP -> advance proceeds\n");

    uint16_t *pixels = (uint16_t *)calloc((size_t)AIR_SCREEN_W * AIR_SCREEN_H, sizeof(uint16_t));
    if (!pixels) return 1;
    air_canvas_t canvas = { .canvas = NULL, .pixels = pixels, .canvas_h = AIR_CANVAS_H };
    bool five_found = false;
    uint16_t five_pack = 0, five_pic = 0;
    for (int i = 0; i < 5 && !five_found; ++i) {
        const air_pack_t *p = &packs[i];
        for (uint16_t pic = 0; pic < p->meta.picture_count; ++pic) {
            const air_picture_t *pc = air_picture(p, pic);
            if (pc && pc->count == 5 && pc->bg != AIR_NONE16) {
                five_pack = (uint16_t)i;
                five_pic = pic;
                five_found = true;
                break;
            }
        }
    }
    if (!five_found) { fprintf(stderr, "no 5-layer picture found\n"); free(pixels); return 1; }
    if (!air_image_scene(&canvas, &packs[five_pack], five_pic)) {
        fprintf(stderr, "5-layer scene decode failed\n"); free(pixels); return 1;
    }
    uint32_t top_nonzero = 0, bottom_nonzero = 0;
    for (int y = 0; y < AIR_SCREEN_H; ++y) {
        for (int x = 0; x < AIR_SCREEN_W; ++x) {
            if (pixels[(size_t)y * AIR_SCREEN_W + x]) {
                if (y < AIR_ART_H) top_nonzero++; else bottom_nonzero++;
            }
        }
    }
    if (top_nonzero < 10000 || bottom_nonzero != 0) {
        fprintf(stderr, "5-layer scene geometry bad top=%u bottom=%u\n",
                (unsigned)top_nonzero, (unsigned)bottom_nonzero);
        free(pixels); return 1;
    }
    printf("5-layer scene: pack=%u picture=%u top_nonzero=%u bottom_nonzero=%u\n",
           (unsigned)five_pack, (unsigned)five_pic, (unsigned)top_nonzero, (unsigned)bottom_nonzero);

    const air_gallery_tab_t *gtab = air_gallery_tab(&packs[0], 0);
    const air_gallery_group_t *ggrp = gtab ? air_gallery_group(&packs[0], gtab->first_group) : NULL;
    const air_gallery_item_t *gitem = ggrp ? air_gallery_item(&packs[0], ggrp->first_item) : NULL;
    if (!gitem) { fprintf(stderr, "no gallery item for CG test\n"); free(pixels); return 1; }
    memset(pixels, 0xAA, (size_t)AIR_SCREEN_W * AIR_SCREEN_H * sizeof(uint16_t));
    if (!air_image_cg(&canvas, &packs[0], gitem->image)) {
        fprintf(stderr, "CG decode failed\n"); free(pixels); return 1;
    }
    top_nonzero = 0; bottom_nonzero = 0;
    for (int y = 0; y < AIR_SCREEN_H; ++y) {
        for (int x = 0; x < AIR_SCREEN_W; ++x) {
            if (pixels[(size_t)y * AIR_SCREEN_W + x]) {
                if (y < AIR_ART_H) top_nonzero++; else bottom_nonzero++;
            }
        }
    }
    if (top_nonzero < 10000 || bottom_nonzero != 0) {
        fprintf(stderr, "CG geometry bad top=%u bottom=%u\n", (unsigned)top_nonzero, (unsigned)bottom_nonzero);
        free(pixels); return 1;
    }
    printf("CG top-aligned geometry: top_nonzero=%u bottom_nonzero=%u\n",
           (unsigned)top_nonzero, (unsigned)bottom_nonzero);

    const air_op_t *op = air_op(&packs[0]);
    memset(pixels, 0, (size_t)AIR_SCREEN_W * AIR_SCREEN_H * sizeof(uint16_t));
    if (!air_image_op(&canvas, &packs[0], (uint16_t)op->first_image)) {
        fprintf(stderr, "OP image decode failed\n"); free(pixels); return 1;
    }
    uint32_t op_mid = 0, op_outside = 0;
    for (int y = 0; y < AIR_SCREEN_H; ++y) {
        for (int x = 0; x < AIR_SCREEN_W; ++x) {
            if (!pixels[(size_t)y * AIR_SCREEN_W + x]) continue;
            if (y >= 30 && y < 210) op_mid++; else op_outside++;
        }
    }
    if (op_mid < 10000 || op_outside != 0) {
        fprintf(stderr, "OP centered window bad mid=%u outside=%u\n", (unsigned)op_mid, (unsigned)op_outside);
        free(pixels); return 1;
    }
    printf("OP centered raw window y=30..209: mid_nonzero=%u outside_nonzero=%u\n",
           (unsigned)op_mid, (unsigned)op_outside);
    free(pixels);

    air_engine_start(&eng, &packs[0], r0->entry_node, 0);
    for (int s = 0; s < 5 && !eng.ended && !eng.error; ++s) (void)air_engine_advance(&eng, &packs[0]);
    air_engine_t saved = eng;
    for (int s = 0; s < 10 && !eng.ended && !eng.error; ++s) (void)air_engine_advance(&eng, &packs[0]);
    air_engine_restore(&eng, &saved);
    if (memcmp(&eng, &saved, sizeof(eng)) != 0) {
        fprintf(stderr, "engine restore mismatch\n"); return 1;
    }
    printf("engine restore: PASS\n");

    printf("HAMIDASHI_HOST_VERIFICATION PASS nodes=%u frames=%u choices=%u endings=%u memories=%u chapters=%u gallery=%u/%u\n",
           total_nodes, total_frames, choices_reached, endings_reached, memories_done,
           total_installed_chapters, total_groups, total_items);
    for (int i = 0; i < 5; ++i) free(bufs[i]);
    return 0;
}
