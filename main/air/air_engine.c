// main/air/air_engine.c -- Hamidashi node graph interpreter.
#include "air_engine.h"

#include <string.h>

static const air_node_t *node_at(const air_pack_t *pack, uint16_t index)
{
    return air_node(pack, index);
}

int32_t air_engine_flag_value(const air_engine_t *engine, uint16_t var)
{
    if (!engine || var >= AIR_FLAG_MAX) return 0;
    return engine->flags[var];
}

static int32_t flag_get(const air_engine_t *engine, uint16_t index)
{
    return air_engine_flag_value(engine, index);
}

static bool condition_ok(const air_pack_t *pack, const air_engine_t *engine,
                         uint16_t first, uint8_t count, bool negate)
{
    bool ok = true;
    for (uint8_t i = 0; i < count; ++i) {
        const air_cond_t *c = air_cond(pack, (uint16_t)(first + i));
        if (!c) { ok = false; break; }
        const int32_t lhs = flag_get(engine, c->var);
        const int32_t rhs = c->value;
        bool pass = false;
        switch (c->op) {
        case AIR_COND_EQ: pass = lhs == rhs; break;
        case AIR_COND_NE: pass = lhs != rhs; break;
        case AIR_COND_GE: pass = lhs >= rhs; break;
        case AIR_COND_GT: pass = lhs > rhs; break;
        case AIR_COND_LE: pass = lhs <= rhs; break;
        case AIR_COND_LT: pass = lhs < rhs; break;
        default: pass = false; break;
        }
        if (!pass) { ok = false; break; }
    }
    return negate ? !ok : ok;
}

static void apply_set(air_engine_t *engine, const air_pack_t *pack, uint16_t var,
                      uint8_t op, int32_t arg)
{
    (void)pack;
    if (!engine || var >= AIR_FLAG_MAX) return;
    if (op == AIR_SET_ADD) {
        engine->flags[var] = (int32_t)((uint32_t)engine->flags[var] + (uint32_t)arg);
    } else if (op == AIR_SET_COPY) {
        engine->flags[var] = arg >= 0 && arg < (int32_t)AIR_FLAG_MAX ? engine->flags[arg] : 0;
    } else {
        engine->flags[var] = arg;
    }
}

static void apply_set_record(air_engine_t *engine, const air_pack_t *pack, const air_set_t *set)
{
    if (!set) return;
    apply_set(engine, pack, set->var, set->op, (int32_t)set->arg);
}

static void enter_handoff(air_engine_t *engine, uint8_t route)
{
    engine->ended = 1;
    engine->ending = AIR_NONE16;
    engine->handoff_route = route;
}

static void end_story(air_engine_t *engine, uint16_t ending)
{
    engine->ended = 1;
    engine->ending = ending;
    engine->handoff_route = 0;
}

static void enter_node(air_engine_t *engine, const air_pack_t *pack, uint16_t index)
{
    const air_node_t *n = node_at(pack, index);
    if (!n) { engine->error = 1; return; }
    engine->node = index;
    engine->frame = 0;
    engine->completed = 0;
    engine->picture = 0;
    if (n->frame_count) {
        const air_frame_t *f = air_frame(pack, (uint16_t)(n->frame_first));
        if (f) engine->picture = f->picture;
    }
    for (uint16_t i = 0; i < n->set_count; ++i) {
        apply_set_record(engine, pack, air_set(pack, (uint16_t)(n->set_first + i)));
    }
}

static void settle(air_engine_t *engine, const air_pack_t *pack, uint16_t index, int depth);
static bool follow_edge(air_engine_t *engine, const air_pack_t *pack, uint16_t to,
                        uint16_t node_ending, int depth);

static void complete_current(air_engine_t *engine, const air_pack_t *pack)
{
    if (engine->completed) return;
    engine->completed = 1;
    if (engine->chapter_mode) return;
    const air_node_t *n = node_at(pack, engine->node);
    if (!n) return;
    for (uint16_t i = 0; i < n->complete_count; ++i) {
        apply_set_record(engine, pack, air_set(pack, (uint16_t)(n->complete_first + i)));
    }
}

