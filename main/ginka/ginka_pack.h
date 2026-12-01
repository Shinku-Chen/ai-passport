#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define GINKA_PACK_MAGIC "GINKAPK1"
#define GINKA_PACK_VERSION 1u
#define GINKA_PACK_HEADER_SIZE 256u
#define GINKA_PACK_ID_SIZE 8u
#define GINKA_PACK_NO_INDEX UINT32_MAX
#define GINKA_PACK_NO_ASSET UINT32_MAX

#define GINKA_DESIGN_W 432u
#define GINKA_DESIGN_H 243u
#define GINKA_VIEW_W 320u
#define GINKA_VIEW_H 180u

typedef enum {
    GINKA_ROUTE_START = 0,
    GINKA_ROUTE_NEXT = 1,
    GINKA_ROUTE_BAD = 2,
    GINKA_ROUTE_AFTER = 3,
    GINKA_ROUTE_SYSTEM = 4,
} ginka_route_t;

typedef enum {
    GINKA_NODE_TERMINAL = 1u << 0,
    GINKA_NODE_HAS_TEXT = 1u << 1,
} ginka_node_flags_t;

typedef enum {
    GINKA_FILE_JPEG = 0,
    GINKA_FILE_PNG = 1,
    GINKA_FILE_RAW565 = 2,
    GINKA_FILE_BGRA8888 = 3,
} ginka_file_format_t;

typedef enum {
    GINKA_ASSET_BG = 0,
    GINKA_ASSET_PORTRAIT = 1,
    GINKA_ASSET_UI = 2,
} ginka_asset_kind_t;

typedef enum {
    GINKA_EFFECT_SET = 0,
    GINKA_EFFECT_ADD = 1,
} ginka_effect_kind_t;

typedef enum {
    GINKA_WHEN_ALWAYS = 0,
    GINKA_WHEN_EQ = 1,
    GINKA_WHEN_GE = 2,
    GINKA_WHEN_LT = 3,
} ginka_when_op_t;

typedef enum {
    GINKA_PROGRESS_START = 1u << 0,
    GINKA_PROGRESS_NEXT = 1u << 1,
    GINKA_PROGRESS_AFTER = 1u << 2,
    GINKA_PROGRESS_BAD1 = 1u << 3,
    GINKA_PROGRESS_BAD2 = 1u << 4,
    GINKA_PROGRESS_BAD3 = 1u << 5,
    GINKA_PROGRESS_BAD4 = 1u << 6,
    GINKA_PROGRESS_ALL = 0x7Fu,
} ginka_progress_t;

typedef enum {
    GINKA_PACK_OK = 0,
    GINKA_PACK_ERR_ARGUMENT,
    GINKA_PACK_ERR_TOO_SMALL,
    GINKA_PACK_ERR_MAGIC,
    GINKA_PACK_ERR_VERSION,
    GINKA_PACK_ERR_HEADER,
    GINKA_PACK_ERR_SIZE,
    GINKA_PACK_ERR_CRC,
    GINKA_PACK_ERR_COUNT,
    GINKA_PACK_ERR_OFFSET,
    GINKA_PACK_ERR_NODE,
    GINKA_PACK_ERR_FRAME,
    GINKA_PACK_ERR_ASSET,
    GINKA_PACK_ERR_FILE,
    GINKA_PACK_ERR_CHOICE,
    GINKA_PACK_ERR_NEXT,
    GINKA_PACK_ERR_GALLERY,
    GINKA_PACK_ERR_CHAPTER,
    GINKA_PACK_ERR_STRING,
    GINKA_PACK_ERR_TEXT,
} ginka_pack_result_t;

typedef struct {
    const uint8_t *data;
    size_t size;
    uint32_t total_size;
    uint64_t pack_id;

    uint32_t node_count;
    uint32_t frame_count;
    uint32_t sprite_count;
    uint32_t choice_count;
    uint32_t effect_count;
    uint32_t next_count;
    uint32_t asset_count;
    uint32_t file_count;
    uint32_t gallery_group_count;
    uint32_t gallery_variant_count;
    uint32_t chapter_count;

    uint32_t initial_node;
    uint32_t start_node;
    uint32_t next_node;
    uint32_t after_node;
    uint32_t next_requires;
    uint32_t after_requires;

    uint32_t design_w;
    uint32_t design_h;
    uint32_t view_w;
    uint32_t view_h;
    uint32_t source_flags;

    const uint8_t *nodes;
    const uint8_t *frames;
    const uint8_t *sprites;
    const uint8_t *choices;
    const uint8_t *effects;
    const uint8_t *nexts;
    const uint8_t *assets;
    const uint8_t *files;
    const uint8_t *gallery_groups;
    const uint8_t *gallery_variants;
    const uint8_t *chapters;
    const uint8_t *strings;
    uint32_t strings_size;
    const uint8_t *text;
    uint32_t text_size;
} ginka_pack_t;

