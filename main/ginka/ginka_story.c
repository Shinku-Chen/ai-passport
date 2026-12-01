#include "ginka_story.h"

#include <string.h>

static bool when_matches(const ginka_next_t *next, int32_t flag)
{
    switch (next->op) {
    case GINKA_WHEN_ALWAYS: return true;
    case GINKA_WHEN_EQ: return flag == next->rhs;
    case GINKA_WHEN_GE: return flag >= next->rhs;
    case GINKA_WHEN_LT: return flag < next->rhs;
    default: return false;
    }
}

static void apply_effects(const ginka_pack_t *pack, ginka_state_t *state, uint32_t first, uint32_t count)
{
    for (uint32_t i = 0; i < count; ++i) {
        ginka_effect_t effect;
        if (!ginka_pack_get_effect(pack, first + i, &effect)) continue;
        if (effect.kind == GINKA_EFFECT_SET) state->flag = effect.value;
        else if (effect.kind == GINKA_EFFECT_ADD) state->flag += effect.value;
    }
}

static void push_history(ginka_state_t *state, const ginka_pack_t *pack)
{
    if (state->history_count >= GINKA_HISTORY_MAX) {
        memmove(&state->history[0], &state->history[1], sizeof(state->history[0]) * (GINKA_HISTORY_MAX - 1u));
        state->history_count = GINKA_HISTORY_MAX - 1u;
    }
    ginka_checkpoint_t *cp = &state->history[state->history_count];
    memset(cp, 0, sizeof(*cp));
    ginka_node_t node;
    if (ginka_pack_get_node(pack, state->node, &node)) cp->node_hash = node.id_hash;
    if (ginka_pack_get_node(pack, state->chapter_node, &node)) cp->chapter_node_hash = node.id_hash;
    if (ginka_pack_get_node(pack, state->last_text_node, &node)) cp->last_text_node_hash = node.id_hash;
    cp->frame = state->frame;
    cp->flag = state->flag;
    cp->progress = state->progress & GINKA_PROGRESS_ALL;
    cp->progression = state->progression;
    cp->chapter_node = state->chapter_node;
    cp->last_text_node = state->last_text_node;
    cp->last_text_frame = state->last_text_frame;
    state->history_count++;
}

void ginka_story_reset(ginka_state_t *state)
{
    if (!state) return;
    memset(state, 0, sizeof(*state));
}

const char *ginka_story_result_str(ginka_story_result_t result)
{
    switch (result) {
    case GINKA_STORY_OK: return "ok";
    case GINKA_STORY_ERR_ARGUMENT: return "argument";
    case GINKA_STORY_ERR_NODE: return "node";
    case GINKA_STORY_ERR_FRAME: return "frame";
    case GINKA_STORY_ERR_CHOICE: return "choice";
    case GINKA_STORY_ERR_BRANCH: return "branch";
    case GINKA_STORY_ERR_RESTORE: return "restore";
    case GINKA_STORY_ERR_LOCKED: return "locked";
    case GINKA_STORY_ERR_RANGE: return "range";
    default: return "story error";
    }
}

uint32_t ginka_story_route_requires(const ginka_pack_t *pack, uint8_t route)
{
    if (!pack) return 0;
    if (route == GINKA_ROUTE_NEXT) return pack->next_requires;
    if (route == GINKA_ROUTE_AFTER) return pack->after_requires;
    return 0;
}

uint32_t ginka_story_route_entry(const ginka_pack_t *pack, uint8_t route)
{
    if (!pack) return GINKA_PACK_NO_INDEX;
    if (route == GINKA_ROUTE_NEXT) return pack->next_node;
    if (route == GINKA_ROUTE_AFTER) return pack->after_node;
    if (route == GINKA_ROUTE_START) return pack->start_node;
    return GINKA_PACK_NO_INDEX;
}

bool ginka_story_route_unlocked(const ginka_pack_t *pack, uint32_t progress, uint8_t route)
{
    uint32_t needs = ginka_story_route_requires(pack, route);
    return (progress & needs) == needs;
}

