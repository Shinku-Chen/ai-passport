// main/air/air_image.c —— TJpgDec 解码与 320x240 画布合成。
#include "air_image.h"
#include "tjpgd.h"

#include <stdio.h>
#include <string.h>

#ifndef AIR_IMAGE_HOST
#include "esp_log.h"
#include "lvgl.h"
static const char *TAG = "air_img";
#define IMG_LOGE(...) ESP_LOGE(TAG, __VA_ARGS__)
#else
#define IMG_LOGE(...) do { } while (0)
#endif

// TJpgDec 工作区。默认优化等级下 4 KB 足够；放静态区，不占任务栈。
static _Alignas(4) uint8_t s_jpeg_pool[4096];
static uint8_t s_mask_bits[8192];

typedef struct {
    const uint8_t *jpeg;
    uint32_t len;
    uint32_t pos;
    uint16_t *canvas;
    const uint8_t *mask;
    int dst_x;
    int dst_y;
    uint16_t src_w;
    uint16_t src_h;
    uint16_t dst_w;
    uint16_t dst_h;
    int canvas_h;
    uint32_t written;
} decode_ctx_t;

static bool rd_uvar(const uint8_t **pp, const uint8_t *end, uint32_t *out)
{
    const uint8_t *p = *pp;
    uint32_t v = 0;
    uint32_t shift = 0;
    for (int i = 0; i < 5; ++i) {
        if (p >= end) return false;
        const uint8_t b = *p++;
        v |= (uint32_t)(b & 0x7Fu) << shift;
        if (!(b & 0x80u)) {
            *pp = p;
            *out = v;
            return true;
        }
        shift += 7;
    }
    return false;
}

bool air_mask_expand(const air_pack_t *pack, uint16_t image_index,
                        uint8_t *out, size_t cap, int *out_w, int *out_h)
{
    if (!pack || !out) return false;
    const air_image_t *entry = air_image(pack, image_index);
    if (!entry || entry->kind != AIR_IMG_SPRITE || entry->mask_len == 0) return false;
    const int w = entry->w;
    const int h = entry->h;
    const size_t stride = ((size_t)w + 7u) / 8u;
    const size_t need = stride * (size_t)h;
    if (need == 0 || need > cap) return false;
    memset(out, 0, need);
    const uint8_t *p = pack->imgdata + entry->mask_off;
    const uint8_t *end = p + entry->mask_len;
    for (int y = 0; y < h; ++y) {
        uint32_t runs = 0;
        if (!rd_uvar(&p, end, &runs) || runs > (uint32_t)w + 1u) return false;
        int x = 0;
        bool opaque = false;
        for (uint32_t r = 0; r < runs; ++r) {
            uint32_t run = 0;
            if (!rd_uvar(&p, end, &run)) return false;
            if (run > (uint32_t)w || x + (int)run > w) return false;
            if (opaque) {
                for (uint32_t i = 0; i < run; ++i) {
                    const int bx = x + (int)i;
                    out[(size_t)y * stride + (size_t)bx / 8u] |=
                        (uint8_t)(1u << (7u - (bx & 7)));
                }
            }
            x += (int)run;
            opaque = !opaque;
        }
        if (x != w) return false;
    }
    if (out_w) *out_w = w;
    if (out_h) *out_h = h;
    return true;
}

static size_t decode_in(JDEC *jd, uint8_t *buff, size_t nbyte)
{
    decode_ctx_t *ctx = (decode_ctx_t *)jd->device;
    const size_t left = ctx->pos < ctx->len ? (size_t)(ctx->len - ctx->pos) : 0;
    const size_t take = nbyte < left ? nbyte : left;
    if (buff && take) memcpy(buff, ctx->jpeg + ctx->pos, take);
    ctx->pos += (uint32_t)take;
    return take;
}

static void span(uint32_t s0, uint32_t s1, uint32_t src, uint32_t dst,
                 uint32_t *d0, uint32_t *d1)
{
    *d0 = (s0 * dst + src - 1u) / src;
    *d1 = (s1 * dst + src - 1u) / src;
}

