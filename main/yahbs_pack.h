// main/yahbs_pack.h —— 只读资源包：所有偏移/计数在装载时一次校验，运行期按需取用。
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define YAHBS_SCREEN_W 320
#define YAHBS_SCREEN_H 240
#define YAHBS_STAGE_W 320
#define YAHBS_STAGE_H 180
#define YAHBS_PANEL_Y 180
#define YAHBS_PANEL_H 60
#define YAHBS_STRIP_H 20
#define YAHBS_FIG_W 120
#define YAHBS_FIG_H 180

enum {
    YAHBS_OP_END = 0,
    YAHBS_OP_SAY,
    YAHBS_OP_BG,
    YAHBS_OP_FIG,
    YAHBS_OP_BGM,
    YAHBS_OP_SE,
    YAHBS_OP_STOPSE,
    YAHBS_OP_INTRO,
    YAHBS_OP_CHOOSE,
    YAHBS_OP_SETVAR,
    YAHBS_OP_JUMP,
    YAHBS_OP_SCENE,
    YAHBS_OP_UNLOCK,
    YAHBS_OP_PIXI,
};

enum {
    YAHBS_F_NEXT = 1u << 0,
    YAHBS_F_HOLD = 1u << 1,
    YAHBS_F_USERFWD = 1u << 2,
    YAHBS_F_COND = 1u << 3,
    YAHBS_F_LOOP = 1u << 5,
};

enum {
    YAHBS_KIND_BG = 1,
    YAHBS_KIND_FIGURE = 2,
    YAHBS_KIND_BGM = 3,
    YAHBS_KIND_SE = 4,
    YAHBS_KIND_CG = 5,
    YAHBS_KIND_TITLE = 6,
    YAHBS_KIND_LOGO = 7,
    YAHBS_KIND_THUMB = 8,
};

enum { YAHBS_CHOICE_GATE = 1u << 0, YAHBS_CHOICE_SCENE = 1u << 1 };

typedef struct {
    uint32_t name_off;
    uint32_t first;
    uint32_t count;
    uint32_t label_first;
} yahbs_scene_t;

typedef struct {
    uint32_t name_off;
    uint32_t scene;
    uint32_t pc;
} yahbs_label_t;

typedef struct {
    uint32_t text_off;
    uint32_t scene;
    uint32_t pc;
    uint32_t flags;
} yahbs_choice_t;

typedef struct {
    uint32_t name_off;
    uint32_t data_off;   // relative to media section
    uint32_t data_len;
    uint32_t crc;
    uint16_t w, h;
    uint16_t src_w, src_h;
    uint16_t anchor_x, anchor_y;
    uint16_t strip_h, strip_count;
    uint32_t samples;
    uint16_t pre_skip;
    uint8_t kind, flags;
    uint16_t rate, bitrate;
} yahbs_asset_t;

typedef struct {
    uint32_t asset;
    uint32_t name_off;
    uint32_t series_off;
} yahbs_cg_t;

typedef struct {
    uint8_t op;
    uint8_t flags;
    uint16_t line;
    uint32_t a, b, c, d;
} yahbs_instr_t;

typedef struct {
    bool loaded;
    const uint8_t *base;
    uint32_t size;
    uint32_t build_id;
    uint8_t digest[16];
    const uint8_t *strings;
    uint32_t strings_size;
    const uint8_t *instrs;
    uint32_t instr_count;
    const uint8_t *scenes;
    uint32_t scene_count;
    const uint8_t *labels;
    uint32_t label_count;
    const uint8_t *choices;
    uint32_t choice_count;
    const uint8_t *assets;
    uint32_t asset_count;
    const uint8_t *media;
    uint32_t media_size;
    const uint8_t *cgs;
    uint32_t cg_count;
    const uint8_t *vars;
    uint32_t var_count;
    const uint8_t *meta;
    uint32_t meta_count;
} yahbs_pack_t;

bool yahbs_pack_load(const uint8_t *base, uint32_t size, char *err, size_t errlen);
bool yahbs_utf8_valid(const char *s, size_t len);
// Standard CRC-32 (IEEE), identical on host and device; no ROM CRC ambiguity.
uint32_t yahbs_crc32(uint32_t crc, const void *buf, size_t len);
bool yahbs_pack_ready(void);
uint32_t yahbs_pack_build_id(void);
const uint8_t *yahbs_pack_digest(void);
uint32_t yahbs_pack_var_count(void);
uint32_t yahbs_pack_scene_count(void);
uint32_t yahbs_pack_asset_count(void);
uint32_t yahbs_pack_instr_count(void);
uint32_t yahbs_pack_cg_count(void);

const char *yahbs_pack_str(uint32_t off, uint32_t *len);
bool yahbs_pack_text(uint32_t off, uint32_t len, char *dst, size_t cap);
bool yahbs_pack_scene(uint32_t id, yahbs_scene_t *out);
bool yahbs_pack_label(uint32_t id, yahbs_label_t *out);
bool yahbs_pack_choice(uint32_t id, yahbs_choice_t *out);
bool yahbs_pack_asset(uint32_t id, yahbs_asset_t *out);
bool yahbs_pack_cg(uint32_t id, yahbs_cg_t *out);
bool yahbs_pack_var(uint32_t id, const char **name);
bool yahbs_pack_meta(uint32_t id, const char **value);
bool yahbs_pack_instr(uint32_t scene, uint32_t pc, yahbs_instr_t *out);
const uint8_t *yahbs_pack_media(const yahbs_asset_t *asset);
bool yahbs_pack_find_asset(const char *name, uint32_t *id);