static bool follow_next(air_engine_t *engine, const air_pack_t *pack, int depth)
{
    const air_node_t *n = node_at(pack, engine->node);
    if (!n) { engine->error = 1; return false; }
    for (uint16_t i = 0; i < n->edge_count; ++i) {
        const air_edge_t *e = air_edge(pack, (uint16_t)(n->edge_first + i));
        if (!e) continue;
        if (!condition_ok(pack, engine, e->cond_first, e->cond_count, e->negate != 0)) continue;
        return follow_edge(engine, pack, e->to, n->ending, depth);
    }
    engine->error = 1;
    return false;
}

static bool follow_edge(air_engine_t *engine, const air_pack_t *pack, uint16_t to,
                        uint16_t node_ending, int depth)
{
    if (to == AIR_TARGET_END) {
        end_story(engine, node_ending);
        return true;
    }
    if (to == AIR_TARGET_MISSING) {
        engine->error = 1;
        return false;
    }
    if ((to & 0xFFF0u) == AIR_TARGET_HANDOFF_BASE && (to & 0x0Fu) >= 1 && (to & 0x0Fu) <= 4) {
        enter_handoff(engine, (uint8_t)(to & 0x0Fu));
        return true;
    }
    if (to >= pack->meta.node_count) {
        engine->error = 1;
        return false;
    }
    settle(engine, pack, to, depth + 1);
    return !engine->error;
}

static void settle(air_engine_t *engine, const air_pack_t *pack, uint16_t index, int depth)
{
    if (depth > 64) { engine->error = 1; return; }
    enter_node(engine, pack, index);
    if (engine->error) return;
    const air_node_t *n = node_at(pack, index);
    if (!n) { engine->error = 1; return; }
    if (n->frame_count > 0) return;
    complete_current(engine, pack);
    if (n->choice_count > 0) return;
    (void)follow_next(engine, pack, depth);
}

static void seed_clear_flags(air_engine_t *engine, const air_pack_t *pack, uint32_t clear_mask)
{
    static const char *names[AIR_ROUTE_COUNT] = {
        "normalClear", "hiyClear", "kanClear", "asuClear", "shiClear",
    };
    for (uint8_t i = 0; i < AIR_ROUTE_COUNT; ++i) {
        if (!(clear_mask & (1u << i))) continue;
        const int16_t idx = air_flag_find(pack, names[i]);
        if (idx >= 0 && idx < (int16_t)AIR_FLAG_MAX) engine->flags[idx] = 1;
    }
    const int16_t g_hiy = air_flag_find(pack, "g_hiy");
    const int16_t g_kan = air_flag_find(pack, "g_kan");
    const int16_t g_asu = air_flag_find(pack, "g_asu");
    const int16_t g_shi = air_flag_find(pack, "g_shi");
    if (g_hiy >= 0) engine->flags[g_hiy] = (clear_mask & (1u << AIR_ROUTE_HIY)) ? 1 : 0;
    if (g_kan >= 0) engine->flags[g_kan] = (clear_mask & (1u << AIR_ROUTE_KAN)) ? 1 : 0;
    if (g_asu >= 0) engine->flags[g_asu] = (clear_mask & (1u << AIR_ROUTE_ASU)) ? 1 : 0;
    if (g_shi >= 0) engine->flags[g_shi] = (clear_mask & (1u << AIR_ROUTE_SHI)) ? 1 : 0;
}

void air_engine_start_ex(air_engine_t *engine, const air_pack_t *pack, uint16_t node,
                         uint32_t clear_mask, bool chapter_mode, bool memory_mode)
{
    if (!engine) return;
    memset(engine, 0, sizeof(*engine));
    engine->node = node;
    engine->ending = AIR_NONE16;
    engine->chapter_mode = chapter_mode ? 1 : 0;
    if (!pack) { engine->error = 1; return; }
    seed_clear_flags(engine, pack, clear_mask);
    if (memory_mode) {
        const int16_t scene = air_flag_find(pack, "is_scene");
        if (scene >= 0 && scene < (int16_t)AIR_FLAG_MAX) engine->flags[scene] = 1;
        engine->chapter_mode = 1;
    }
    settle(engine, pack, node, 0);
}