static int decode_out(JDEC *jd, void *bitmap, JRECT *rect)
{
    decode_ctx_t *ctx = (decode_ctx_t *)jd->device;
    const uint16_t *src = (const uint16_t *)bitmap;
    uint32_t left = rect->left, right = rect->right;
    uint32_t top = rect->top, bottom = rect->bottom;
    if (left >= ctx->src_w || top >= ctx->src_h) return 1;
    if (right >= ctx->src_w) right = ctx->src_w - 1u;
    if (bottom >= ctx->src_h) bottom = ctx->src_h - 1u;
    const uint32_t block_w = right - left + 1u;
    const uint32_t stride = ((uint32_t)ctx->src_w + 7u) / 8u;
    uint32_t dx0, dx1, dy0, dy1;
    span(left, right + 1u, ctx->src_w, ctx->dst_w, &dx0, &dx1);
    span(top, bottom + 1u, ctx->src_h, ctx->dst_h, &dy0, &dy1);
    for (uint32_t dy = dy0; dy < dy1; ++dy) {
        const int cy = ctx->dst_y + (int)dy;
        if (cy < 0 || cy >= ctx->canvas_h) continue;
        const uint32_t sy = (uint32_t)(((uint64_t)dy * ctx->src_h) / ctx->dst_h);
        const uint16_t *src_row = src + (size_t)(sy - top) * block_w;
        const uint8_t *mask_row = ctx->mask ? ctx->mask + (size_t)sy * stride : NULL;
        uint16_t *dst_row = ctx->canvas + (size_t)cy * AIR_ART_W;
        for (uint32_t dx = dx0; dx < dx1; ++dx) {
            const int cx = ctx->dst_x + (int)dx;
            if (cx < 0 || cx >= AIR_ART_W) continue;
            const uint32_t sx = (uint32_t)(((uint64_t)dx * ctx->src_w) / ctx->dst_w);
            if (mask_row) {
                const uint8_t bit = (uint8_t)(0x80u >> (sx & 7u));
                if (!(mask_row[sx >> 3] & bit)) continue;
            }
            const uint16_t px = src_row[sx - left];
            const uint16_t r = (uint16_t)((px >> 11) & 0x1Fu);
            const uint16_t b = (uint16_t)(px & 0x1Fu);
            dst_row[cx] = (uint16_t)((px & 0x07E0u) | (b << 11) | r);
            ctx->written++;
        }
    }
    return 1;
}

static void fill_rect(uint16_t *canvas, int x, int y, int w, int h, uint16_t color)
{
    for (int yy = y; yy < y + h; ++yy) {
        if (yy < 0 || yy >= AIR_CANVAS_H) continue;
        uint16_t *row = canvas + (size_t)yy * AIR_ART_W;
        for (int xx = x; xx < x + w; ++xx) {
            if (xx >= 0 && xx < AIR_ART_W) row[xx] = color;
        }
    }
}

static bool decode_index(air_canvas_t *img, const air_pack_t *pack, uint32_t index,
                         int dst_x, int dst_y, int dst_w, int dst_h, bool use_mask)
{
    if (!img || !img->pixels || !pack) return false;
    const air_image_t *entry = air_image(pack, index);
    if (!entry) return false;
    if (dst_w <= 0 || dst_h <= 0) return false;
    const uint8_t *mask = NULL;
    if (use_mask && entry->kind == AIR_IMG_SPRITE) {
        int mw = 0, mh = 0;
        if (!air_mask_expand(pack, index, s_mask_bits, sizeof(s_mask_bits), &mw, &mh)) {
            IMG_LOGE("遮罩展开失败 index=%u", (unsigned)index);
            return false;
        }
        if (mw != entry->w || mh != entry->h) return false;
        mask = s_mask_bits;
    }
    decode_ctx_t ctx = {
        .jpeg = pack->imgdata + entry->off,
        .len = entry->len,
        .pos = 0,
        .canvas = img->pixels,
        .mask = mask,
        .dst_x = dst_x,
        .dst_y = dst_y,
        .src_w = entry->w,
        .src_h = entry->h,
        .dst_w = (uint16_t)dst_w,
        .dst_h = (uint16_t)dst_h,
        .canvas_h = img->canvas_h,
        .written = 0,
    };
    JDEC jd;
    const JRESULT prep = jd_prepare(&jd, decode_in, s_jpeg_pool, sizeof(s_jpeg_pool), &ctx);
    if (prep != JDR_OK) {
        IMG_LOGE("JPEG 解析失败 %d index=%u", (int)prep, (unsigned)index);
        return false;
    }
    if (jd.width != entry->w || jd.height != entry->h) {
        IMG_LOGE("JPEG 尺寸不符 %ux%u != %ux%u", (unsigned)jd.width, (unsigned)jd.height,
                 (unsigned)entry->w, (unsigned)entry->h);
        return false;
    }
    const JRESULT res = jd_decomp(&jd, decode_out, 0);
    if (res != JDR_OK) {
        IMG_LOGE("JPEG 解码失败 %d index=%u", (int)res, (unsigned)index);
        return false;
    }
    return ctx.written > 0;
}


