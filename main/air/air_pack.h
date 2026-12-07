// main/air/air_pack.h —— 《AIR》资源包的只读解析层。
//
// 包由 tools/air_pack.py 从 xuanyide01/air-rw5 快照生成，整包嵌入应用 Flash。
// 运行时直接按偏移读取，不解析 JSON、不做文件系统访问、不把整包放进 RAM。
// 本层只做字节到结构的纯映射，可在宿主机测试。
//
// 全部小端；结构按 1 字节对齐。
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define AIR_PACK_MAGIC "AIRPK01\0"
#define AIR_PACK_MAGIC_LEN 8u
#define AIR_PACK_VERSION 1u
#define AIR_PACK_HEADER_SIZE 20u
#define AIR_PACK_SECTION_SIZE 16u

#define AIR_NONE16 0xFFFFu
#define AIR_NONE8 0xFFu
#define AIR_MAX_SPRITES 2u
#define AIR_PICTURE_BYTES 28u
#define AIR_FRAME_BYTES 10u
#define AIR_NODE_BYTES 34u
#define AIR_EDGE_BYTES 8u
#define AIR_COND_BYTES 4u
#define AIR_CHOICE_BYTES 16u
#define AIR_IMAGE_BYTES 24u
#define AIR_FLAG_BYTES 8u
#define AIR_CHAPTER_BYTES 8u
#define AIR_ROUTE_BYTES 8u
#define AIR_ENDING_BYTES 12u
#define AIR_GALLERY_GROUP_BYTES 8u
#define AIR_GALLERY_ITEM_BYTES 4u
#define AIR_AUDIO_BYTES 12u

enum {
    AIR_SEC_META = 0,
    AIR_SEC_CHARTAB = 1,
    AIR_SEC_TEXT = 2,
    AIR_SEC_NODE = 3,
    AIR_SEC_FRAME = 4,
    AIR_SEC_PICTURE = 5,
    AIR_SEC_EDGE = 6,
    AIR_SEC_COND = 7,
    AIR_SEC_CHOICE = 8,
    AIR_SEC_SET = 9,
    AIR_SEC_FLAG = 10,
    AIR_SEC_CHAPTER = 11,
    AIR_SEC_ROUTE = 12,
    AIR_SEC_ENDING = 13,
    AIR_SEC_GALLERY_GROUP = 14,
    AIR_SEC_GALLERY_ITEM = 15,
    AIR_SEC_SPEAKER = 16,
    AIR_SEC_DATE = 17,
    AIR_SEC_IMAGE = 18,
    AIR_SEC_BLOB = 19,
    AIR_SEC_AUDIO = 20,
    AIR_SEC_UI = 21,
    AIR_SEC_OP = 22,
    AIR_SEC_OPCUE = 23,
    AIR_SEC_COUNT = 24,
};

enum {
    AIR_IMG_SCENE = 0,
    AIR_IMG_SPRITE = 1,
    AIR_IMG_UI = 2,
    AIR_IMG_CG_FULL = 3,
    AIR_IMG_OP = 4,
};

enum {
    AIR_AUDIO_TITLE = 0,
    AIR_AUDIO_OP = 1,
};

enum {
    AIR_COND_EQ = 0,
    AIR_COND_NE = 1,
};

enum {
    AIR_FRAME_OP = 1u << 0,
};

enum {
    AIR_ROUTE_DREAM = 0,
    AIR_ROUTE_SUMMER = 1,
    AIR_ROUTE_AIR = 2,
    AIR_ROUTE_HATSU = 3,
};

enum {
    AIR_CLEAR_DREAM = 1u << 0,
    AIR_CLEAR_SUMMER = 1u << 1,
    AIR_CLEAR_AIR = 1u << 2,
    AIR_CLEAR_HATSU = 1u << 3,
};

#define AIR_FLAG_MAX 160u
#define AIR_CHOICE_MAX 8u
#define AIR_GALLERY_MAX 160u

#pragma pack(push, 1)
typedef struct {
    uint8_t magic[8];
    uint32_t version;
    uint32_t total_size;
    uint16_t section_count;
    uint16_t flags;
} air_pack_header_t;

typedef struct {
    uint16_t type;
    uint16_t flags;
    uint32_t offset;
    uint32_t count;
    uint32_t size;
} air_pack_section_t;

