// main/yahbs_image.h —— 条带图像：JPEG 颜色 + 4bit RLE alpha，不解整帧。
#pragma once

#include "yahbs_pack.h"
#include <stdbool.h>
#include <stdint.h>

typedef struct {
    const uint8_t *data;
    uint32_t len;
    uint16_t w, h, strip_h, strip_count;
    bool alpha;
} yahbs_image_t;

typedef struct {
    uint16_t strip;
    uint32_t c_off, c_len, a_off;
    uint16_t a_len, rows;
} yahbs_strip_t;

bool yahbs_image_open(const yahbs_asset_t *asset, yahbs_image_t *img);
bool yahbs_image_strip(const yahbs_image_t *img, uint32_t strip, yahbs_strip_t *out);

// Decode one strip into `dst` (img->w x rows RGB565). `rows` is filled with the
// strip's row count. Returns false on any JPEG/stream error.
bool yahbs_image_decode_color(const yahbs_image_t *img, uint32_t strip,
                              uint16_t *dst, uint16_t dst_w, uint16_t *rows);
// Decode alpha into `dst` (img->w x rows, one byte per pixel, 0..15).
bool yahbs_image_decode_alpha(const yahbs_image_t *img, uint32_t strip,
                              uint8_t *dst, uint16_t dst_w, uint16_t *rows);
// Fast transactional validation: strip headers/geometry plus alpha RLE.
// Does not decompress colour; render-time failure still becomes a stage fault.
bool yahbs_image_validate_fast(const yahbs_image_t *img);

// Transactional validation: decode every strip (colour and alpha) and require
// the declared geometry. Scratch buffers are internal and bounded.
bool yahbs_image_validate(const yahbs_image_t *img);

// Thumbnail is stored as raw RGB565; return pointer/size after checking.
bool yahbs_thumb_view(const yahbs_asset_t *asset, const uint16_t **pixels);
