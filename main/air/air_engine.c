// main/air/air_engine.c -- Kanon node graph interpreter with dynamic visual deltas.
#include "air_engine.h"
#include <string.h>

static const air_node_t *node_at(const air_pack_t *pack, uint16_t index) { return air_node(pack, index); }

bool air_flag_is_global(const air_pack_t *pack, uint16_t var)
{
    const air_flag_t *f = air_flag(pack, var);
    return f && (f->flags & AIR_FLAG_GLOBAL);
}

int32_t air_engine_flag_value(const air_engine_t *engine, uint16_t var)
{
    if (!engine || var >= AIR_FLAG_MAX) return 0;
    return engine->flags[var];
}

static bool expr_eval(const air_pack_t *pack, const air_engine_t *engine, uint16_t first, uint8_t count, bool negate)
{
    if (count == 0) return !negate;
    int32_t st[48];
    int sp = 0;
    for (uint8_t i = 0; i < count; ++i) {
        const air_cond_t *t = air_cond(pack, (uint16_t)(first + i));
        if (!t) return false;
        const int32_t arg = t->arg;
        switch (t->op) {
        case AIR_EXPR_PUSH_VAR:
            if (sp >= 48 || arg < 0 || arg >= (int32_t)AIR_FLAG_MAX) return false;
            st[sp++] = engine->flags[arg];
            break;
        case AIR_EXPR_PUSH_NUM:
            if (sp >= 48) return false;
            st[sp++] = arg;
            break;
        case AIR_EXPR_NOT:
            if (sp < 1) return false;
            st[sp - 1] = st[sp - 1] ? 0 : 1;
            break;
        case AIR_EXPR_AND: case AIR_EXPR_OR: {
            if (sp < 2) return false;
            const int32_t b = st[--sp], a = st[--sp];
            st[sp++] = (t->op == AIR_EXPR_AND) ? ((a && b) ? 1 : 0) : ((a || b) ? 1 : 0);
            break;
        }
        default: {
            if (sp < 2) return false;
            const int32_t b = st[--sp], a = st[--sp];
            bool r = false;
            switch (t->op) {
            case AIR_EXPR_EQ: r = a == b; break;
            case AIR_EXPR_NE: r = a != b; break;
            case AIR_EXPR_GE: r = a >= b; break;
            case AIR_EXPR_GT: r = a > b; break;
            case AIR_EXPR_LE: r = a <= b; break;
            case AIR_EXPR_LT: r = a < b; break;
            default: return false;
            }
            st[sp++] = r ? 1 : 0;
            break;
        }
        }
    }
    if (sp != 1) return false;
    const bool res = st[0] != 0;
    return negate ? !res : res;
}

static void apply_set(air_engine_t *engine, const air_pack_t *pack, uint16_t var, uint8_t op, int32_t arg)
{
    if (!engine || var >= AIR_FLAG_MAX) return;
    if (engine->chapter_mode && air_flag_is_global(pack, var)) return;
    int32_t v;
    if (op == AIR_SET_ADD) v = (int32_t)engine->flags[var] + arg;
    else if (op == AIR_SET_COPY) v = (arg >= 0 && arg < (int32_t)AIR_FLAG_MAX) ? engine->flags[arg] : 0;
    else v = arg;
    if (v > 32767) v = 32767;
    if (v < -32768) v = -32768;
    engine->flags[var] = (int16_t)v;
}
static void apply_set_record(air_engine_t *engine, const air_pack_t *pack, const air_set_t *set)
{
    if (!set) return;
    apply_set(engine, pack, set->var, set->op, (int32_t)set->arg);
}

static void apply_visdelta(air_engine_t *engine, const air_pack_t *pack, uint16_t index)
{
    if (!engine || !pack || index == AIR_NONE16) return;
    const air_visdelta_t *d = air_visdelta(pack, index);
    if (!d) return;
    if (d->bg != AIR_NONE16) engine->vis_bg = d->bg;
    if (d->sprite != AIR_NONE16)
        engine->vis_sprite = (d->sprite == AIR_VIS_CLEAR) ? AIR_NONE16 : d->sprite;
    if (d->date_off != AIR_VIS_DATE_KEEP) engine->vis_date_off = d->date_off;
}

