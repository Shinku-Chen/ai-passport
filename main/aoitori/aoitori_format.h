// main/aoitori/aoitori_format.h —— AOTPK001 内容包的内存结构。
//
// 包由 tools/aoitori_pack.py 从固定上游提交生成；固件只做只读映射。
// 所有记录都是小端 packed；CRC/长度/版本失败一律 fail-closed，不跳过。
#pragma once

#include <stdint.h>

#define AOI_PACK_MAGIC "AOTPK001"
#define AOI_PACK_VERSION 1u
#define AOI_HEADER_SIZE 32u
#define AOI_SECTION_ENTRY 24u
#define AOI_SECTION_COUNT 29u
#define AOI_NONE16 0xFFFFu
#define AOI_TEXT_BLOCK_MAX 8192u
#define AOI_ALPHA_MAX 26000u
#define AOI_ART_W 320u
#define AOI_ART_H 180u
#define AOI_SCREEN_W 320u
#define AOI_SCREEN_H 240u

enum {
    AOI_SEC_META = 0,
    AOI_SEC_STRS = 1,
    AOI_SEC_TEXT_INDEX = 2,
    AOI_SEC_TEXT_DATA = 3,
    AOI_SEC_FRAMES = 4,
    AOI_SEC_CHUNKS = 5,
    AOI_SEC_NODES = 6,
    AOI_SEC_CHOICES = 7,
    AOI_SEC_VISUAL_RUNS = 8,
    AOI_SEC_VISUAL_OFFSETS = 9,
    AOI_SEC_VISUAL_DATA = 10,
    AOI_SEC_SPRITE_VISUALS = 11,
    AOI_SEC_IMAGES = 12,
    AOI_SEC_IMAGE_DATA = 13,
    AOI_SEC_JPEG_PRE_TABLE = 14,
    AOI_SEC_JPEG_PRE_DATA = 15,
    AOI_SEC_JPEG_SOF_TABLE = 16,
    AOI_SEC_JPEG_SOF_DATA = 17,
    AOI_SEC_JPEG_DHT_TABLE = 18,
    AOI_SEC_JPEG_DHT_DATA = 19,
    AOI_SEC_JPEG_SOS_TABLE = 20,
    AOI_SEC_JPEG_SOS_DATA = 21,
    AOI_SEC_OP_TABLE = 22,
    AOI_SEC_OP_DATA = 23,
    AOI_SEC_AUDIO = 24,
    AOI_SEC_AUDIO_INDEX = 25,
    AOI_SEC_AUDIO_PACKETS = 26,
    AOI_SEC_GALLERY_GROUPS = 27,
    AOI_SEC_GALLERY_ITEMS = 28,
};

#define AOI_IMAGE_ART 0u
#define AOI_IMAGE_BODY 1u
#define AOI_IMAGE_FACE 2u

#define AOI_UNLOCK_TITLE02 0x0001u
#define AOI_UNLOCK_CLEAR_RISA 0x0002u
#define AOI_UNLOCK_CLEAR_SAYO 0x0004u
#define AOI_UNLOCK_CLEAR_MARI 0x0008u
#define AOI_UNLOCK_CLEAR_TRUE 0x0010u
#define AOI_UNLOCK_TRUE_OPEN (AOI_UNLOCK_CLEAR_RISA | AOI_UNLOCK_CLEAR_SAYO | \
                              AOI_UNLOCK_CLEAR_MARI)

#define AOI_ROUTE_COMMON 0u
#define AOI_ROUTE_RISA 1u
#define AOI_ROUTE_SAYO 2u
#define AOI_ROUTE_MARI 3u
#define AOI_ROUTE_TRUE 4u
#define AOI_ROUTE_HSCENE 5u
#define AOI_ROUTE_EXTRA 6u

typedef struct __attribute__((packed)) {
    uint16_t type;
    uint16_t flags;
    uint32_t offset;
    uint32_t size;
    uint32_t count;
    uint32_t crc;
    uint32_t reserved;
} aoi_section_t;

typedef struct __attribute__((packed)) {
    uint32_t frame_count;
    uint32_t chunk_count;
    uint32_t node_count;
    uint32_t choice_count;
    uint32_t visual_count;
    uint32_t visual_run_count;
    uint32_t sprite_visual_count;
    uint32_t image_count;
    uint32_t op_count;
    uint32_t audio_count;
    uint32_t gallery_group_count;
    uint32_t gallery_item_count;
    uint32_t text_block_count;
    uint16_t start_node;
    uint16_t true_node;
    uint16_t flags;
    uint16_t reserved0;
    uint16_t art_w;
    uint16_t art_h;
    uint16_t op_w;
    uint16_t op_h;
    uint16_t title01;
    uint16_t title02;
    uint16_t title03;
    uint16_t unlock_img[5];
    uint32_t op_duration_ms;
    uint16_t audio_rate;
    uint16_t line_16;
    uint16_t line_20;
    uint16_t reserved1;
} aoi_meta_t;