ginka_story_result_t ginka_story_enter_route(ginka_state_t *state, const ginka_pack_t *pack,
                                             uint32_t progress, uint8_t route)
{
    if (!state || !pack) return GINKA_STORY_ERR_ARGUMENT;
    if (!ginka_story_route_unlocked(pack, progress, route)) return GINKA_STORY_ERR_LOCKED;
    uint32_t entry = ginka_story_route_entry(pack, route);
    if (entry == GINKA_PACK_NO_INDEX || entry >= pack->node_count) return GINKA_STORY_ERR_NODE;
    ginka_story_reset(state);
    state->node = entry;
    state->chapter_node = entry;
    state->last_text_node = entry;
    state->progress = progress & GINKA_PROGRESS_ALL;
    state->progression = GINKA_PROGRESSION_STORY;
    return GINKA_STORY_OK;
}

ginka_story_result_t ginka_story_start(ginka_state_t *state, const ginka_pack_t *pack,
                                       uint32_t progress, uint8_t entry)
{
    return ginka_story_enter_route(state, pack, progress, entry);
}

ginka_story_result_t ginka_story_start_chapter(ginka_state_t *state, const ginka_pack_t *pack,
                                               uint32_t progress, uint32_t node_index)
{
    if (!state || !pack) return GINKA_STORY_ERR_ARGUMENT;
    if (node_index >= pack->node_count) return GINKA_STORY_ERR_NODE;
    ginka_story_reset(state);
    state->node = node_index;
    state->chapter_node = node_index;
    state->last_text_node = node_index;
    state->progress = progress & GINKA_PROGRESS_ALL;
    state->progression = GINKA_PROGRESSION_CHAPTER;
    return GINKA_STORY_OK;
}

ginka_story_result_t ginka_story_locate(const ginka_pack_t *pack, ginka_state_t *state,
                                        ginka_location_t *location)
{
    if (!pack || !state || !location) return GINKA_STORY_ERR_ARGUMENT;
    memset(location, 0, sizeof(*location));
    location->stage_node = state->last_text_node;
    location->stage_frame = state->last_text_frame;
    uint32_t steps = 0;
    for (;;) {
        if (++steps > 4096u) {
            location->type = GINKA_LOC_ERROR;
            location->error = "剧情连接超出范围";
            return GINKA_STORY_ERR_RANGE;
        }
        if (state->node >= pack->node_count) {
            location->type = GINKA_LOC_ERROR;
            location->error = "剧情节点不存在";
            return GINKA_STORY_ERR_NODE;
        }
        ginka_node_t node;
        if (!ginka_pack_get_node(pack, state->node, &node)) {
            location->type = GINKA_LOC_ERROR;
            location->error = "剧情节点损坏";
            return GINKA_STORY_ERR_NODE;
        }
        if (node.flags & GINKA_NODE_TERMINAL) {
            location->type = GINKA_LOC_END;
            location->node = state->node;
            location->stage_node = state->last_text_node;
            location->stage_frame = state->last_text_frame;
            return GINKA_STORY_OK;
        }
        if (state->frame < node.frame_count) {
            location->type = GINKA_LOC_TEXT;
            location->node = state->node;
            location->frame = state->frame;
            location->stage_node = state->node;
            location->stage_frame = state->frame;
            state->last_text_node = state->node;
            state->last_text_frame = state->frame;
            return GINKA_STORY_OK;
        }
        if (state->frame > node.frame_count) {
            location->type = GINKA_LOC_ERROR;
            location->error = "剧情下标错误";
            return GINKA_STORY_ERR_FRAME;
        }

        if (state->progression != GINKA_PROGRESSION_CHAPTER) {
            state->progress |= node.complete_mask;
            state->progress &= GINKA_PROGRESS_ALL;
        }

        if (node.choice_count > 0u) {
            location->type = GINKA_LOC_CHOICE;
            location->node = state->node;
            location->choice_first = node.first_choice;
            location->choice_count = node.choice_count;
            location->stage_node = state->last_text_node;
            location->stage_frame = state->last_text_frame;
            return GINKA_STORY_OK;
        }

        bool moved = false;
        for (uint32_t i = 0; i < node.next_count; ++i) {
            ginka_next_t next;
            if (!ginka_pack_get_next(pack, node.first_next + i, &next)) continue;
            if (!when_matches(&next, state->flag)) continue;
            if (next.target_node >= pack->node_count) {
                location->type = GINKA_LOC_ERROR;
                location->error = "剧情跳转目标不存在";
                return GINKA_STORY_ERR_BRANCH;
            }
            if (state->progression == GINKA_PROGRESSION_CHAPTER) {
                ginka_node_t chapter_node, target_node;
                if (!ginka_pack_get_node(pack, state->chapter_node, &chapter_node) ||
                    !ginka_pack_get_node(pack, next.target_node, &target_node)) {
                    location->type = GINKA_LOC_ERROR;
                    location->error = "章节节点损坏";
                    return GINKA_STORY_ERR_NODE;
                }
                if (chapter_node.chapter_index == GINKA_PACK_NO_INDEX ||
                    target_node.chapter_index != chapter_node.chapter_index) {
                    location->type = GINKA_LOC_CHAPTER_END;
                    location->node = state->node;
                    location->stage_node = state->last_text_node;
                    location->stage_frame = state->last_text_frame;
                    return GINKA_STORY_OK;
                }
            }
            state->node = next.target_node;
            state->frame = 0;
            moved = true;
            break;
        }
        if (!moved) {
            location->type = GINKA_LOC_ERROR;
            location->error = "剧情意外中断";
            return GINKA_STORY_ERR_BRANCH;
        }
    }
}

