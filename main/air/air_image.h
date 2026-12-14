// main/air/air_image.h —— 320x240 画面合成：背景 + 最多三枚立绘。
//
// TJpgDec 回调直接把 JPEG 解进 LVGL 画布，立绘用 JPEG + 1bpp RLE 遮罩。
// 画布 320x240；正文只用上方 320x180，CG 页 320x180 顶部对齐、下方 60px 黑边，OP 帧按 16:9 居中。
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
    uint16_t *pixels;     // AIR_CANVAS_W * AIR_CANVAS_H, caller-owned
    int canvas_h;
} air_canvas_t;

bool air_image_init(air_canvas_t *img, struct _lv_obj_t *parent, uint16_t *pixels);
bool air_image_bind(air_canvas_t *img, uint16_t *pixels);
void air_image_clear(air_canvas_t *img);
void air_image_invalidate(air_canvas_t *img);

// 画一个 picture 状态（背景 + 立绘）。失败时画布恢复为背景或黑色。
bool air_image_scene(air_canvas_t *img, const air_pack_t *pack, uint16_t picture);
// 320x180 stage image (title / OP poster) at the top of the canvas.
bool air_image_stage(air_canvas_t *img, const air_pack_t *pack, uint16_t image_index);
// 320x180 top-aligned CG; the bottom 60px stays black.
bool air_image_cg(air_canvas_t *img, const air_pack_t *pack, uint16_t image_index);
// 16:9 OP frame, centered 320x180 letterbox (30 px black top/bottom).
bool air_image_op(air_canvas_t *img, const air_pack_t *pack, uint16_t image_index);
bool air_image_probe(const air_pack_t *pack, uint16_t image_index);
// 展开遮罩（测试用）。
bool air_mask_expand(const air_pack_t *pack, uint16_t image_index, uint8_t *out, size_t cap,
                     int *out_w, int *out_h);