typedef struct {
    uint32_t node_count;
    uint32_t frame_count;
    uint32_t picture_count;
    uint32_t edge_count;
    uint32_t cond_count;
    uint32_t choice_count;
    uint32_t set_count;
    uint32_t flag_count;
    uint32_t chapter_count;
    uint32_t route_count;
    uint32_t ending_count;
    uint32_t gallery_group_count;
    uint32_t gallery_item_count;
    uint32_t image_count;
    uint32_t text_codes;
    uint32_t chartab_count;
    uint32_t audio_count;
    uint32_t initial_node;
} air_pack_meta_t;

typedef struct {
    uint32_t id_off;
    uint32_t frame_first;
    uint16_t frame_count;
    uint32_t text_base;
    uint16_t edge_first;
    uint16_t edge_count;
    uint16_t choice_first;
    uint16_t choice_count;
    uint16_t set_first;
    uint16_t set_count;
    uint16_t complete_first;
    uint16_t complete_count;
    uint16_t chapter;
    uint8_t route;
    uint8_t ending;
} air_node_t;

typedef struct {
    uint16_t text_off;
    uint16_t text_len;
    uint16_t picture;
    uint8_t speaker;
    uint8_t date;
    uint8_t flags;
    uint8_t pad;
} air_frame_t;

typedef struct {
    uint16_t image;
    int16_t x;
    int16_t y;
    uint16_t w;
    uint16_t h;
    uint8_t opacity;
    uint8_t pad;
} air_sprite_t;

typedef struct {
    uint16_t bg;
    uint8_t sprite_count;
    uint8_t pad;
    air_sprite_t sprites[AIR_MAX_SPRITES];
} air_picture_t;

typedef struct {
    uint16_t to;
    uint8_t negate;
    uint8_t cond_count;
    uint16_t cond_first;
    uint16_t pad;
} air_edge_t;

typedef struct {
    uint8_t var;
    uint8_t op;
    int16_t value;
} air_cond_t;

typedef struct {
    uint16_t text_off;
    uint16_t to;
    uint8_t negate;
    uint8_t cond_count;
    uint16_t cond_first;
    uint8_t effect_var;
    uint8_t effect_value;
    uint8_t effect_flags;
    uint8_t pad0;
    uint32_t pad;
} air_choice_t;

typedef struct {
    uint8_t var;
    uint8_t value;
    uint8_t flags;
    uint8_t pad;
} air_set_t;

typedef struct {
    uint32_t name_off;
    uint8_t initial;
    uint8_t flags;
    uint16_t pad;
} air_flag_t;

typedef struct {
    uint32_t title_off;
    uint16_t node;
    uint8_t route;
    uint8_t pad;
} air_chapter_t;

typedef struct {
    uint32_t title_off;
    uint16_t entry_node;
    uint8_t unlock_flag;
    uint8_t unlock_value;
} air_route_t;

typedef struct {
    uint32_t title_off;
    uint32_t body_off;
    uint16_t node;
    uint8_t route;
    uint8_t pad;
} air_ending_t;

typedef struct {
    uint32_t label_off;
    uint16_t first_item;
    uint8_t count;
    uint8_t tab;
} air_gallery_group_t;

typedef struct {
    uint16_t image;
    uint16_t label_off;
} air_gallery_item_t;

typedef struct {
    uint32_t off;
    uint32_t len;
    uint32_t mask_off;
    uint32_t mask_len;
    uint16_t w;
    uint16_t h;
    uint8_t kind;
    uint8_t flags;
    uint16_t pad;
} air_image_t;

typedef struct {
    uint32_t off;
    uint32_t len;
    uint16_t rate;
    uint8_t channels;
    uint8_t kind;
} air_audio_t;

typedef struct {
    uint16_t title[4];
    uint16_t op;
    uint16_t pad[3];
} air_ui_images_t;

typedef struct {
    uint32_t first_image;
    uint16_t count;
    uint16_t fps;
    uint32_t duration_ms;
} air_op_t;
#pragma pack(pop)

