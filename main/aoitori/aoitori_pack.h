// main/aoitori/aoitori_pack.h —— AOTPK001 只读映射、边界校验与按需解压。
#pragma once

#include "aoitori_format.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define AOI_TEXT_MAX 512
#define AOI_SPEAKER_MAX 64
#define AOI_ERR_MAX 96

typedef enum {
    AOI_TEXT_OK = 0,
    AOI_TEXT_EMPTY,
    AOI_TEXT_FAILED,
} aoi_text_result_t;

typedef struct {
    const uint8_t *pre;
    uint32_t pre_len;
    const uint8_t *sof;
    uint32_t sof_len;
    const uint8_t *dht;
    uint32_t dht_len;
    const uint8_t *sos;
    uint32_t sos_len;
    const uint8_t *entropy;
    uint32_t entropy_len;
} aoi_jpeg_ref_t;

typedef struct {
    const uint8_t *base;
    uint32_t mapped;
    uint32_t total;
    uint64_t pack_id;
    const uint8_t *sec[AOI_SECTION_COUNT];
    uint32_t sec_size[AOI_SECTION_COUNT];
    uint32_t sec_count[AOI_SECTION_COUNT];

    const aoi_meta_t *meta;
    const aoi_text_block_t *text_index;
    const uint8_t *text_data;
    const uint16_t *frames;
    const aoi_chunk_t *chunks;
    const aoi_node_t *nodes;
    const aoi_choice_t *choices;
    const aoi_visual_run_t *visual_runs;
    const uint32_t *visual_offsets;
    const uint8_t *visual_data;
    const aoi_sprite_visual_t *sprite_visuals;
    const aoi_image_t *images;
    const uint8_t *image_data;
    const aoi_op_t *op_table;
    const uint8_t *op_data;
    const aoi_audio_t *audio;
    const uint8_t *audio_index;
    const uint8_t *audio_packets;
    const aoi_gallery_t *gallery_groups;
    const uint16_t *gallery_items;

    // Text blocks and 4-bit alpha are never live at the same time: the app
    // copies the current line out before compositing any sprite.  Share one
    // bounded scratch arena instead of paying for both arrays.
    // Music/OP borrows this arena for its in-place Opus decoder. Stop ACK
    // releases it before any inflated text/alpha is read or composited.
    _Alignas(8) uint8_t cache[AOI_ALPHA_MAX];
    uint8_t scratch_owner;
    int text_cache_block;
    aoi_text_result_t text_status;
    bool valid;
} aoi_pack_t;

uint32_t aoi_crc32(const uint8_t *data, size_t len);
bool aoi_pack_probe(const uint8_t *base, uint32_t mapped, uint32_t *total,
                    char *err, size_t cap);
bool aoi_pack_load(aoi_pack_t *pk, const uint8_t *base, uint32_t mapped,
                   char *err, size_t cap);
bool aoi_pack_mount(aoi_pack_t *pk, char *err, size_t cap);
void aoi_pack_unmount(aoi_pack_t *pk);
void aoi_pack_release(aoi_pack_t *pk);

const char *aoi_pack_str(const aoi_pack_t *pk, uint32_t off);

const aoi_node_t *aoi_pack_node(const aoi_pack_t *pk, uint16_t index);
const aoi_chunk_t *aoi_pack_chunk(const aoi_pack_t *pk, uint16_t index);
const aoi_choice_t *aoi_pack_choice(const aoi_pack_t *pk, uint16_t index);
const aoi_image_t *aoi_pack_image(const aoi_pack_t *pk, uint16_t index);
const aoi_sprite_visual_t *aoi_pack_sprite_visual(const aoi_pack_t *pk, uint16_t index);
const aoi_op_t *aoi_pack_op(const aoi_pack_t *pk, uint16_t index);
const aoi_audio_t *aoi_pack_audio(const aoi_pack_t *pk, uint16_t index);
const aoi_gallery_t *aoi_pack_gallery(const aoi_pack_t *pk, uint16_t index);

uint16_t aoi_pack_visual_at(const aoi_pack_t *pk, uint32_t frame);
const uint8_t *aoi_pack_visual_record(const aoi_pack_t *pk, uint16_t visual,
                                      uint16_t *bg, uint8_t *count, uint16_t *bytes);
bool aoi_pack_visual_inst(const aoi_pack_t *pk, uint16_t visual, uint8_t index,
                          aoi_visual_inst_t *out);

bool aoi_pack_text(const aoi_pack_t *pk, uint32_t frame, char *speaker, size_t speaker_cap,
                   char *body, size_t body_cap);
aoi_text_result_t aoi_pack_text_result(const aoi_pack_t *pk);

bool aoi_pack_jpeg_ref(const aoi_pack_t *pk, const aoi_image_t *img, aoi_jpeg_ref_t *out);
bool aoi_pack_op_jpeg_ref(const aoi_pack_t *pk, uint16_t frame, aoi_jpeg_ref_t *out);
bool aoi_pack_alpha(const aoi_pack_t *pk, const aoi_image_t *img,
                    const uint8_t **raw, uint32_t *raw_len);
// Successful alpha retains READER ownership until the caller consumes it.
// Text releases internally; AUDIO invalidates the text cache and releases
// before the worker acknowledges stop. Acquisition never blocks or spins.
enum { AOI_SCRATCH_READER = 1, AOI_SCRATCH_AUDIO = 2 };
void *aoi_pack_scratch_acquire(const aoi_pack_t *pk, uint8_t owner, size_t bytes);
void aoi_pack_scratch_release(const aoi_pack_t *pk, uint8_t owner);

bool aoi_pack_node_for_frame(const aoi_pack_t *pk, uint32_t frame, uint16_t *chunk,
                             uint16_t *node);
