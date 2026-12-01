// main/gal/gal_graph.c —— 剧情图虚拟机。逐条对应上游 src/common/engine.js。
//
// 所有表记录按需从 flash 解码（小端、逐字段 memcpy），不整表进 RAM，也不把
// packed 记录强转成 C 结构体（NODE/OPT 的打包长度与原生布局不同）。
#include "gal_graph.h"

#include <string.h>

#define NODE_END 0xFFFFu
#define NODE_REC 24u
#define EDGE_REC 12u
#define OPT_REC 19u
#define CHAP_REC 12u
#define GALL_REC 8u

static uint16_t rd16(const uint8_t *p) { return (uint16_t)(p[0] | ((uint16_t)p[1] << 8)); }
static uint32_t rd32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) |
           ((uint32_t)p[3] << 24);
}
static int32_t rds32(const uint8_t *p) { return (int32_t)rd32(p); }

bool gal_node_at(const gal_tables_t *t, uint16_t index, gal_node_t *out)
{
    if (!t || !out || !t->node_raw || index >= t->node_count) return false;
    const uint8_t *r = t->node_raw + (size_t)index * NODE_REC;
    out->first_frame = rd32(r);
    out->frame_count = rd16(r + 4);
    out->first_edge = rd16(r + 6);
    out->edge_count = r[8];
    out->opt_count = r[9];
    out->section = r[10];
    out->flags = r[11];
    out->first_opt = rd16(r + 14);
    out->chapter_off = rd32(r + 16);
    out->title_off = rd32(r + 20);
    return true;
}

bool gal_edge_at(const gal_tables_t *t, uint16_t index, gal_edge_t *out)
{
    if (!t || !out || !t->edge_raw || index >= t->edge_count) return false;
    const uint8_t *r = t->edge_raw + (size_t)index * EDGE_REC;
    out->to = rd16(r);
    out->cond_kind = r[2];
    out->cond_flag = r[3];
    out->cond_val = rds32(r + 4);
    out->cond_op = r[8];
    return true;
}

bool gal_opt_at(const gal_tables_t *t, uint16_t index, gal_opt_t *out)
{
    if (!t || !out || !t->opt_raw || index >= t->opt_count) return false;
    const uint8_t *r = t->opt_raw + (size_t)index * OPT_REC;
    out->text_off = rd32(r);
    out->to = rd16(r + 4);
    out->effect_kind = r[6];
    out->effect_flag = r[7];
    out->effect_val = rds32(r + 8);
    out->when_kind = r[12];
    out->when_flag = r[13];
    out->when_op = r[14];
    out->when_val = rds32(r + 15);
    return true;
}

bool gal_chapter_at(const gal_tables_t *t, uint16_t index, gal_chapter_t *out)
{
    if (!t || !out || !t->chap_raw || index >= t->chapter_count) return false;
    const uint8_t *r = t->chap_raw + (size_t)index * CHAP_REC;
    out->node = rd16(r);
    out->section = r[2];
    out->title_off = rd32(r + 4);
    out->chapter_off = rd32(r + 8);
    return true;
}

bool gal_gallery_at(const gal_tables_t *t, uint16_t index, gal_gallery_t *out)
{
    if (!t || !out || !t->gall_raw || index >= t->gallery_count) return false;
    const uint8_t *r = t->gall_raw + (size_t)index * GALL_REC;
    out->bg = rd16(r);
    out->title_off = rd32(r + 4);
    return true;
}

const gal_frame_t *gal_frame_at(const gal_tables_t *t, uint32_t index)
{
    if (!t || !t->frame_raw || index >= t->frame_count) return NULL;
    // 帧记录 8 字节、节起点 4 字节对齐；gal_frame_t 也是 4 字节对齐且同布局。
    return (const gal_frame_t *)(const void *)(t->frame_raw + (size_t)index * 8u);
}

const char *gal_pack_string(const gal_tables_t *t, uint32_t off)
{
    if (!t || off == 0xFFFFFFFFu || off >= t->strings_len) return "";
    return t->strings + off;
}