_Static_assert(sizeof(air_pack_header_t) == AIR_PACK_HEADER_SIZE, "header size");
_Static_assert(sizeof(air_pack_section_t) == AIR_PACK_SECTION_SIZE, "section size");
_Static_assert(sizeof(air_node_t) == AIR_NODE_BYTES, "node size");
_Static_assert(sizeof(air_frame_t) == AIR_FRAME_BYTES, "frame size");
_Static_assert(sizeof(air_picture_t) == AIR_PICTURE_BYTES, "picture size");
_Static_assert(sizeof(air_edge_t) == AIR_EDGE_BYTES, "edge size");
_Static_assert(sizeof(air_cond_t) == AIR_COND_BYTES, "cond size");
_Static_assert(sizeof(air_choice_t) == AIR_CHOICE_BYTES, "choice size");
_Static_assert(sizeof(air_image_t) == AIR_IMAGE_BYTES, "image size");
_Static_assert(sizeof(air_flag_t) == AIR_FLAG_BYTES, "flag size");
_Static_assert(sizeof(air_chapter_t) == AIR_CHAPTER_BYTES, "chapter size");
_Static_assert(sizeof(air_route_t) == AIR_ROUTE_BYTES, "route size");
_Static_assert(sizeof(air_ending_t) == AIR_ENDING_BYTES, "ending size");
_Static_assert(sizeof(air_gallery_group_t) == AIR_GALLERY_GROUP_BYTES, "gallery group size");
_Static_assert(sizeof(air_gallery_item_t) == AIR_GALLERY_ITEM_BYTES, "gallery item size");
_Static_assert(sizeof(air_audio_t) == AIR_AUDIO_BYTES, "audio size");
_Static_assert(sizeof(air_ui_images_t) == 16, "ui size");
_Static_assert(sizeof(air_op_t) == 12, "op size");

typedef struct {
    const uint8_t *blob;
    uint32_t size;
    air_pack_meta_t meta;
    const uint8_t *chartab;
    const uint8_t *text;
    const uint8_t *nodes;
    const uint8_t *frames;
    const uint8_t *pictures;
    const uint8_t *edges;
    const uint8_t *conds;
    const uint8_t *choices;
    const uint8_t *sets;
    const uint8_t *flags;
    const uint8_t *chapters;
    const uint8_t *routes;
    const uint8_t *endings;
    const uint8_t *gallery_groups;
    const uint8_t *gallery_items;
    const uint8_t *speakers;
    const uint8_t *dates;
    const uint8_t *images;
    const uint8_t *imgdata;
    uint32_t imgdata_size;
    const uint8_t *audio;
    const uint8_t *ui;
    const uint8_t *op;
    const uint8_t *op_cue;
} air_pack_t;

// 打开并校验分区表/计数；失败返回 false 并把静态原因写入 *err。
bool air_pack_open(air_pack_t *pack, const uint8_t *data, uint32_t size, const char **err);

// 下标访问（越界返回 NULL）。
const air_node_t *air_node(const air_pack_t *pack, uint16_t index);
const air_frame_t *air_frame(const air_pack_t *pack, uint16_t index);
const air_picture_t *air_picture(const air_pack_t *pack, uint16_t index);
const air_image_t *air_image(const air_pack_t *pack, uint16_t index);
const air_edge_t *air_edge(const air_pack_t *pack, uint16_t index);
const air_cond_t *air_cond(const air_pack_t *pack, uint16_t index);
const air_choice_t *air_choice(const air_pack_t *pack, uint16_t index);
const air_set_t *air_set(const air_pack_t *pack, uint16_t index);
const air_flag_t *air_flag(const air_pack_t *pack, uint16_t index);
const air_chapter_t *air_chapter(const air_pack_t *pack, uint16_t index);
const air_route_t *air_route(const air_pack_t *pack, uint16_t index);
const air_ending_t *air_ending(const air_pack_t *pack, uint16_t index);
const air_gallery_group_t *air_gallery_group(const air_pack_t *pack, uint16_t index);
const air_gallery_item_t *air_gallery_item(const air_pack_t *pack, uint16_t index);
const air_audio_t *air_audio(const air_pack_t *pack, uint16_t index);
const air_ui_images_t *air_ui_images(const air_pack_t *pack);
const air_op_t *air_op(const air_pack_t *pack);
uint32_t air_op_cue_ms(const air_pack_t *pack, uint16_t index);
uint16_t air_op_frame_at(const air_pack_t *pack, uint32_t elapsed_ms);

// 12 位码位文本。code 是 TEXT 段下标；读取到 0 或 code_count 为止。
// 返回写入的字节数（不含结尾 NUL）；buf 总是 NUL 结尾（cap>0）。
uint32_t air_text_copy(const air_pack_t *pack, uint32_t code, uint32_t code_count,
                       char *buf, size_t cap);
// 读取以 0 结尾的字符串（speaker/date/title 等）。
uint32_t air_text_z(const air_pack_t *pack, uint32_t code, char *buf, size_t cap);

// UTF-8 解码一个码位（测试/分页用）。
uint32_t air_utf8_encode(uint32_t codepoint, char *out, size_t cap);