static void apply_frame_delta(air_engine_t *engine, const air_pack_t *pack, const air_node_t *n, uint16_t frame)
{
    if (!engine || !pack || !n || frame >= n->frame_count) return;
    const air_frame_t *f = air_frame(pack, (uint16_t)(n->frame_first + frame));
    if (f && f->delta != AIR_NONE16) apply_visdelta(engine, pack, f->delta);
}

static void enter_node(air_engine_t *engine, const air_pack_t *pack, uint16_t index)
{
    const air_node_t *n = node_at(pack, index);
    if (!n) { engine->error = 1; return; }
    engine->node = index; engine->frame = 0; engine->completed = 0;
    for (uint16_t i = 0; i < n->set_count; ++i) apply_set_record(engine, pack, air_set(pack, (uint16_t)(n->set_first + i)));
    if (n->frame_count > 0) apply_frame_delta(engine, pack, n, 0);
}
static void settle(air_engine_t *engine, const air_pack_t *pack, uint16_t index, int depth);
static bool follow_edge(air_engine_t *engine, const air_pack_t *pack, uint16_t to, uint16_t node_ending, int depth);
static void complete_current(air_engine_t *engine, const air_pack_t *pack)
{
    if (engine->completed) return;
    engine->completed = 1;
    if (engine->chapter_mode) return;
    const air_node_t *n = node_at(pack, engine->node);
    if (!n) return;
    for (uint16_t i = 0; i < n->complete_count; ++i) apply_set_record(engine, pack, air_set(pack, (uint16_t)(n->complete_first + i)));
}
static bool follow_next(air_engine_t *engine, const air_pack_t *pack, int depth)
{
    const air_node_t *n = node_at(pack, engine->node);
    if (!n) { engine->error = 1; return false; }
    for (uint16_t i = 0; i < n->edge_count; ++i) {
        const air_edge_t *e = air_edge(pack, (uint16_t)(n->edge_first + i));
        if (!e) continue;
        if (!expr_eval(pack, engine, e->cond_first, e->cond_count, e->negate != 0)) continue;
        if (e->set_var != AIR_NONE16) apply_set(engine, pack, e->set_var, e->set_op, (int32_t)e->set_value);
        if (e->set2_var != AIR_NONE16) apply_set(engine, pack, e->set2_var, e->set2_op, (int32_t)e->set2_value);
        if (n->exit_delta != AIR_NONE16) apply_visdelta(engine, pack, n->exit_delta);
        return follow_edge(engine, pack, e->to, n->ending, depth);
    }
    engine->error = 1; return false;
}
static bool follow_edge(air_engine_t *engine, const air_pack_t *pack, uint16_t to, uint16_t node_ending, int depth)
{
    if (to == AIR_TARGET_END) { engine->ended = 1; engine->ending = node_ending; return true; }
    if (to == AIR_TARGET_MISSING || to >= pack->meta.node_count) { engine->error = 1; return false; }
    settle(engine, pack, to, depth + 1);
    return !engine->error;
}
static void settle(air_engine_t *engine, const air_pack_t *pack, uint16_t index, int depth)
{
    if (depth > 512) { engine->error = 1; return; }
    enter_node(engine, pack, index);
    if (engine->error) return;
    const air_node_t *n = node_at(pack, index);
    if (!n) { engine->error = 1; return; }
    if (n->frame_count > 0) return;
    complete_current(engine, pack);
    if (n->choice_count > 0) return;
    (void)follow_next(engine, pack, depth);
}

