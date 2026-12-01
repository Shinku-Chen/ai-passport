// main/gal/gal_media.h —— 舞台/CG 合成接口（160x90 画布 + 三条 160x30 分带）。
#pragma once

#include "gal_pack.h"
#include "lvgl.h"

typedef struct gal_media_stage_s {
    const lv_image_dsc_t *strips[3];   // y=0/30/60，各 160x30，指向同一块画布
    int count;
    uint32_t generation;   // Changes only when shared canvas content/binding changes.
} gal_media_stage_t;

typedef struct {
    const lv_image_dsc_t *image;       // 整张 160x90（CG 查看用，UI 侧 2 倍显示）
    const gal_media_stage_t *stage;
} gal_media_cg_t;

gal_media_stage_t *gal_media_stage(gal_pack_t *pk, uint16_t bg, uint16_t art);
gal_media_cg_t *gal_media_cg(gal_pack_t *pk, uint16_t image);
gal_media_stage_t *gal_media_title(gal_pack_t *pk);
// 0 = 三咲市/dawn，1 = 星夜/night（pack UI__ 中按此顺序）。
gal_media_stage_t *gal_media_title_theme(gal_pack_t *pk, uint16_t index);
const lv_image_dsc_t *gal_media_op(gal_pack_t *pk, uint16_t frame);
uint16_t gal_media_op_frames(const gal_pack_t *pk);
void gal_media_release(void);
