// main/yahbs_rain.c -- source PIXI rain emitter on the bounded 320x180 stage.
//
// Source evidence (frozen site-index.js / initRegister.js):
//   fg = O("rain-foreground-ticker","foreground",30,50,.4,1)
//   bg = O("rain-background-ticker","background",20,150,.3,1)
// O signature is (key, layer, speed, count, baseScale, angle).  Therefore the
// counts are 50/150, speeds 30/20 source px/s, scales .4/.3 and angle 1 degree
// (PIXI angle is degrees; PIXI rotation is radians).
// Source stage is 2560x1440; this stage is exactly 1/8.  Sprites are five
// 128x640 frames weighted 10:5:2:2:1; the generated 8x40 alpha atlas is a box
// filter of that source texture.
#include "yahbs_rain.h"

#include "yahbs_rain_frames.h"
#include <string.h>

#define FP 65536
#define STAGE_W YAHBS_RAIN_DEVICE_STAGE_W
#define STAGE_H YAHBS_RAIN_DEVICE_STAGE_H
#define CENTER_X ((STAGE_W / 2) * FP)
#define CENTER_Y ((STAGE_H / 2) * FP)
#define CW YAHBS_RAIN_CONTAINER_W_Q16
#define CH YAHBS_RAIN_CONTAINER_H_Q16
#define COS_Q YAHBS_RAIN_COS_Q16
#define SIN_Q YAHBS_RAIN_SIN_Q16
#define STEP_MS 16u
#define SEED 0x59484253u   // "YHBS"; fixed for reproducible host/device traces

static yahbs_rain_particle_t s_p[YAHBS_RAIN_MAX];
static bool s_active;
static uint32_t s_epoch_ms;
static uint32_t s_steps;
static uint32_t s_rng;

static inline int32_t fp_mul(int32_t a, int32_t b)
{
    return (int32_t)(((int64_t)a * (int64_t)b) >> 16);
}

static inline uint32_t rnd32(void)
{
    uint32_t x = s_rng;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    s_rng = x;
    return x;
}

static inline uint32_t rnd16(void) { return rnd32() >> 16; }

static inline int32_t rand_int(int32_t n)
{
    if (n <= 0) return 0;
    return (int32_t)(((uint64_t)rnd16() * (uint32_t)n) >> 16);
}

static inline uint8_t pick_frame(void)
{
    int32_t r = rand_int(YAHBS_RAIN_FRAME_WEIGHTS_TOTAL);
    if (r < 10) return 0;
    if (r < 15) return 1;
    if (r < 17) return 2;
    if (r < 19) return 3;
    return 4;
}

static inline int32_t sprite_w_q(const yahbs_rain_particle_t *p)
{
    return 16 * p->scale;
}

static inline int32_t sprite_h_q(const yahbs_rain_particle_t *p)
{
    return 80 * p->scale;
}

static void spawn(yahbs_rain_particle_t *p, uint8_t layer, bool initial)
{
    p->layer = layer;
    p->frame = pick_frame();
    p->scale = (layer == YAHBS_RAIN_LAYER_FG ? 26214 : 19661) *
               (32768 + rand_int(32768)) / FP;
    if (initial) {
        p->x = (int32_t)(((uint64_t)rnd16() * (uint32_t)CW) >> 16);
        p->y = (int32_t)(((uint64_t)rnd16() * (uint32_t)CH) >> 16);
    } else {
        p->x = (int32_t)(((uint64_t)rnd16() * (uint32_t)CW) >> 16);
        // Source -random*50 source px; the device container is 1/8 scale.
        p->y = -(int32_t)(((uint64_t)rnd16() * 50u * FP) >> 19) -
               sprite_h_q(p);
    }
    p->alpha = (uint8_t)(128 + rand_int(128));
    int32_t speed = layer == YAHBS_RAIN_LAYER_FG ? (30 * FP / 8)
                                                 : (20 * FP / 8);
    int32_t unit = 52429 + rand_int(26215);   // 0.8 .. 1.2
    p->vy = (int32_t)(((int64_t)speed * unit) >> 16);
}

