// main/air/air_engine.c —— AIR 节点图解释器。
#include "air_engine.h"

#include <string.h>

static const air_node_t *node_at(const air_pack_t *pack, uint16_t index)
{
    return air_node(pack, index);
}

static int16_t flag_get(const air_engine_t *engine, uint8_t index)
{
    if (index >= AIR_FLAG_MAX) return 0;
    return engine->flags[index];
}

static bool condition_ok(const air_pack_t *pack, const air_engine_t *engine,
                         uint16_t first, uint8_t count, bool negate)
{
    bool ok = true;
    for (uint8_t i = 0; i < count; ++i) {
        const air_cond_t *c = air_cond(pack, (uint16_t)(first + i));
        if (!c) { ok = false; break; }
        const int16_t v = flag_get(engine, c->var);
        const bool eq = v == c->value;
        if ((c->op == AIR_COND_EQ && !eq) || (c->op == AIR_COND_NE && eq)) {
            ok = false;
            break;
        }
    }
    return negate ? !ok : ok;
}

static void apply_set(air_engine_t *engine, const air_pack_t *pack, const air_set_t *set)
{
    if (!set || set->var >= AIR_FLAG_MAX) return;
    int16_t value = set->value;
    if (set->flags & 0x80u) value = flag_get(engine, set->value);
    engine->flags[set->var] = value;
    if (value) {
        const air_flag_t *f = air_flag(pack, set->var);
        if (f && f->flags) engine->clear |= f->flags;
    }
}

static void enter_node(air_engine_t *engine, const air_pack_t *pack, uint16_t index)
{
    const air_node_t *n = node_at(pack, index);
    if (!n) { engine->error = 1; return; }
    engine->node = index;
    engine->frame = 0;
    engine->completed = 0;
    engine->picture = n->frame_count ? air_frame(pack, (uint16_t)(n->frame_first)) != NULL
                                              ? air_frame(pack, (uint16_t)(n->frame_first))->picture : 0
                                    : 0;
    for (uint16_t i = 0; i < n->set_count; ++i) {
        apply_set(engine, pack, air_set(pack, (uint16_t)(n->set_first + i)));
    }
}

static void settle(air_engine_t *engine, const air_pack_t *pack, uint16_t index, int depth);

static void complete_current(air_engine_t *engine, const air_pack_t *pack)
{
    if (engine->completed) return;
    engine->completed = 1;
    const air_node_t *n = node_at(pack, engine->node);
    if (!n) return;
    for (uint16_t i = 0; i < n->complete_count; ++i) {
        apply_set(engine, pack, air_set(pack, (uint16_t)(n->complete_first + i)));
    }
}

static bool follow_next(air_engine_t *engine, const air_pack_t *pack)
{
    const air_node_t *n = node_at(pack, engine->node);
    if (!n) { engine->error = 1; return false; }
    for (uint16_t i = 0; i < n->edge_count; ++i) {
        const air_edge_t *e = air_edge(pack, (uint16_t)(n->edge_first + i));
        if (!e) continue;
        if (!condition_ok(pack, engine, e->cond_first, e->cond_count, e->negate != 0)) continue;
        if (e->to == AIR_NONE16) {
            engine->ended = 1;
            engine->ending = n->ending;
            return true;
        }
        settle(engine, pack, e->to, 0);
        return !engine->error;
    }
    engine->error = 1;
    return false;
}

static void settle(air_engine_t *engine, const air_pack_t *pack, uint16_t index, int depth)
{
    if (depth > 32) { engine->error = 1; return; }
    enter_node(engine, pack, index);
    if (engine->error) return;
    const air_node_t *n = node_at(pack, index);
    if (!n) { engine->error = 1; return; }
    if (n->frame_count > 0 || n->choice_count > 0) return;
    complete_current(engine, pack);
    /* Empty node: follow its first matching next edge. */
    for (uint16_t i = 0; i < n->edge_count; ++i) {
        const air_edge_t *e = air_edge(pack, (uint16_t)(n->edge_first + i));
        if (!e) continue;
        if (!condition_ok(pack, engine, e->cond_first, e->cond_count, e->negate != 0)) continue;
        if (e->to == AIR_NONE16) {
            engine->ended = 1;
            engine->ending = n->ending;
            return;
        }
        settle(engine, pack, e->to, depth + 1);
        return;
    }
    engine->error = 1;
}

