// main/air/air_image.h -- 320x240 canvas compositor for Hamidashi.
//
// Stage is 320x180 at the top; the bottom 60px stays free for the dialogue
// panel. CG/title images are 320x180 top aligned. OP frames use the centered
// 320x180 raw-DMA window (y=30..209). Sprites have up to five body+face slots.
#pragma once

#include "air_pack.h"

#include <stdbool.h>
#include <stdint.h>

struct _lv_obj_t;

#define AIR_SCREEN_W 320
#define AIR_SCREEN_H 240
#define AIR_CANVAS_W 320
#define AIR_CANVAS_H 240
#define AIR_ART_W 320
#define AIR_ART_H 180
#define AIR_PANEL_H (AIR_SCREEN_H - AIR_ART_H)

typedef struct {
    struct _lv_obj_t *canvas;
    uint16_t *pixels;
    int canvas_h;
} air_canvas_t;

bool air_image_init(air_canvas_t *img, struct _lv_obj_t *parent, uint16_t *pixels);
bool air_image_bind(air_canvas_t *img, uint16_t *pixels);
void air_image_clear(air_canvas_t *img);
void air_image_invalidate(air_canvas_t *img);

// Draw a picture (background + ordered body/face sprite layers).
bool air_image_scene(air_canvas_t *img, const air_pack_t *pack, uint16_t picture);
// 320x180 title image at the top of the canvas.
bool air_image_stage(air_canvas_t *img, const air_pack_t *pack, uint16_t image_index);
// 320x180 top-aligned CG; the bottom 60px stays black.
bool air_image_cg(air_canvas_t *img, const air_pack_t *pack, uint16_t image_index);
// 320x180 OP frame at y=30 (centered raw-DMA window).
bool air_image_op(air_canvas_t *img, const air_pack_t *pack, uint16_t image_index);
bool air_image_probe(const air_pack_t *pack, uint16_t image_index);
bool air_mask_expand(const air_pack_t *pack, uint16_t image_index, uint8_t *out, size_t cap,
                     int *out_w, int *out_h);
bool air_alpha_expand(const air_pack_t *pack, uint16_t image_index, uint8_t *out, size_t cap,
                      int *out_w, int *out_h);
