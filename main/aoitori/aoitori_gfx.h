// main/aoitori/aoitori_gfx.h —— 320x180 RGB565 场景缓存 + LVGL 逐行解码器。
#pragma once

#include "aoitori_pack.h"

#include <stdbool.h>
#include <stdint.h>

struct _lv_obj_t;

bool aoi_gfx_init(struct _lv_obj_t *parent);
void aoi_gfx_deinit(void);
struct _lv_obj_t *aoi_gfx_object(void);
void aoi_gfx_set_visible(bool visible);
void aoi_gfx_invalidate(void);

// 解码一张背景/CG/标题/OP 到 320x180 场景缓存。
bool aoi_gfx_show_image(const aoi_pack_t *pk, uint16_t image_id, char *err, size_t cap);
// 标题图按原比例放在 (x,y,w,h)，不让 16:9 背景的 contain 黑边压窄人物。
bool aoi_gfx_show_image_at(const aoi_pack_t *pk, uint16_t image_id,
                           int x, int y, int w, int h, char *err, size_t cap);
// 按 visual 状态合成背景 + 立绘/表情。
bool aoi_gfx_show_visual(const aoi_pack_t *pk, uint16_t visual, char *err, size_t cap);
// OP 当前帧：CRC 每帧只校验一次，JPEG 每帧只解码一次。
bool aoi_gfx_show_op(const aoi_pack_t *pk, uint16_t frame, char *err, size_t cap);

// 测试/诊断：缓存像素。
const uint16_t *aoi_gfx_pixels(void);
uint16_t aoi_gfx_current_visual(void);
