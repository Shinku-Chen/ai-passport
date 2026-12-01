#pragma once

#include "ginka_pack.h"

#include <stdbool.h>
#include <stdint.h>

#define GINKA_HISTORY_MAX 32u

typedef enum {
    GINKA_PROGRESSION_STORY = 0,
    GINKA_PROGRESSION_CHAPTER = 1,
} ginka_progression_t;

typedef struct {
    uint64_t node_hash;
    uint64_t chapter_node_hash;
    uint64_t last_text_node_hash;
    uint32_t frame;
    int32_t flag;
    uint32_t progress;
    uint8_t progression;
    uint32_t chapter_node;
    uint32_t last_text_node;
    uint32_t last_text_frame;
} ginka_checkpoint_t;

typedef struct {
    uint32_t node;
    uint32_t frame;
    int32_t flag;
    uint32_t progress;
    uint8_t progression;
    uint32_t chapter_node;
    uint32_t last_text_node;
    uint32_t last_text_frame;
    ginka_checkpoint_t history[GINKA_HISTORY_MAX];
    uint8_t history_count;
} ginka_state_t;

typedef enum {
    GINKA_LOC_TEXT = 0,
    GINKA_LOC_CHOICE,
    GINKA_LOC_END,
    GINKA_LOC_CHAPTER_END,
    GINKA_LOC_ERROR,
} ginka_location_type_t;

typedef struct {
    ginka_location_type_t type;
    uint32_t node;
    uint32_t frame;
    uint32_t choice_first;
    uint32_t choice_count;
    uint32_t stage_node;
    uint32_t stage_frame;
    const char *error;
} ginka_location_t;

typedef enum {
    GINKA_STORY_OK = 0,
    GINKA_STORY_ERR_ARGUMENT,
    GINKA_STORY_ERR_NODE,
    GINKA_STORY_ERR_FRAME,
    GINKA_STORY_ERR_CHOICE,
    GINKA_STORY_ERR_BRANCH,
    GINKA_STORY_ERR_RESTORE,
    GINKA_STORY_ERR_LOCKED,
    GINKA_STORY_ERR_RANGE,
} ginka_story_result_t;

const char *ginka_story_result_str(ginka_story_result_t result);

void ginka_story_reset(ginka_state_t *state);
ginka_story_result_t ginka_story_start(ginka_state_t *state, const ginka_pack_t *pack,
                                       uint32_t progress, uint8_t entry);
ginka_story_result_t ginka_story_enter_route(ginka_state_t *state, const ginka_pack_t *pack,
                                             uint32_t progress, uint8_t route);
ginka_story_result_t ginka_story_start_chapter(ginka_state_t *state, const ginka_pack_t *pack,
                                               uint32_t progress, uint32_t node_index);
bool ginka_story_route_unlocked(const ginka_pack_t *pack, uint32_t progress, uint8_t route);
uint32_t ginka_story_route_requires(const ginka_pack_t *pack, uint8_t route);
uint32_t ginka_story_route_entry(const ginka_pack_t *pack, uint8_t route);

ginka_story_result_t ginka_story_locate(const ginka_pack_t *pack, ginka_state_t *state,
                                        ginka_location_t *location);
ginka_story_result_t ginka_story_advance(const ginka_pack_t *pack, ginka_state_t *state,
                                         ginka_location_t *location);
ginka_story_result_t ginka_story_choose(const ginka_pack_t *pack, ginka_state_t *state,
                                        uint32_t choice_index, ginka_location_t *location);
ginka_story_result_t ginka_story_previous(const ginka_pack_t *pack, ginka_state_t *state,
                                          ginka_location_t *location);
ginka_story_result_t ginka_story_skip_chapter(const ginka_pack_t *pack, ginka_state_t *state,
                                              ginka_location_t *location);

ginka_story_result_t ginka_story_checkpoint(const ginka_pack_t *pack, const ginka_state_t *state,
                                            ginka_checkpoint_t *checkpoint);
ginka_story_result_t ginka_story_restore(const ginka_pack_t *pack, ginka_state_t *state,
                                         const ginka_checkpoint_t *checkpoint);

bool ginka_story_node_is_terminal(const ginka_pack_t *pack, uint32_t node_index);
const char *ginka_story_node_title(const ginka_pack_t *pack, uint32_t node_index);