ginka_story_result_t ginka_story_advance(const ginka_pack_t *pack, ginka_state_t *state,
                                         ginka_location_t *location)
{
    if (!pack || !state || !location) return GINKA_STORY_ERR_ARGUMENT;
    ginka_story_result_t result = ginka_story_locate(pack, state, location);
    if (result != GINKA_STORY_OK || location->type != GINKA_LOC_TEXT) return result;
    push_history(state, pack);
    state->frame++;
    return ginka_story_locate(pack, state, location);
}

ginka_story_result_t ginka_story_choose(const ginka_pack_t *pack, ginka_state_t *state,
                                        uint32_t choice_index, ginka_location_t *location)
{
    if (!pack || !state || !location) return GINKA_STORY_ERR_ARGUMENT;
    ginka_story_result_t result = ginka_story_locate(pack, state, location);
    if (result != GINKA_STORY_OK || location->type != GINKA_LOC_CHOICE) return GINKA_STORY_ERR_CHOICE;
    if (choice_index >= location->choice_count) return GINKA_STORY_ERR_CHOICE;
    ginka_choice_t choice;
    if (!ginka_pack_get_choice(pack, location->choice_first + choice_index, &choice)) return GINKA_STORY_ERR_CHOICE;
    if (choice.target_node >= pack->node_count) return GINKA_STORY_ERR_BRANCH;
    push_history(state, pack);
    apply_effects(pack, state, choice.first_effect, choice.effect_count);
    state->node = choice.target_node;
    state->frame = 0;
    return ginka_story_locate(pack, state, location);
}

ginka_story_result_t ginka_story_previous(const ginka_pack_t *pack, ginka_state_t *state,
                                          ginka_location_t *location)
{
    if (!pack || !state || !location) return GINKA_STORY_ERR_ARGUMENT;
    if (state->history_count == 0u) return ginka_story_locate(pack, state, location);
    ginka_checkpoint_t cp = state->history[--state->history_count];
    ginka_state_t saved = *state;
    ginka_story_result_t result = ginka_story_restore(pack, state, &cp);
    if (result != GINKA_STORY_OK) {
        *state = saved;
        return result;
    }
    return ginka_story_locate(pack, state, location);
}

ginka_story_result_t ginka_story_skip_chapter(const ginka_pack_t *pack, ginka_state_t *state,
                                              ginka_location_t *location)
{
    if (!pack || !state || !location) return GINKA_STORY_ERR_ARGUMENT;
    ginka_story_result_t result = ginka_story_locate(pack, state, location);
    if (result != GINKA_STORY_OK || location->type != GINKA_LOC_TEXT) return result;
    ginka_node_t start_node;
    if (!ginka_pack_get_node(pack, state->node, &start_node)) return GINKA_STORY_ERR_NODE;
    push_history(state, pack);
    for (uint32_t steps = 0; steps < 4096u; ++steps) {
        ginka_node_t current;
        if (!ginka_pack_get_node(pack, state->node, &current)) return GINKA_STORY_ERR_NODE;
        state->frame = current.frame_count;
        result = ginka_story_locate(pack, state, location);
        if (result != GINKA_STORY_OK) return result;
        if (location->type != GINKA_LOC_TEXT) return GINKA_STORY_OK;
        ginka_node_t now;
        if (!ginka_pack_get_node(pack, state->node, &now)) return GINKA_STORY_ERR_NODE;
        if (now.chapter_index != start_node.chapter_index) return GINKA_STORY_OK;
    }
    return GINKA_STORY_ERR_RANGE;
}