void air_engine_start(air_engine_t *engine, const air_pack_t *pack, uint16_t node,
                      uint32_t clear_mask)
{
    air_engine_start_ex(engine, pack, node, clear_mask, false, false);
}

air_step_t air_engine_view(const air_engine_t *engine, const air_pack_t *pack,
                           air_engine_view_t *view)
{
    if (!engine || !pack || !view) return AIR_STEP_ERROR;
    memset(view, 0, sizeof(*view));
    view->node = engine->node;
    if (engine->error) return AIR_STEP_ERROR;
    if (engine->ended) {
        if (engine->handoff_route) {
            view->kind = AIR_STEP_HANDOFF;
            view->handoff_route = engine->handoff_route;
            return AIR_STEP_HANDOFF;
        }
        view->kind = AIR_STEP_END;
        view->ending = engine->ending;
        return AIR_STEP_END;
    }
    const air_node_t *n = node_at(pack, engine->node);
    if (!n) return AIR_STEP_ERROR;
    if (engine->frame < n->frame_count) {
        const air_frame_t *f = air_frame(pack, (uint16_t)(n->frame_first + engine->frame));
        if (!f) return AIR_STEP_ERROR;
        view->kind = (f->flags & AIR_FRAME_OP) ? AIR_STEP_OP : AIR_STEP_LINE;
        view->frame = engine->frame;
        view->picture = f->picture;
        view->speaker = f->speaker;
        view->flags = f->flags;
        return view->kind;
    }
    if (n->choice_count > 0) {
        view->kind = AIR_STEP_CHOICE;
        for (uint16_t i = 0; i < n->choice_count && view->visible < AIR_ENGINE_MAX_VISIBLE; ++i) {
            const air_choice_t *c = air_choice(pack, (uint16_t)(n->choice_first + i));
            if (!c) continue;
            if (!condition_ok(pack, engine, c->cond_first, c->cond_count, c->negate != 0)) continue;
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
            const air_frame_t *f = air_frame(pack, (uint16_t)(n->frame_first + engine->frame));
            if (f) engine->picture = f->picture;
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
    uint16_t actual = AIR_NONE16;
    uint8_t seen = 0;
    for (uint16_t i = 0; i < n->choice_count; ++i) {
        const air_choice_t *c = air_choice(pack, (uint16_t)(n->choice_first + i));
        if (!c) continue;
        if (!condition_ok(pack, engine, c->cond_first, c->cond_count, c->negate != 0)) continue;
        if (seen == visible_index) { actual = (uint16_t)(n->choice_first + i); break; }
        seen++;
    }
    if (actual == AIR_NONE16) return false;
    const air_choice_t *c = air_choice(pack, actual);
    if (c->effect_var != AIR_NONE16) {
        apply_set(engine, pack, c->effect_var, c->effect_op, (int32_t)c->effect_value);
    }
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
    (void)pack;
    (void)engine;
    if (buf && cap) buf[0] = 0;
    return 0;
}

const char *air_engine_node_id(const air_pack_t *pack, const air_engine_t *engine)
{
    static char buf[48];
    if (!engine || !pack) return "";
    const air_node_t *n = node_at(pack, engine->node);
    if (!n) return "";
    air_text_z(pack, n->id_off, buf, sizeof(buf));
    return buf;
}

const char *air_engine_chapter_title(const air_pack_t *pack, const air_engine_t *engine)
{
    static char buf[96];
    if (!engine || !pack) return "";
    const uint32_t off = air_node_label_off(pack, engine->node);
    air_text_z(pack, off, buf, sizeof(buf));
    return buf;
}

const char *air_engine_route_title(const air_pack_t *pack, const air_engine_t *engine)
{
    static char buf[48];
    if (!engine || !pack) return "";
    const air_node_t *n = node_at(pack, engine->node);
    if (!n) return "";
    const air_route_t *r = air_route(pack, n->route);
    if (!r) return "";
    air_text_z(pack, r->title_off, buf, sizeof(buf));
    return buf;
}

void air_engine_restore(air_engine_t *engine, const air_engine_t *saved)
{
    if (engine && saved) *engine = *saved;
}