typedef struct {
    uint64_t id_hash;
    const char *title;
    const char *source;
    uint16_t route;
    uint16_t flags;
    uint32_t first_frame;
    uint32_t frame_count;
    uint32_t first_choice;
    uint32_t choice_count;
    uint32_t first_next;
    uint32_t next_count;
    uint32_t complete_mask;
    uint32_t chapter_index;
} ginka_node_t;

typedef struct {
    const char *text;
    uint32_t text_len;
    const char *speaker;
    uint16_t speaker_len;
    uint32_t bg_asset;
    uint32_t sprite_first;
    uint16_t sprite_count;
    uint16_t flags;
} ginka_frame_t;

typedef struct {
    uint32_t asset;
    int16_t x;
    int16_t y;
    uint8_t opacity;
} ginka_sprite_t;

typedef struct {
    uint64_t id_hash;
    uint32_t file_index;
    uint16_t design_w;
    uint16_t design_h;
    uint32_t patch_file;
    uint16_t patch_x;
    uint16_t patch_y;
    uint16_t patch_w;
    uint16_t patch_h;
    uint16_t atlas_w;
    uint16_t atlas_h;
    uint16_t atlas_left;
    uint16_t atlas_top;
    uint8_t kind;
} ginka_asset_t;

typedef struct {
    const uint8_t *data;
    uint32_t size;
    uint32_t crc32;
    uint16_t width;
    uint16_t height;
    uint8_t format;
    uint8_t flags;
} ginka_file_t;

typedef struct {
    const char *text;
    uint32_t text_len;
    uint32_t target_node;
    uint32_t first_effect;
    uint32_t effect_count;
    uint32_t next_count;
} ginka_choice_t;

typedef struct {
    uint8_t kind;
    int32_t value;
} ginka_effect_t;

typedef struct {
    uint32_t target_node;
    uint8_t op;
    int32_t rhs;
} ginka_next_t;

typedef struct {
    const char *name;
    uint32_t first_variant;
    uint32_t variant_count;
} ginka_gallery_group_t;

typedef struct {
    uint32_t asset;
    const char *label;
    const char *flag;
} ginka_gallery_variant_t;

typedef struct {
    uint64_t node_hash;
    const char *title;
    const char *script;
    uint8_t route;
} ginka_chapter_t;

uint16_t ginka_read_u16(const uint8_t *p);
uint32_t ginka_read_u32(const uint8_t *p);
uint64_t ginka_read_u64(const uint8_t *p);
uint64_t ginka_hash_id(const char *id);
uint32_t ginka_crc32(const uint8_t *data, size_t size);

const char *ginka_pack_result_str(ginka_pack_result_t result);
ginka_pack_result_t ginka_pack_open(ginka_pack_t *pack, const uint8_t *data, size_t size);
bool ginka_pack_get_node(const ginka_pack_t *pack, uint32_t index, ginka_node_t *out);
bool ginka_pack_get_frame(const ginka_pack_t *pack, uint32_t index, ginka_frame_t *out);
bool ginka_pack_get_sprite(const ginka_pack_t *pack, uint32_t index, ginka_sprite_t *out);
bool ginka_pack_get_asset(const ginka_pack_t *pack, uint32_t index, ginka_asset_t *out);
bool ginka_pack_get_file(const ginka_pack_t *pack, uint32_t index, ginka_file_t *out);
bool ginka_pack_get_choice(const ginka_pack_t *pack, uint32_t index, ginka_choice_t *out);
bool ginka_pack_get_effect(const ginka_pack_t *pack, uint32_t index, ginka_effect_t *out);
bool ginka_pack_get_next(const ginka_pack_t *pack, uint32_t index, ginka_next_t *out);
bool ginka_pack_get_gallery_group(const ginka_pack_t *pack, uint32_t index, ginka_gallery_group_t *out);
bool ginka_pack_get_gallery_variant(const ginka_pack_t *pack, uint32_t index, ginka_gallery_variant_t *out);
bool ginka_pack_get_chapter(const ginka_pack_t *pack, uint32_t index, ginka_chapter_t *out);

int32_t ginka_pack_find_node(const ginka_pack_t *pack, uint64_t id_hash);
int32_t ginka_pack_find_asset(const ginka_pack_t *pack, uint64_t id_hash);
int32_t ginka_pack_find_chapter_by_node(const ginka_pack_t *pack, uint64_t node_hash);