ginka_story_result_t ginka_story_checkpoint(const ginka_pack_t *pack, const ginka_state_t *state,
                                            ginka_checkpoint_t *checkpoint)
{
    if (!pack || !state || !checkpoint) return GINKA_STORY_ERR_ARGUMENT;
    if (state->node >= pack->node_count) return GINKA_STORY_ERR_NODE;
    ginka_node_t node, chapter, last;
    if (!ginka_pack_get_node(pack, state->node, &node)) return GINKA_STORY_ERR_NODE;
    if (!ginka_pack_get_node(pack, state->chapter_node, &chapter)) return GINKA_STORY_ERR_NODE;
    if (!ginka_pack_get_node(pack, state->last_text_node, &last)) return GINKA_STORY_ERR_NODE;
    if (state->frame > node.frame_count || state->last_text_frame > last.frame_count) return GINKA_STORY_ERR_FRAME;
    if (state->progression > GINKA_PROGRESSION_CHAPTER) return GINKA_STORY_ERR_RESTORE;
    memset(checkpoint, 0, sizeof(*checkpoint));
    checkpoint->node_hash = node.id_hash;
    checkpoint->chapter_node_hash = chapter.id_hash;
    checkpoint->last_text_node_hash = last.id_hash;
    checkpoint->frame = state->frame;
    checkpoint->flag = state->flag;
    checkpoint->progress = state->progress & GINKA_PROGRESS_ALL;
    checkpoint->progression = state->progression;
    checkpoint->chapter_node = state->chapter_node;
    checkpoint->last_text_node = state->last_text_node;
    checkpoint->last_text_frame = state->last_text_frame;
    return GINKA_STORY_OK;
}

ginka_story_result_t ginka_story_restore(const ginka_pack_t *pack, ginka_state_t *state,
                                         const ginka_checkpoint_t *checkpoint)
{
    if (!pack || !state || !checkpoint) return GINKA_STORY_ERR_ARGUMENT;
    int32_t node_index = ginka_pack_find_node(pack, checkpoint->node_hash);
    int32_t chapter_index = ginka_pack_find_node(pack, checkpoint->chapter_node_hash);
    int32_t last_index = ginka_pack_find_node(pack, checkpoint->last_text_node_hash);
    if (node_index < 0 || chapter_index < 0 || last_index < 0) return GINKA_STORY_ERR_RESTORE;
    ginka_node_t node, last;
    if (!ginka_pack_get_node(pack, (uint32_t)node_index, &node) ||
        !ginka_pack_get_node(pack, (uint32_t)last_index, &last)) return GINKA_STORY_ERR_NODE;
    if (checkpoint->frame > node.frame_count || checkpoint->last_text_frame > last.frame_count) return GINKA_STORY_ERR_FRAME;
    if (checkpoint->progression > GINKA_PROGRESSION_CHAPTER) return GINKA_STORY_ERR_RESTORE;
    if (checkpoint->progress & ~GINKA_PROGRESS_ALL) return GINKA_STORY_ERR_RESTORE;
    memset(state, 0, sizeof(*state));
    state->node = (uint32_t)node_index;
    state->frame = checkpoint->frame;
    state->flag = checkpoint->flag;
    state->progress = checkpoint->progress;
    state->progression = checkpoint->progression;
    state->chapter_node = (uint32_t)chapter_index;
    state->last_text_node = (uint32_t)last_index;
    state->last_text_frame = checkpoint->last_text_frame;
    state->history_count = 0;
    return GINKA_STORY_OK;
}

bool ginka_story_node_is_terminal(const ginka_pack_t *pack, uint32_t node_index)
{
    ginka_node_t node;
    return ginka_pack_get_node(pack, node_index, &node) && (node.flags & GINKA_NODE_TERMINAL);
}

const char *ginka_story_node_title(const ginka_pack_t *pack, uint32_t node_index)
{
    ginka_node_t node;
    if (!ginka_pack_get_node(pack, node_index, &node)) return "";
    return node.title;
}
