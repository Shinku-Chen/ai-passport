// main/air/air_engine.h -- Kanon graph state machine with path-dependent visual state.
#pragma once
#include "air_pack.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define AIR_ENGINE_MAX_VISIBLE 24u

typedef enum { AIR_STEP_LINE=0, AIR_STEP_OP, AIR_STEP_CHOICE, AIR_STEP_END, AIR_STEP_ERROR } air_step_t;

typedef struct {
    uint16_t node;
    uint16_t frame;
    int16_t flags[AIR_FLAG_MAX];
    uint16_t vis_bg;
    uint16_t vis_sprite;
    uint32_t vis_date_off;
    uint16_t ending;
    uint8_t completed;
    uint8_t ended;
    uint8_t error;
    uint8_t chapter_mode;
} air_engine_t;

typedef struct {
    air_step_t kind;
    uint16_t node;
    uint16_t frame;
    uint16_t vis_bg;
    uint16_t vis_sprite;
    uint32_t vis_date_off;
    uint16_t speaker;
    uint8_t flags;
    uint8_t visible;
    uint16_t visible_index[AIR_ENGINE_MAX_VISIBLE];
    uint16_t ending;
} air_engine_view_t;

void air_engine_start(air_engine_t *engine, const air_pack_t *pack, uint16_t node, const int32_t *progress);
void air_engine_start_ex(air_engine_t *engine, const air_pack_t *pack, uint16_t node, const int32_t *progress, bool chapter_mode);
// start at an arbitrary frame (recall) with an optional chapter init visual delta.
void air_engine_start_full(air_engine_t *engine, const air_pack_t *pack, uint16_t node, uint16_t frame,
                           const int32_t *progress, bool chapter_mode, uint16_t init_delta);
air_step_t air_engine_view(const air_engine_t *engine, const air_pack_t *pack, air_engine_view_t *view);
bool air_engine_advance(air_engine_t *engine, const air_pack_t *pack);
bool air_engine_choose(air_engine_t *engine, const air_pack_t *pack, uint8_t visible_index);
uint32_t air_engine_text(const air_pack_t *pack, const air_engine_t *engine, char *buf, size_t cap);
uint32_t air_engine_speaker(const air_pack_t *pack, const air_engine_t *engine, char *buf, size_t cap);
uint32_t air_engine_date(const air_pack_t *pack, const air_engine_t *engine, char *buf, size_t cap);
const char *air_engine_node_id(const air_pack_t *pack, const air_engine_t *engine);
const char *air_engine_chapter_title(const air_pack_t *pack, const air_engine_t *engine);
const char *air_engine_route_title(const air_pack_t *pack, const air_engine_t *engine);
int32_t air_engine_flag_value(const air_engine_t *engine, uint16_t var);
void air_engine_restore(air_engine_t *engine, const air_engine_t *saved);
bool air_flag_is_global(const air_pack_t *pack, uint16_t var);
const char *air_engine_node_id_at(const air_pack_t *pack, uint16_t node);