static void reset_all(uint32_t now_ms)
{
    s_rng = SEED;
    for (int i = 0; i < YAHBS_RAIN_FG_COUNT; i++)
        spawn(&s_p[i], YAHBS_RAIN_LAYER_FG, true);
    for (int i = 0; i < YAHBS_RAIN_BG_COUNT; i++)
        spawn(&s_p[YAHBS_RAIN_FG_COUNT + i], YAHBS_RAIN_LAYER_BG, true);
    s_epoch_ms = now_ms;
    s_steps = 0;
}

void yahbs_rain_init(void)
{
    memset(s_p, 0, sizeof(s_p));
    s_active = false;
    s_epoch_ms = 0;
    s_steps = 0;
    s_rng = SEED;
}

void yahbs_rain_set_active(bool active, uint32_t now_ms)
{
    if (active == s_active) return;
    s_active = active;
    if (active) reset_all(now_ms);
}

bool yahbs_rain_active(void) { return s_active; }
uint32_t yahbs_rain_step_count(void) { return s_steps; }

static void step_once(void)
{
    for (int i = 0; i < YAHBS_RAIN_MAX; i++) {
        yahbs_rain_particle_t *p = &s_p[i];
        p->y += (int32_t)(((int64_t)p->vy * STEP_MS) / 1000);
        int32_t h = sprite_h_q(p);
        if (p->y - h / 2 > CH) {
            spawn(p, p->layer, false);
        }
    }
    s_steps++;
}

void yahbs_rain_tick(uint32_t now_ms)
{
    if (!s_active) return;
    uint32_t elapsed = now_ms - s_epoch_ms;
    uint32_t target = elapsed / STEP_MS;
    // A bounded catch-up avoids a watchdog stall if the caller was paused.
    uint32_t budget = 480;   // 7.68 s
    while (s_steps < target && budget--) step_once();
    if (s_steps < target) {
        // Skip the rest deterministically; do not spin in a GUI tick.
        s_steps = target;
        s_epoch_ms = now_ms - (elapsed % STEP_MS);
    }
}

uint32_t yahbs_rain_layer_count(uint8_t layer)
{
    return layer == YAHBS_RAIN_LAYER_FG ? YAHBS_RAIN_FG_COUNT
                                        : (layer == YAHBS_RAIN_LAYER_BG
                                               ? YAHBS_RAIN_BG_COUNT
                                               : 0);
}

bool yahbs_rain_particle_at(uint8_t layer, uint32_t index,
                            yahbs_rain_particle_t *out)
{
    uint32_t count = yahbs_rain_layer_count(layer);
    if (!out || index >= count) return false;
    uint32_t base = layer == YAHBS_RAIN_LAYER_FG ? 0 : YAHBS_RAIN_FG_COUNT;
    *out = s_p[base + index];
    return true;
}

static inline uint16_t blend565(uint16_t dst, uint16_t src, uint32_t a)
{
    if (a >= 255) return src;
    if (a == 0) return dst;
    uint32_t dr = (dst >> 11) & 0x1F, dg = (dst >> 5) & 0x3F, db = dst & 0x1F;
    uint32_t sr = (src >> 11) & 0x1F, sg = (src >> 5) & 0x3F, sb = src & 0x1F;
    uint32_t r = (dr * (255 - a) + sr * a) / 255;
    uint32_t g = (dg * (255 - a) + sg * a) / 255;
    uint32_t b = (db * (255 - a) + sb * a) / 255;
    return (uint16_t)((r << 11) | (g << 5) | b);
}

static inline void local_to_global(int32_t lx, int32_t ly,
                                   int32_t *gx, int32_t *gy)
{
    int32_t dx = lx - CW / 2;
    int32_t dy = ly - CH / 2;
    *gx = CENTER_X + fp_mul(COS_Q, dx) - fp_mul(SIN_Q, dy);
    *gy = CENTER_Y + fp_mul(SIN_Q, dx) + fp_mul(COS_Q, dy);
}