static bool match_term(uint8_t kind, uint8_t flag, uint8_t op, int32_t rhs,
                       const int32_t *flags)
{
    if (kind == 0) return true;
    const int32_t lhs = (flag < GAL_VM_FLAGS) ? flags[flag] : 0;
    bool r;
    switch (op) {
    case 0: r = (lhs == rhs); break;
    case 1: r = (lhs != rhs); break;
    case 2: r = (lhs >= rhs); break;
    case 3: r = (lhs <= rhs); break;
    case 4: r = (lhs > rhs); break;
    case 5: r = (lhs < rhs); break;
    default: r = false; break;
    }
    return (kind == 2) ? !r : r;
}

static void set_clear(gal_clear_t *clear, uint8_t section)
{
    if (!clear) return;
    switch (section) {
    case GAL_SECTION_MAIN: clear->clear_main = 1; break;
    case GAL_SECTION_TEATIME: clear->clear_teatime = 1; break;
    case GAL_SECTION_EXTRA: clear->clear_extra = 1; break;
    case GAL_SECTION_WIK: clear->clear_wik = 1; break;
    default: break;
    }
}

static void remember(gal_vm_t *vm)
{
    if (vm->history_count >= GAL_VM_HISTORY) {
        memmove(&vm->history[0], &vm->history[1],
                sizeof(vm->history[0]) * (GAL_VM_HISTORY - 1));
        vm->history_count = GAL_VM_HISTORY - 1;
    }
    gal_vm_checkpoint_t *c = &vm->history[vm->history_count++];
    c->node = vm->node;
    c->index = vm->index;
    c->progression = vm->progression;
    memcpy(c->flag, vm->flag, sizeof(c->flag));
}

void gal_vm_checkpoint(const gal_vm_t *vm, gal_vm_checkpoint_t *out)
{
    out->node = vm->node;
    out->index = vm->index;
    out->progression = vm->progression;
    memcpy(out->flag, vm->flag, sizeof(out->flag));
}

void gal_vm_create(gal_vm_t *vm, uint8_t progression)
{
    memset(vm, 0, sizeof(*vm));
    vm->progression = progression;
}

bool gal_vm_restore(gal_vm_t *vm, const gal_vm_checkpoint_t *saved)
{
    memset(vm, 0, sizeof(*vm));
    vm->node = saved->node;
    vm->index = saved->index;
    vm->progression = saved->progression;
    memcpy(vm->flag, saved->flag, sizeof(vm->flag));
    return true;
}

bool gal_vm_locate(const gal_tables_t *t, gal_vm_t *vm, gal_clear_t *clear, gal_loc_t *out)
{
    memset(out, 0, sizeof(*out));
    for (int steps = 0; steps < 64; steps++) {
        if (vm->node == NODE_END) {
            out->kind = GAL_LOC_END;
            return true;
        }
        gal_node_t n;
        if (!gal_node_at(t, vm->node, &n)) return false;
        out->node = vm->node;
        out->section = n.section;
        out->title_off = n.title_off;
        out->chapter_off = n.chapter_off;
        if (n.flags & 1) {
            out->kind = GAL_LOC_OP;
            return true;
        }
        if (vm->index < n.frame_count) {
            const gal_frame_t *frame = gal_frame_at(t, n.first_frame + vm->index);
            if (!frame) return false;
            out->kind = GAL_LOC_FRAME;
            out->index = vm->index;
            out->total = n.frame_count;
            return true;
        }
        if (n.opt_count) {
            out->visible_count = 0;
            for (uint8_t i = 0; i < n.opt_count; i++) {
                gal_opt_t o;
                if (!gal_opt_at(t, (uint16_t)(n.first_opt + i), &o)) return false;
                if (match_term(o.when_kind, o.when_flag, o.when_op, o.when_val, vm->flag)) {
                    if (out->visible_count < GAL_VM_VISIBLE_MAX) {
                        out->visible[out->visible_count] = (uint16_t)(n.first_opt + i);
                    }
                    out->visible_count++;
                }
            }
            if (out->visible_count) {
                if (out->visible_count > GAL_VM_VISIBLE_MAX) return false;
                out->kind = GAL_LOC_CHOICE;
                return true;
            }
        }
        bool found = false;
        gal_edge_t chosen = {0};
        for (uint8_t i = 0; i < n.edge_count; i++) {
            gal_edge_t e;
            if (!gal_edge_at(t, (uint16_t)(n.first_edge + i), &e)) return false;
            if (match_term(e.cond_kind, e.cond_flag, e.cond_op, e.cond_val, vm->flag)) {
                chosen = e;
                found = true;
                break;
            }
        }
        if (!found || chosen.to == NODE_END) {
            if (vm->progression != GAL_PROG_CHAPTER && n.section) {
                set_clear(clear, n.section);
            }
            out->kind = GAL_LOC_END;
            return true;
        }
        vm->node = chosen.to;
        vm->index = 0;
    }
    return false;
}