void air_engine_start_full(air_engine_t *engine, const air_pack_t *pack, uint16_t node, uint16_t frame,
                           const int32_t *progress, bool chapter_mode, uint16_t init_delta)
{
    if (!engine) return;
    memset(engine, 0, sizeof(*engine));
    engine->node = node; engine->ending = AIR_NONE16; engine->chapter_mode = chapter_mode ? 1 : 0;
    engine->vis_bg = AIR_NONE16; engine->vis_sprite = AIR_NONE16; engine->vis_date_off = AIR_VIS_DATE_KEEP;
    if (!pack) { engine->error = 1; return; }
    for (uint16_t i = 0; i < pack->meta.flag_count && i < AIR_FLAG_MAX; ++i) {
        const air_flag_t *f = air_flag(pack, i);
        if (f && (f->flags & AIR_FLAG_GLOBAL) && progress) {
            int32_t v = progress[i];
            if (v > 32767) v = 32767;
            if (v < -32768) v = -32768;
            engine->flags[i] = (int16_t)v;
        }
    }
    // Upstream engine.flags() derives v_12001/v_12002 from the persistent clear keys.
    const int fi_nayuki = air_flag_find(pack, "nayukiClear");
    const int fi_mai = air_flag_find(pack, "maiClear");
    const int fi_v12001 = air_flag_find(pack, "v_12001");
    const int fi_v12002 = air_flag_find(pack, "v_12002");
    if (fi_nayuki >= 0 && engine->flags[fi_nayuki] && fi_v12001 >= 0) engine->flags[fi_v12001] = 1;
    if (fi_mai >= 0 && engine->flags[fi_mai] && fi_v12002 >= 0) engine->flags[fi_v12002] = 1;
    apply_visdelta(engine, pack, 0);   // default visual state
    if (init_delta != AIR_NONE16) apply_visdelta(engine, pack, init_delta);
    if (frame == 0) {
        settle(engine, pack, node, 0);
        return;
    }
    const air_node_t *n = node_at(pack, node);
    if (!n || frame >= n->frame_count) { engine->error = 1; return; }
    engine->node = node; engine->frame = 0; engine->completed = 0;
    for (uint16_t i = 0; i < n->set_count; ++i) apply_set_record(engine, pack, air_set(pack, (uint16_t)(n->set_first + i)));
    // Apply every delta up to and including the target frame, matching the
    // visual state reached by normal line-by-line playback.
    for (uint16_t i = 0; i <= frame && i < n->frame_count; ++i) apply_frame_delta(engine, pack, n, i);
    engine->frame = frame;
}

void air_engine_start_ex(air_engine_t *engine, const air_pack_t *pack, uint16_t node, const int32_t *progress, bool chapter_mode)
{
    air_engine_start_full(engine, pack, node, 0, progress, chapter_mode, AIR_NONE16);
}
void air_engine_start(air_engine_t *engine, const air_pack_t *pack, uint16_t node, const int32_t *progress)
{
    air_engine_start_ex(engine, pack, node, progress, false);
}