static void draw_particle(uint16_t *band, int32_t band_y0, int32_t band_h,
                          const yahbs_rain_particle_t *p)
{
    int32_t w = sprite_w_q(p);
    int32_t h = sprite_h_q(p);
    if (w <= 0 || h <= 0) return;
    int32_t hx = w / 2, hy = h / 2;
    int32_t lx[4] = {p->x - hx, p->x + hx, p->x + hx, p->x - hx};
    int32_t ly[4] = {p->y - hy, p->y - hy, p->y + hy, p->y + hy};
    int32_t gx0 = 0x7fffffff, gy0 = 0x7fffffff;
    int32_t gx1 = -0x7fffffff, gy1 = -0x7fffffff;
    for (int i = 0; i < 4; i++) {
        int32_t gx, gy;
        local_to_global(lx[i], ly[i], &gx, &gy);
        if (gx < gx0) gx0 = gx;
        if (gx > gx1) gx1 = gx;
        if (gy < gy0) gy0 = gy;
        if (gy > gy1) gy1 = gy;
    }
    int32_t x0 = (gx0 >> 16) - 1, x1 = (gx1 >> 16) + 1;
    int32_t y0 = (gy0 >> 16) - 1, y1 = (gy1 >> 16) + 1;
    if (x0 < 0) x0 = 0;
    if (x1 >= STAGE_W) x1 = STAGE_W - 1;
    if (y0 < band_y0) y0 = band_y0;
    if (y1 >= band_y0 + band_h) y1 = band_y0 + band_h - 1;
    if (y0 < 0) y0 = 0;
    if (y1 >= STAGE_H) y1 = STAGE_H - 1;
    if (x0 > x1 || y0 > y1) return;

    for (int32_t y = y0; y <= y1; y++) {
        for (int32_t x = x0; x <= x1; x++) {
            int32_t gx = (x << 16) + 32768 - CENTER_X;
            int32_t gy = (y << 16) + 32768 - CENTER_Y;
            int32_t dxc = fp_mul(COS_Q, gx) + fp_mul(SIN_Q, gy);
            int32_t dyc = -fp_mul(SIN_Q, gx) + fp_mul(COS_Q, gy);
            int32_t dx = dxc + CW / 2 - p->x;
            int32_t dy = dyc + CH / 2 - p->y;
            if (dx < -hx || dx > hx || dy < -hy || dy > hy) continue;
            int64_t uu = ((int64_t)(dx + hx) * YAHBS_RAIN_FRAME_W) / w;
            int64_t vv = ((int64_t)(dy + hy) * YAHBS_RAIN_FRAME_H) / h;
            if (uu < 0) uu = 0;
            if (uu >= YAHBS_RAIN_FRAME_W) uu = YAHBS_RAIN_FRAME_W - 1;
            if (vv < 0) vv = 0;
            if (vv >= YAHBS_RAIN_FRAME_H) vv = YAHBS_RAIN_FRAME_H - 1;
            uint32_t a = yahbs_rain_frame_alpha[p->frame][vv][uu];
            a = a * p->alpha / 255u;
            if (!a) continue;
            uint16_t *dst = &band[(size_t)(y - band_y0) * STAGE_W + x];
            *dst = blend565(*dst, 0xFFFF, a);
        }
    }
}

void yahbs_rain_render_layer(uint16_t *band, int32_t band_y0, int32_t band_h,
                             uint8_t layer)
{
    if (!band || !s_active || layer > YAHBS_RAIN_LAYER_FG) return;
    if (band_y0 < 0) band_y0 = 0;
    if (band_y0 + band_h > STAGE_H) band_h = STAGE_H - band_y0;
    if (band_h <= 0) return;
    uint32_t base = layer == YAHBS_RAIN_LAYER_FG ? 0 : YAHBS_RAIN_FG_COUNT;
    uint32_t count = yahbs_rain_layer_count(layer);
    for (uint32_t i = 0; i < count; i++) {
        draw_particle(band, band_y0, band_h, &s_p[base + i]);
    }
}