bool gal_vm_advance(const gal_tables_t *t, gal_vm_t *vm, gal_clear_t *clear, gal_loc_t *out)
{
    gal_loc_t cur;
    if (!gal_vm_locate(t, vm, clear, &cur)) return false;
    if (cur.kind == GAL_LOC_OP) {
        remember(vm);
        gal_node_t n;
        if (!gal_node_at(t, vm->node, &n)) return false;
        gal_edge_t e;
        if (n.edge_count == 0 || !gal_edge_at(t, n.first_edge, &e) || e.to == NODE_END) {
            vm->node = NODE_END;
        } else {
            vm->node = e.to;
        }
        vm->index = 0;
        return gal_vm_locate(t, vm, clear, out);
    }
    if (cur.kind != GAL_LOC_FRAME) {
        *out = cur;
        return true;
    }
    remember(vm);
    vm->index++;
    return gal_vm_locate(t, vm, clear, out);
}

bool gal_vm_choose(const gal_tables_t *t, gal_vm_t *vm, gal_clear_t *clear, uint8_t visible,
                   gal_loc_t *out)
{
    gal_loc_t cur;
    if (!gal_vm_locate(t, vm, clear, &cur)) return false;
    if (cur.kind != GAL_LOC_CHOICE || visible >= cur.visible_count) return false;
    gal_opt_t o;
    if (!gal_opt_at(t, cur.visible[visible], &o)) return false;
    remember(vm);
    if (o.effect_kind == 1 && o.effect_flag < GAL_VM_FLAGS) {
        vm->flag[o.effect_flag] = o.effect_val;
    } else if (o.effect_kind == 2 && o.effect_flag < GAL_VM_FLAGS) {
        vm->flag[o.effect_flag] += o.effect_val;
    }
    vm->node = o.to;
    vm->index = 0;
    return gal_vm_locate(t, vm, clear, out);
}

bool gal_vm_skip_chapter(const gal_tables_t *t, gal_vm_t *vm, gal_clear_t *clear, gal_loc_t *out)
{
    gal_loc_t first;
    if (!gal_vm_locate(t, vm, clear, &first)) return false;
    if (first.kind != GAL_LOC_FRAME) {
        *out = first;
        return true;
    }
    remember(vm);
    for (int steps = 0; steps < 512; steps++) {
        gal_node_t n;
        if (!gal_node_at(t, vm->node, &n)) return false;
        vm->index = n.frame_count;
        gal_loc_t p;
        if (!gal_vm_locate(t, vm, clear, &p)) return false;
        if (p.kind != GAL_LOC_FRAME || p.chapter_off != first.chapter_off) {
            *out = p;
            return true;
        }
    }
    return false;
}

bool gal_vm_previous(const gal_tables_t *t, gal_vm_t *vm, gal_clear_t *clear, gal_loc_t *out)
{
    if (vm->history_count) {
        gal_vm_checkpoint_t s = vm->history[--vm->history_count];
        vm->node = s.node;
        vm->index = s.index;
        vm->progression = s.progression;
        memcpy(vm->flag, s.flag, sizeof(vm->flag));
        return gal_vm_locate(t, vm, clear, out);
    }
    if (vm->index > 0) {
        vm->index--;
    }
    return gal_vm_locate(t, vm, clear, out);
}