void air_engine_start(air_engine_t *engine, const air_pack_t *pack, uint16_t node,
                      uint32_t unlocked)
{
    memset(engine, 0, sizeof(*engine));
    engine->node = node;
    engine->ending = AIR_NONE16;
    for (uint16_t i = 0; i < pack->meta.flag_count; ++i) {
        const air_flag_t *f = air_flag(pack, i);
        if (f && f->flags && (unlocked & f->flags)) engine->flags[i] = 1;
    }
    settle(engine, pack, node, 0);
}

air_step_t air_engine_view(const air_engine_t *engine, const air_pack_t *pack,
                           air_engine_view_t *view)
{
    if (!engine || !pack || !view) return AIR_STEP_ERROR;
    memset(view, 0, sizeof(*view));
    view->node = engine->node;
    if (engine->error) return AIR_STEP_ERROR;
    if (engine->ended) {
        view->kind = AIR_STEP_END;
        view->ending = engine->ending;
        return AIR_STEP_END;
    }
    const air_node_t *n = node_at(pack, engine->node);
    if (!n) return AIR_STEP_ERROR;
    if (engine->frame < n->frame_count) {
        const air_frame_t *f = air_frame(pack, (uint16_t)(n->frame_first + engine->frame));
        if (!f) return AIR_STEP_ERROR;
        view->kind = AIR_STEP_LINE;
        view->frame = engine->frame;
        view->picture = f->picture;
        view->speaker = f->speaker;
        view->date = f->date;
        view->flags = f->flags;
        return AIR_STEP_LINE;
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
    return follow_next(engine, pack);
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
    if (c->effect_var != AIR_NONE8) {
        air_set_t set = { .var = c->effect_var, .value = c->effect_value,
                          .flags = c->effect_flags, .pad = 0 };
        apply_set(engine, pack, &set);
    }
    if (c->to == AIR_NONE16) {
        engine->ended = 1;
        engine->ending = n->ending;
        return true;
    }
    settle(engine, pack, c->to, 0);
    return !engine->error;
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

static uint32_t table_text(const air_pack_t *pack, const uint8_t *table, uint8_t index,
                           char *buf, size_t cap)
{
    if (!table || index == 0) { if (buf && cap) buf[0] = 0; return 0; }
    const uint32_t off = (uint32_t)table[(size_t)(index - 1) * 4] |
                         ((uint32_t)table[(size_t)(index - 1) * 4 + 1] << 8) |
                         ((uint32_t)table[(size_t)(index - 1) * 4 + 2] << 16) |
                         ((uint32_t)table[(size_t)(index - 1) * 4 + 3] << 24);
    return air_text_z(pack, off, buf, cap);
}

uint32_t air_engine_speaker(const air_pack_t *pack, const air_engine_t *engine, char *buf, size_t cap)
{
    if (!engine || !pack) return 0;
    const air_node_t *n = node_at(pack, engine->node);
    if (!n || engine->frame >= n->frame_count) { if (buf && cap) buf[0] = 0; return 0; }
    const air_frame_t *f = air_frame(pack, (uint16_t)(n->frame_first + engine->frame));
    if (!f) return 0;
    return table_text(pack, pack->speakers, f->speaker, buf, cap);
}

uint32_t air_engine_date(const air_pack_t *pack, const air_engine_t *engine, char *buf, size_t cap)
{
    if (!engine || !pack) return 0;
    const air_node_t *n = node_at(pack, engine->node);
    if (!n || engine->frame >= n->frame_count) { if (buf && cap) buf[0] = 0; return 0; }
    const air_frame_t *f = air_frame(pack, (uint16_t)(n->frame_first + engine->frame));
    if (!f) return 0;
    return table_text(pack, pack->dates, f->date, buf, cap);
}

const char *air_engine_node_id(const air_pack_t *pack, const air_engine_t *engine)
{
    static char buf[40];
    if (!engine || !pack) return "";
    const air_node_t *n = node_at(pack, engine->node);
    if (!n) return "";
    air_text_z(pack, n->id_off, buf, sizeof(buf));
    return buf;
}

const char *air_engine_chapter_title(const air_pack_t *pack, const air_engine_t *engine)
{
    static char buf[64];
    if (!engine || !pack) return "";
    const air_node_t *n = node_at(pack, engine->node);
    if (!n) return "";
    const air_chapter_t *c = air_chapter(pack, n->chapter);
    if (!c) return "";
    air_text_z(pack, c->title_off, buf, sizeof(buf));
    return buf;
}

const char *air_engine_route_title(const air_pack_t *pack, const air_engine_t *engine)
{
    static char buf[32];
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