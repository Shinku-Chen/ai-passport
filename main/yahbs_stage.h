// main/yahbs_stage.h —— 舞台状态与条带合成；无整帧常驻。
#pragma once

#include "yahbs_pack.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct {
    int32_t bg;          // asset id, -1 = black
    int32_t fig[3];      // left/center/right, -1 = empty
    int32_t logo;        // raw RGB565 title mark, -1 = none
    bool rain;
    bool visible;
} yahbs_stage_t;

void yahbs_stage_init(void);
void yahbs_stage_get(yahbs_stage_t *out);
void yahbs_stage_set_visible(bool visible);
// LVGL owns a small rectangle above the stage (the name tag).  The flush
// compositor must leave those pixels untouched instead of covering them.
void yahbs_stage_set_skip_rect(int32_t x, int32_t y, int32_t w, int32_t h);

// Validate every image in a candidate stage without touching the live stage,
// its transition or its generation. Transactional callers use this first and
// only commit after all audio requests have been acknowledged.
bool yahbs_stage_validate(const yahbs_stage_t *to, char *err, size_t errlen);
bool yahbs_stage_same(const yahbs_stage_t *a, const yahbs_stage_t *b);

// Validate and then commit. A validation failure leaves the live stage, a
// running transition and the generation untouched. duration==0 commits
// without a cross-fade; otherwise the fade starts at now_ms.
bool yahbs_stage_commit(const yahbs_stage_t *to, uint32_t duration_ms,
                        uint32_t now_ms, char *err, size_t errlen);
// Backward-compatible names used by menus/title and older tests.
bool yahbs_stage_begin(const yahbs_stage_t *to, uint32_t duration_ms,
                       uint32_t now_ms, char *err, size_t errlen);
bool yahbs_stage_apply(const yahbs_stage_t *to, char *err, size_t errlen);
bool yahbs_stage_busy(void);
void yahbs_stage_tick(uint32_t now_ms);

// Compose the requested rectangle of the stage into an LVGL draw buffer.
// Rows outside 0..179 are ignored. Returns false if a strip failed to decode
// (the caller must surface the captured fault; the band is left black).
bool yahbs_stage_render(uint16_t *dst, int32_t x1, int32_t y1, int32_t x2,
                        int32_t y2, int32_t stride, uint32_t now_ms);
uint32_t yahbs_stage_generation(void);
const char *yahbs_stage_take_fault(void);
// Advance the rain animation clock (called by the app tick under the LVGL lock).
void yahbs_stage_animate(uint32_t now_ms);
