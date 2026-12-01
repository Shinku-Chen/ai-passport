// main/yahbs_rain.h -- source-derived PIXI rain particle layer.
#pragma once

#include <stdbool.h>
#include <stdint.h>

#define YAHBS_RAIN_BG_COUNT 150
#define YAHBS_RAIN_FG_COUNT 50
#define YAHBS_RAIN_MAX (YAHBS_RAIN_BG_COUNT + YAHBS_RAIN_FG_COUNT)

enum {
    YAHBS_RAIN_LAYER_BG = 0,
    YAHBS_RAIN_LAYER_FG = 1,
};

typedef struct {
    uint8_t layer;
    uint8_t frame;
    uint8_t alpha;
    int32_t x;      // Q16.16, rotated container local
    int32_t y;      // Q16.16, rotated container local
    int32_t vy;     // Q16.16 device px/s
    int32_t scale;  // Q16.16
} yahbs_rain_particle_t;

void yahbs_rain_init(void);
void yahbs_rain_set_active(bool active, uint32_t now_ms);
bool yahbs_rain_active(void);
void yahbs_rain_tick(uint32_t now_ms);

// Debug/test surface: the renderer uses the same state.
uint32_t yahbs_rain_layer_count(uint8_t layer);
bool yahbs_rain_particle_at(uint8_t layer, uint32_t index,
                            yahbs_rain_particle_t *out);
uint32_t yahbs_rain_step_count(void);

// Source-derived constants (PIXI 2560x1440 -> 320x180).  PIXI angle is in
// degrees, so the source angle=1 is one degree, not one radian.
#define YAHBS_RAIN_SOURCE_STAGE_W 2560
#define YAHBS_RAIN_SOURCE_STAGE_H 1440
#define YAHBS_RAIN_DEVICE_STAGE_W 320
#define YAHBS_RAIN_DEVICE_STAGE_H 180
#define YAHBS_RAIN_CONTAINER_W_Q16 21174203
#define YAHBS_RAIN_CONTAINER_H_Q16 12160687
#define YAHBS_RAIN_COS_Q16 65526
#define YAHBS_RAIN_SIN_Q16 1144
#define YAHBS_RAIN_FRAME_WEIGHTS_TOTAL 20

void yahbs_rain_render_layer(uint16_t *band, int32_t band_y0, int32_t band_h,
                             uint8_t layer);