typedef struct __attribute__((packed)) {
    uint32_t first_frame;
    uint16_t frame_count;
    uint16_t node;
} aoi_chunk_t;

typedef struct __attribute__((packed)) {
    uint32_t id_off;
    uint32_t title_off;
    uint32_t route_off;
    uint16_t first_chunk;
    uint16_t chunk_count;
    uint16_t first_frame;
    uint16_t frame_count;
    uint16_t next_node;
    uint16_t true_next_node;
    uint16_t choice_first;
    uint16_t choice_count;
    uint16_t unlock_flags;
    uint16_t ending_img;
    uint16_t route_id;
} aoi_node_t;

typedef struct __attribute__((packed)) {
    uint32_t label_off;
    uint16_t reserved;
    uint16_t target;
    uint16_t reserved2;
} aoi_choice_t;

typedef struct __attribute__((packed)) {
    uint32_t first_frame;
    uint16_t visual;
    uint16_t reserved;
} aoi_visual_run_t;

typedef struct __attribute__((packed)) {
    uint16_t visual;
    int16_t x;
    int16_t y;
    uint16_t w;
    uint16_t h;
} aoi_visual_inst_t;

typedef struct __attribute__((packed)) {
    uint16_t body;
    uint16_t face;
    int16_t fx;
    int16_t fy;
    uint16_t fw;
    uint16_t fh;
    uint8_t full_replace;
    uint8_t reserved;
    uint16_t reserved2;
} aoi_sprite_visual_t;

typedef struct __attribute__((packed)) {
    uint32_t entropy_off;
    uint32_t entropy_len;
    uint32_t entropy_crc;
    uint32_t alpha_off;
    uint32_t alpha_len;
    uint32_t alpha_crc;
    uint16_t pre;
    uint16_t sof;
    uint16_t dht;
    uint16_t w;
    uint16_t h;
    uint16_t alpha_raw;
    uint8_t kind;
    uint8_t flags;
} aoi_image_t;

typedef struct __attribute__((packed)) {
    uint32_t entropy_off;
    uint32_t entropy_len;
    uint32_t entropy_crc;
    uint16_t pre;
    uint16_t sof;
    uint16_t dht;
    uint16_t reserved;
} aoi_op_t;

typedef struct __attribute__((packed)) {
    uint32_t name_off;
    uint32_t packet_index;
    uint32_t data_off;
    uint32_t packets;
    uint32_t samples;
    uint32_t pre_skip;
    uint32_t reserved;
    uint16_t rate;
    uint16_t channels;
    uint32_t reserved2;
} aoi_audio_t;

typedef struct __attribute__((packed)) {
    uint32_t label_off;
    uint16_t first_item;
    uint16_t count;
    uint16_t base;
    uint16_t reserved;
} aoi_gallery_t;

typedef struct __attribute__((packed)) {
    uint32_t first_frame;
    uint32_t data_off;
    uint16_t compressed_len;
    uint16_t raw_len;
    uint32_t raw_crc;
} aoi_text_block_t;

_Static_assert(sizeof(aoi_section_t) == 24, "section ABI");
_Static_assert(sizeof(aoi_meta_t) == 96, "meta ABI");
_Static_assert(sizeof(aoi_chunk_t) == 8, "chunk ABI");
_Static_assert(sizeof(aoi_node_t) == 34, "node ABI");
_Static_assert(sizeof(aoi_choice_t) == 10, "choice ABI");
_Static_assert(sizeof(aoi_visual_run_t) == 8, "visual run ABI");
_Static_assert(sizeof(aoi_visual_inst_t) == 10, "visual instance ABI");
_Static_assert(sizeof(aoi_sprite_visual_t) == 16, "sprite visual ABI");
_Static_assert(sizeof(aoi_image_t) == 38, "image ABI");
_Static_assert(sizeof(aoi_op_t) == 20, "op ABI");
_Static_assert(sizeof(aoi_audio_t) == 36, "audio ABI");
_Static_assert(sizeof(aoi_gallery_t) == 12, "gallery ABI");
_Static_assert(sizeof(aoi_text_block_t) == 16, "text block ABI");
