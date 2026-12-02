// Read-only, bounded 9-relief pack access. Binary layout is relief_format.h.
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "relief_format.h"

#define RELIEF_KEY_MAX 128u
#define RELIEF_NODE_NONE 0xffffu
#define RELIEF_TEXT_MAX 2048u
#define RELIEF_TEXT_BLOCK_MAX 8192u
#define RELIEF_CHOICE_MAX 16u

typedef struct {
    uint32_t name, title, chapter;
    uint32_t first_frame, frame_count;
    uint32_t first_effect, effect_count;
    uint32_t first_choice, choice_count;
    uint32_t first_next, next_count;
} relief_node_t;
typedef struct {
    uint16_t key;
    uint8_t op; // RELIEF_COND_* RPN tokens
    int32_t value;
} relief_condition_t;
typedef struct { uint16_t key; uint8_t add; int32_t value; } relief_effect_t;
typedef struct {
    uint16_t to;
    uint32_t label, first_condition, condition_count, first_effect, effect_count;
} relief_edge_t;
typedef struct {
    uint8_t kind; // 0 text, 1 opening movie
    uint32_t visual, speaker;
    uint32_t text_block;
    uint32_t text_offset;
    uint16_t text_length;
} relief_frame_t;
typedef struct { uint32_t title, preview; uint16_t node; } relief_chapter_t;
typedef struct { uint16_t key; uint32_t name, description; } relief_ending_t;

typedef struct {
    const uint8_t *data;
    uint32_t version, size, episode, identity;
    uint32_t unique_layer_count, unique_layers_offset;
    uint32_t node_count, frame_count, condition_count, effect_count;
    uint32_t choice_count, next_count, key_count;
    uint32_t chapter_count, ending_count, gallery_count, gallery_groups, gallery_r18_groups, visual_count;
    uint16_t start, true_clear_key, adult_key;
    uint32_t source_node_count;   // full source graph size, for scope-end targets
    uint16_t hinako_key, ruka_key, momo_key;
    bool filter_choices;
    // Private section offsets. Public for a static, allocation-free handle.
    uint32_t offsets[24], sizes[24], counts[24];
    uint8_t text_cache[RELIEF_TEXT_BLOCK_MAX];
    uint32_t cached_block;
} relief_pack_t;

bool relief_pack_open(relief_pack_t *pack, const uint8_t *data, size_t size);
const char *relief_pack_string(const relief_pack_t *pack, uint32_t offset);
const char *relief_pack_title(const relief_pack_t *pack);
const char *relief_pack_key(const relief_pack_t *pack, uint16_t key);
bool relief_pack_key_persistent(const relief_pack_t *pack, uint16_t key);
int relief_pack_find_key(const relief_pack_t *pack, const char *name);
int relief_pack_find_node(const relief_pack_t *pack, const char *name);
bool relief_pack_node(const relief_pack_t *pack, uint16_t index, relief_node_t *out);
bool relief_pack_frame(const relief_pack_t *pack, uint32_t index, relief_frame_t *out);
// Text points into one bounded cache, invalidated by the next text call.
const char *relief_pack_text(relief_pack_t *pack, const relief_frame_t *frame);
bool relief_pack_condition(const relief_pack_t *pack, uint32_t index, relief_condition_t *out);
bool relief_pack_effect(const relief_pack_t *pack, uint32_t index, relief_effect_t *out);
bool relief_pack_edge(const relief_pack_t *pack, bool choice, uint32_t index, relief_edge_t *out);
bool relief_pack_chapter(const relief_pack_t *pack, uint32_t index, relief_chapter_t *out);
bool relief_pack_ending(const relief_pack_t *pack, uint32_t index, relief_ending_t *out);
bool relief_pack_visual(const relief_pack_t *pack, uint32_t index, relief_visual_record_t *out);
bool relief_pack_layer(const relief_pack_t *pack, uint32_t index, relief_layer_record_t *out);
bool relief_pack_gallery(const relief_pack_t *pack, uint32_t index, relief_gallery_record_t *out);
uint32_t relief_pack_gallery_count(const relief_pack_t *pack);
bool relief_pack_visual_contains(const relief_pack_t *pack, uint32_t visual, uint32_t image);

// Shared serialized inflate workspace, callers must serialize on the UI task.
size_t relief_inflate(void *dst, size_t cap, const uint8_t *src, size_t size);