bool air_image_bind(air_canvas_t *img, uint16_t *pixels)
{
    if (!img || !pixels) return false;
    img->canvas = NULL;
    img->pixels = pixels;
    img->canvas_h = AIR_CANVAS_H;
    return true;
}
#ifndef AIR_IMAGE_HOST
bool air_image_init(air_canvas_t *img, struct _lv_obj_t *parent, uint16_t *pixels)
{
    if (!img || !parent || !pixels) return false;
    if (!air_image_bind(img, pixels)) return false;
    img->canvas = lv_canvas_create(parent);
    if (!img->canvas) return false;
    lv_canvas_set_buffer(img->canvas, pixels, AIR_CANVAS_W, AIR_CANVAS_H, LV_COLOR_FORMAT_RGB565);
    lv_image_set_align(img->canvas, LV_IMAGE_ALIGN_TOP_LEFT);
    lv_obj_set_pos(img->canvas, 0, 0);
    lv_obj_set_size(img->canvas, AIR_CANVAS_W, AIR_CANVAS_H);
    lv_obj_remove_flag(img->canvas, LV_OBJ_FLAG_SCROLLABLE);
    return true;
}
#endif
void air_image_clear(air_canvas_t *img)
{
    if (!img || !img->pixels) return;
    memset(img->pixels, 0, (size_t)AIR_CANVAS_W * AIR_CANVAS_H * 2u);
    air_image_invalidate(img);
}
void air_image_invalidate(air_canvas_t *img)
{
#ifndef AIR_IMAGE_HOST
    if (img && img->canvas) lv_obj_invalidate(img->canvas);
#else
    (void)img;
#endif
}
static bool draw_background(air_canvas_t *img, const air_pack_t *pack, uint16_t bg)
{
    air_image_clear(img);
    if (bg == 0) return true;
    const air_image_t *entry = air_image(pack, (uint16_t)(bg - 1u));
    if (!entry) return false;
    const uint32_t index = (uint32_t)(entry - (const air_image_t *)pack->images);
    int dw = entry->w, dh = entry->h;
    if (dw * AIR_ART_H > dh * AIR_ART_W) { dw = AIR_ART_W; dh = entry->h * AIR_ART_W / entry->w; }
    else { dh = AIR_ART_H; dw = entry->w * AIR_ART_H / entry->h; }
    const int dx = (AIR_ART_W - dw) / 2;
    if (!decode_index(img, pack, index, dx, 0, dw, dh, false)) {
        fill_rect(img->pixels, 0, 0, AIR_CANVAS_W, AIR_CANVAS_H, 0);
        air_image_invalidate(img);
        return false;
    }
    return true;
}

bool air_image_scene(air_canvas_t *img, const air_pack_t *pack, uint16_t picture_index)
{
    if (!img || !pack) return false;
    const air_picture_t *pic = air_picture(pack, picture_index);
    if (!pic) { air_image_clear(img); return false; }
    if (!draw_background(img, pack, pic->bg)) {
        air_image_invalidate(img);
        return false;
    }
    for (uint8_t i = 0; i < pic->sprite_count && i < AIR_MAX_SPRITES; ++i) {
        const air_sprite_t *sp = &pic->sprites[i];
        if (sp->image == AIR_NONE16) continue;
        if (!decode_index(img, pack, sp->image, sp->x, sp->y, sp->w, sp->h, true)) {
            (void)draw_background(img, pack, pic->bg);
            air_image_invalidate(img);
            return false;
        }
    }
    air_image_invalidate(img);
    return true;
}

