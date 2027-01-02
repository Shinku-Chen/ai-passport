// main/air/air_image.h -- 320x240 canvas compositor for Kanon (B192).
//
// Stage is 320x180 at the top; the bottom 60px stays free for the dialogue
// panel. CG/title images are 320x180 top aligned. OP frames use the centered
// 320x180 raw-DMA window (y=30..209). Kanon uses 4-bit alpha sprites.
#pragma once

#include "air_pack.h"

#include <stdbool.h>
#include <stdint.h>

struct _lv_obj_t;

#define AIR_SCREEN_W 320
#define AIR_SCREEN_H 240
#define AIR_CANVAS_W 320
// The canvas only needs to cover the 320x180 stage plus the centered OP
// window (y=30..210). The 60px dialogue panel sits below the stage; keeping
// the canvas at 210 rows saves 30 rows (19.2 KiB) of static RAM versus 240.
#define AIR_CANVAS_H 210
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

// Draw a dynamic scene: background image + optional one sprite image (Kanon).
bool air_image_scene_vis(air_canvas_t *img, const air_pack_t *pack,
                         uint16_t bg_image, uint16_t sprite_image);
// 320x180 title image at the top of the canvas.
bool air_image_stage(air_canvas_t *img, const air_pack_t *pack, uint16_t image_index);
// Start screen: centered logo on black (215x215 source stage).
bool air_image_start_logo(air_canvas_t *img, const air_pack_t *pack, uint16_t logo_image);
// 320x180 top-aligned CG; the bottom 60px stays black.
bool air_image_cg(air_canvas_t *img, const air_pack_t *pack, uint16_t image_index);
// 320x180 OP frame at y=30 (centered raw-DMA window).
bool air_image_op(air_canvas_t *img, const air_pack_t *pack, uint16_t image_index);
bool air_image_probe(const air_pack_t *pack, uint16_t image_index);
bool air_mask_expand(const air_pack_t *pack, uint16_t image_index, uint8_t *out, size_t cap,
                     int *out_w, int *out_h);
bool air_alpha_expand(const air_pack_t *pack, uint16_t image_index, uint8_t *out, size_t cap,
                      int *out_w, int *out_h);
#ifdef AIR_IMAGE_HOST
// Host-only full JPEG + alpha compositing test for one sprite image.
bool air_image_host_sprite_test(air_canvas_t *img, const air_pack_t *pack, uint16_t image_index);
// Host-only checks for the packed nibble alpha path and RGB565 alpha-over blend.
bool air_alpha_expand_packed_host(const air_pack_t *pack, uint16_t image_index,
                                  uint8_t *out, size_t cap, int *out_w, int *out_h);
uint16_t air_image_host_blend_rgb565(uint16_t fg, uint16_t bg, uint8_t alpha);
#endif