air_step_t air_engine_view(const air_engine_t *engine, const air_pack_t *pack, air_engine_view_t *view)
{
    if (!engine || !pack || !view) return AIR_STEP_ERROR;
    memset(view, 0, sizeof(*view));
    view->node = engine->node;
    view->vis_bg = engine->vis_bg;
    view->vis_sprite = engine->vis_sprite;
    view->vis_date_off = engine->vis_date_off;
    if (engine->error) return AIR_STEP_ERROR;
    if (engine->ended) { view->kind = AIR_STEP_END; view->ending = engine->ending; return AIR_STEP_END; }
    const air_node_t *n = node_at(pack, engine->node);
    if (!n) return AIR_STEP_ERROR;
    if (engine->frame < n->frame_count) {
        const air_frame_t *f = air_frame(pack, (uint16_t)(n->frame_first + engine->frame));
        if (!f) return AIR_STEP_ERROR;
        view->kind = (f->flags & AIR_FRAME_OP) ? AIR_STEP_OP : AIR_STEP_LINE;
        view->frame = engine->frame; view->speaker = f->speaker; view->flags = f->flags;
        return view->kind;
    }
    if (n->choice_count > 0) {
        view->kind = AIR_STEP_CHOICE;
        for (uint16_t i = 0; i < n->choice_count && view->visible < AIR_ENGINE_MAX_VISIBLE; ++i) {
            const air_choice_t *c = air_choice(pack, (uint16_t)(n->choice_first + i));
            if (!c) continue;
            if (!expr_eval(pack, engine, c->cond_first, c->cond_count, c->negate != 0)) continue;
            view->visible_index[view->visible++] = (uint16_t)(n->choice_first + i);
        }
        return AIR_STEP_CHOICE;
    }
    return AIR_STEP_ERROR;
}
bool air_engine_advance(air_engine_t *engine, const air_pack_t *pack)
{
    if (!engine || !pack || engine->ended || engine->error) return false;
    const air_node_t *n = node_at(pack, engine->node);
    if (!n) { engine->error = 1; return false; }
    if (engine->frame < n->frame_count) {
        engine->frame++;
        if (engine->frame < n->frame_count) {
            apply_frame_delta(engine, pack, n, engine->frame);
            return true;
        }
        complete_current(engine, pack);
    }
    if (n->choice_count > 0) return true;
    return follow_next(engine, pack, 0);
}
bool air_engine_choose(air_engine_t *engine, const air_pack_t *pack, uint8_t visible_index)
{
    if (!engine || !pack || engine->ended || engine->error) return false;
    const air_node_t *n = node_at(pack, engine->node);
    if (!n || n->choice_count == 0) return false;
    uint16_t actual = AIR_NONE16; uint8_t seen = 0;
    for (uint16_t i = 0; i < n->choice_count; ++i) {
        const air_choice_t *c = air_choice(pack, (uint16_t)(n->choice_first + i));
        if (!c) continue;
        if (!expr_eval(pack, engine, c->cond_first, c->cond_count, c->negate != 0)) continue;
        if (seen == visible_index) { actual = (uint16_t)(n->choice_first + i); break; }
        seen++;
    }
    if (actual == AIR_NONE16) return false;
    const air_choice_t *c = air_choice(pack, actual);
    if (c->effect_var != AIR_NONE16) apply_set(engine, pack, c->effect_var, c->effect_op, (int32_t)c->effect_value);
    if (c->effect2_var != AIR_NONE16) apply_set(engine, pack, c->effect2_var, c->effect2_op, (int32_t)c->effect2_value);
    if (n->exit_delta != AIR_NONE16) apply_visdelta(engine, pack, n->exit_delta);
    return follow_edge(engine, pack, c->to, n->ending, 0);
}
uint32_t air_engine_text(const air_pack_t *pack, const air_engine_t *engine, char *buf, size_t cap)
{
    if (!engine || !pack) return 0;
    const air_node_t *n = node_at(pack, engine->node);
    if (!n || engine->frame >= n->frame_count) { if (buf && cap) buf[0] = 0; return 0; }
    const air_frame_t *f = air_frame(pack, (uint16_t)(n->frame_first + engine->frame));
    if (!f) { if (buf && cap) buf[0] = 0; return 0; }
    return air_text_copy(pack, n->text_base + f->text_off, f->text_len, buf, cap);
}
uint32_t air_engine_speaker(const air_pack_t *pack, const air_engine_t *engine, char *buf, size_t cap)
{
    if (!engine || !pack) return 0;
    const air_node_t *n = node_at(pack, engine->node);
    if (!n || engine->frame >= n->frame_count) { if (buf && cap) buf[0] = 0; return 0; }
    const air_frame_t *f = air_frame(pack, (uint16_t)(n->frame_first + engine->frame));
    if (!f) { if (buf && cap) buf[0] = 0; return 0; }
    return air_speaker_text(pack, f->speaker, buf, cap);
}
uint32_t air_engine_date(const air_pack_t *pack, const air_engine_t *engine, char *buf, size_t cap)
{
    if (!buf || cap == 0) return 0;
    buf[0] = 0;
    if (!pack || !engine || engine->vis_date_off == AIR_VIS_DATE_KEEP) return 0;
    return air_text_z(pack, engine->vis_date_off, buf, cap);
}
const char *air_engine_node_id_at(const air_pack_t *pack, uint16_t node)
{
    static char buf[48];
    if (!pack) return "";
    const air_node_t *n = node_at(pack, node);
    if (!n) return "";
    air_text_z(pack, n->id_off, buf, sizeof(buf));
    return buf;
}
const char *air_engine_node_id(const air_pack_t *pack, const air_engine_t *engine) { return engine ? air_engine_node_id_at(pack, engine->node) : ""; }
const char *air_engine_chapter_title(const air_pack_t *pack, const air_engine_t *engine)
{
    static char buf[96];
    if (!engine || !pack) return "";
    air_text_z(pack, air_node_label_off(pack, engine->node), buf, sizeof(buf));
    return buf;
}
const char *air_engine_route_title(const air_pack_t *pack, const air_engine_t *engine)
{
    static char buf[48];
    if (!engine || !pack) return "";
    const air_node_t *n = node_at(pack, engine->node); if (!n) return "";
    const air_route_t *r = air_route(pack, n->route); if (!r) return "";
    air_text_z(pack, r->title_off, buf, sizeof(buf));
    return buf;
}
void air_engine_restore(air_engine_t *engine, const air_engine_t *saved) { if (engine && saved) *engine = *saved; }