bool air_image_stage(air_canvas_t *img, const air_pack_t *pack, uint16_t image_index)
{
    if (!img || !pack) return false;
    air_image_clear(img);
    const air_image_t *entry = air_image(pack, image_index);
    if (!entry) return false;
    int dw = entry->w, dh = entry->h;
    if (dw * AIR_ART_H > dh * AIR_ART_W) { dw = AIR_ART_W; dh = entry->h * AIR_ART_W / entry->w; }
    else { dh = AIR_ART_H; dw = entry->w * AIR_ART_H / entry->h; }
    const int dx = (AIR_ART_W - dw) / 2;
    if (!decode_index(img, pack, image_index, dx, 0, dw, dh, false)) {
        fill_rect(img->pixels, 0, 0, AIR_CANVAS_W, AIR_CANVAS_H, 0);
        air_image_invalidate(img);
        return false;
    }
    air_image_invalidate(img);
    return true;
}

bool air_image_cg(air_canvas_t *img, const air_pack_t *pack, uint16_t image_index)
{
    if (!img || !pack) return false;
    air_image_clear(img);
    const air_image_t *entry = air_image(pack, image_index);
    if (!entry) return false;
    int dw = entry->w, dh = entry->h;
    if (dw * AIR_CANVAS_H > dh * AIR_CANVAS_W) { dh = AIR_CANVAS_H; dw = entry->w * AIR_CANVAS_H / entry->h; }
    else { dw = AIR_CANVAS_W; dh = entry->h * AIR_CANVAS_W / entry->w; }
    const int dx = (AIR_CANVAS_W - dw) / 2;
    const int dy = (AIR_CANVAS_H - dh) / 2;
    if (!decode_index(img, pack, image_index, dx, dy, dw, dh, false)) {
        fill_rect(img->pixels, 0, 0, AIR_CANVAS_W, AIR_CANVAS_H, 0);
        air_image_invalidate(img);
        return false;
    }
    air_image_invalidate(img);
    return true;
}

bool air_image_op(air_canvas_t *img, const air_pack_t *pack, uint16_t image_index)
{
    if (!img || !pack) return false;
    air_image_clear(img);
    const air_image_t *entry = air_image(pack, image_index);
    if (!entry) return false;
    int dw = entry->w, dh = entry->h;
    if (dw * AIR_ART_H > dh * AIR_ART_W) { dw = AIR_ART_W; dh = entry->h * AIR_ART_W / entry->w; }
    else { dh = AIR_ART_H; dw = entry->w * AIR_ART_H / entry->h; }
    const int dx = (AIR_ART_W - dw) / 2;
    const int dy = 30 + (AIR_ART_H - dh) / 2;
    if (!decode_index(img, pack, image_index, dx, dy, dw, dh, false)) {
        fill_rect(img->pixels, 0, 0, AIR_CANVAS_W, AIR_CANVAS_H, 0);
        air_image_invalidate(img);
        return false;
    }
    air_image_invalidate(img);
    return true;
}

bool air_image_probe(const air_pack_t *pack, uint16_t image_index)
{
    if (!pack) return false;
    const air_image_t *entry = air_image(pack, image_index);
    if (!entry) return false;
    if (entry->kind == AIR_IMG_SPRITE) {
        int w = 0, h = 0;
        if (!air_mask_expand(pack, image_index, s_mask_bits, sizeof(s_mask_bits), &w, &h)) return false;
    }
    if (entry->len < 4) return false;
    decode_ctx_t ctx = { .jpeg = pack->imgdata + entry->off, .len = entry->len, .pos = 0 };
    JDEC jd;
    if (jd_prepare(&jd, decode_in, s_jpeg_pool, sizeof(s_jpeg_pool), &ctx) != JDR_OK) return false;
    return jd.width == entry->w && jd.height == entry->h;
}
