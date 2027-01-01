// main/air/air_image.c -- TJpgDec decoding and 320x240 canvas composition.
#include "air_image.h"
#include "tjpgd.h"

#include <string.h>

#ifndef AIR_IMAGE_HOST
#include "esp_log.h"
#include "lvgl.h"
static const char *TAG = "air_img";
#define IMG_LOGE(...) ESP_LOGE(TAG, __VA_ARGS__)
#else
#define IMG_LOGE(...) do { } while (0)
#endif

static _Alignas(4) uint8_t s_jpeg_pool[4096];
// The B192 pack uses 4-bit alpha RLE on all sprites. Store expanded alpha as
// nibbles (2 pixels/byte); the old byte-per-pixel buffer cost 20 KiB. The same
// buffer also holds expanded 1-bit body masks (max 2,592 B for B192 sprites).
#define AIR_MASK_BUF_BYTES ((192u * 108u) / 2u)
static uint8_t s_mask_bits[AIR_MASK_BUF_BYTES];

#define AIR_SOFT_MAX_W 192
// All sprite JPEGs are 4:4:4, so TJpgDec calls back in 8-row MCU stripes.
#define AIR_SOFT_MAX_H 8
static uint16_t s_soft_rows[AIR_SOFT_MAX_H][AIR_SOFT_MAX_W];
static uint16_t s_soft_prev[AIR_SOFT_MAX_W];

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
    int clip_h;
    uint32_t written;
    const uint8_t *alpha;
    int stripe_top;
    int stripe_rows;
    int decoded_bottom;
    int next_dy;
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
    if (!entry || entry->mask_len == 0) return false;
    if (entry->kind != AIR_IMG_BODY && entry->kind != AIR_IMG_FACE) return false;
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

bool air_alpha_expand(const air_pack_t *pack, uint16_t image_index,
                      uint8_t *out, size_t cap, int *out_w, int *out_h)
{
    if (!pack || !out) return false;
    const air_image_t *entry = air_image(pack, image_index);
    if (!entry || entry->mask_len == 0) return false;
    if (!(entry->flags & AIR_IMG_FLAG_ALPHA_RLE)) return false;
    const uint8_t bits = air_image_alpha_bits(entry);
    if (bits < 2 || bits > 8) return false;
    const int w = entry->w;
    const int h = entry->h;
    const size_t need = (size_t)w * (size_t)h;
    if (need == 0 || need > cap) return false;
    const uint32_t maxv = (1u << bits) - 1u;
    const uint8_t *p = pack->imgdata + entry->mask_off;
    const uint8_t *end = p + entry->mask_len;
    for (int y = 0; y < h; ++y) {
        uint32_t runs = 0;
        if (!rd_uvar(&p, end, &runs) || runs == 0 || runs > (uint32_t)w) return false;
        const uint8_t *lens_start = p;
        const uint8_t *lp = p;
        uint32_t total = 0;
        for (uint32_t r = 0; r < runs; ++r) {
            uint32_t run = 0;
            if (!rd_uvar(&lp, end, &run) || run == 0 ||
                total + run > (uint32_t)w) {
                return false;
            }
            total += run;
        }
        if (total != (uint32_t)w) return false;
        const size_t val_bytes = ((size_t)runs * bits + 7u) / 8u;
        if ((size_t)(end - lp) < val_bytes) return false;
        const uint8_t *vals = lp;
        p = lp + val_bytes;
        lp = lens_start;
        uint32_t x = 0;
        size_t bitpos = 0;
        for (uint32_t r = 0; r < runs; ++r) {
            uint32_t run = 0;
            if (!rd_uvar(&lp, end, &run)) return false;
            uint32_t v = 0;
            for (uint8_t b = 0; b < bits; ++b) {
                const uint8_t byte = vals[bitpos >> 3];
                const uint8_t bit = (uint8_t)((byte >> (7u - (bitpos & 7u))) & 1u);
                v = (v << 1) | bit;
                bitpos++;
            }
            const uint8_t a = (uint8_t)((v * 255u + maxv / 2u) / maxv);
            memset(out + (size_t)y * (size_t)w + x, a, run);
            x += run;
        }
        if (x != (uint32_t)w) return false;
    }
    if (out_w) *out_w = w;
    if (out_h) *out_h = h;
    return true;
}

// Expand 4-bit alpha RLE into packed nibbles (high nibble = even x). The
// public air_alpha_expand() keeps its byte-per-pixel contract for host tools;
// firmware rendering uses the packed form to keep static RAM low.
static bool alpha_expand_packed(const air_pack_t *pack, uint16_t image_index,
                                uint8_t *out, size_t cap, int *out_w, int *out_h)
{
    if (!pack || !out) return false;
    const air_image_t *entry = air_image(pack, image_index);
    if (!entry || entry->mask_len == 0) return false;
    if (!(entry->flags & AIR_IMG_FLAG_ALPHA_RLE)) return false;
    if (air_image_alpha_bits(entry) != 4) return false;
    const int w = entry->w;
    const int h = entry->h;
    const size_t need = ((size_t)w * (size_t)h + 1u) / 2u;
    if (need == 0 || need > cap) return false;
    memset(out, 0, need);
    const uint8_t *p = pack->imgdata + entry->mask_off;
    const uint8_t *end = p + entry->mask_len;
    for (int y = 0; y < h; ++y) {
        uint32_t runs = 0;
        if (!rd_uvar(&p, end, &runs) || runs == 0 || runs > (uint32_t)w) return false;
        const uint8_t *lens_start = p;
        const uint8_t *lp = p;
        uint32_t total = 0;
        for (uint32_t r = 0; r < runs; ++r) {
            uint32_t run = 0;
            if (!rd_uvar(&lp, end, &run) || run == 0 || total + run > (uint32_t)w) return false;
            total += run;
        }
        if (total != (uint32_t)w) return false;
        const size_t val_bytes = ((size_t)runs * 4u + 7u) / 8u;
        if ((size_t)(end - lp) < val_bytes) return false;
        const uint8_t *vals = lp;
        p = lp + val_bytes;
        lp = lens_start;
        uint32_t x = 0;
        size_t bitpos = 0;
        for (uint32_t r = 0; r < runs; ++r) {
            uint32_t run = 0;
            if (!rd_uvar(&lp, end, &run)) return false;
            uint8_t v = 0;
            for (uint8_t b = 0; b < 4; ++b) {
                const uint8_t byte = vals[bitpos >> 3];
                const uint8_t bit = (uint8_t)((byte >> (7u - (bitpos & 7u))) & 1u);
                v = (uint8_t)((v << 1) | bit);
                bitpos++;
            }
            for (uint32_t i = 0; i < run; ++i) {
                const uint32_t idx = (uint32_t)y * (uint32_t)w + x;
                if ((idx & 1u) == 0) out[idx >> 1] = (uint8_t)((out[idx >> 1] & 0x0Fu) | (v << 4));
                else out[idx >> 1] = (uint8_t)((out[idx >> 1] & 0xF0u) | (v & 0x0Fu));
                x++;
            }
        }
        if (x != (uint32_t)w) return false;
    }
    if (out_w) *out_w = w;
    if (out_h) *out_h = h;
    return true;
}

static inline uint8_t alpha_packed_px(const uint8_t *alpha, int w, int y, int x)
{
    const uint32_t idx = (uint32_t)y * (uint32_t)w + (uint32_t)x;
    const uint8_t byte = alpha[idx >> 1];
    const uint8_t v = (uint8_t)((idx & 1u) ? (byte & 0x0Fu) : (byte >> 4));
    return (uint8_t)((v * 255u + 7u) / 15u);
}

static inline uint32_t expand5(uint32_t v) { return (v << 3) | (v >> 2); }
static inline uint32_t expand6(uint32_t v) { return (v << 2) | (v >> 4); }

// Alpha-over composite into a standard LVGL RGB565 canvas pixel (R high, G
// mid, B low). `a` is opacity: 0 = keep dst (transparent), 255 = opaque fg.
// Foreground must be multiplied by `a`; adding straight fg + dst*(1-a) was
// the white-halo bug fixed in Stage 2.
static inline uint16_t blend_rgb565_over(uint32_t fr, uint32_t fg, uint32_t fb,
                                         uint16_t dst, uint32_t a)
{
    if (a == 0) return dst;
    if (a > 255u) a = 255u;
    const uint32_t dr5 = (dst >> 11) & 31u;
    const uint32_t dg6 = (dst >> 5) & 63u;
    const uint32_t db5 = dst & 31u;
    const uint32_t dr = expand5(dr5);
    const uint32_t dg = expand6(dg6);
    const uint32_t db = expand5(db5);
    const uint32_t ia = 255u - a;
    const uint32_t orv = (fr * a + dr * ia + 127u) / 255u;
    const uint32_t ogv = (fg * a + dg * ia + 127u) / 255u;
    const uint32_t obv = (fb * a + db * ia + 127u) / 255u;
    const uint32_t qr = (orv * 31u + 127u) / 255u;
    const uint32_t qg = (ogv * 63u + 127u) / 255u;
    const uint32_t qb = (obv * 31u + 127u) / 255u;
    return (uint16_t)((qr << 11) | (qg << 5) | qb);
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
        if (cy < 0 || cy >= ctx->canvas_h || cy >= ctx->clip_h) continue;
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

static uint32_t fixed_coord(int d, int src, int dst)
{
    uint32_t v = ((uint32_t)(2 * d + 1) * (uint32_t)src * 128u) /
                 (uint32_t)(2 * dst);
    v = v > 64u ? v - 64u : 0u;
    const uint32_t maxv = (uint32_t)(src - 1) * 128u;
    return v > maxv ? maxv : v;
}

static const uint16_t *soft_row_ptr(const decode_ctx_t *ctx, int y)
{
    if (y == ctx->stripe_top - 1) return s_soft_prev;
    const int row = y - ctx->stripe_top;
    if (row < 0 || row >= ctx->stripe_rows) return NULL;
    return s_soft_rows[row];
}

static bool emit_soft_rows(decode_ctx_t *ctx)
{
    while (ctx->next_dy < (int)ctx->dst_h) {
        const int dy = ctx->next_dy;
        const uint32_t yf = fixed_coord(dy, ctx->src_h, ctx->dst_h);
        const int y0 = (int)(yf >> 7);
        int y1 = y0 + 1;
        if (y1 >= (int)ctx->src_h) y1 = ctx->src_h - 1;
        if (y1 > ctx->decoded_bottom) break;
        const uint16_t *row0 = soft_row_ptr(ctx, y0);
        const uint16_t *row1 = soft_row_ptr(ctx, y1);
        if (!row0 || !row1) return false;
        const int fy = (int)(yf & 127u);
        const int wy0 = 128 - fy;
        const int wy1 = fy;
        const int cy = ctx->dst_y + dy;
        if (cy >= 0 && cy < ctx->canvas_h && cy < ctx->clip_h) {
            uint16_t *dst_row = ctx->canvas + (size_t)cy * AIR_ART_W;
            for (int dx = 0; dx < (int)ctx->dst_w; ++dx) {
                const int cx = ctx->dst_x + dx;
                if (cx < 0 || cx >= AIR_ART_W) continue;
                const uint32_t xf = fixed_coord(dx, ctx->src_w, ctx->dst_w);
                const int x0 = (int)(xf >> 7);
                int x1 = x0 + 1;
                if (x1 >= (int)ctx->src_w) x1 = ctx->src_w - 1;
                const int fx = (int)(xf & 127u);
                const uint32_t w00 = (uint32_t)(128 - fx) * (uint32_t)wy0;
                const uint32_t w01 = (uint32_t)fx * (uint32_t)wy0;
                const uint32_t w10 = (uint32_t)(128 - fx) * (uint32_t)wy1;
                const uint32_t w11 = (uint32_t)fx * (uint32_t)wy1;
                const uint8_t a00 = alpha_packed_px(ctx->alpha, (int)ctx->src_w, y0, x0);
                const uint8_t a01 = alpha_packed_px(ctx->alpha, (int)ctx->src_w, y0, x1);
                const uint8_t a10 = alpha_packed_px(ctx->alpha, (int)ctx->src_w, y1, x0);
                const uint8_t a11 = alpha_packed_px(ctx->alpha, (int)ctx->src_w, y1, x1);
                uint32_t a = (uint32_t)a00 * w00 +
                             (uint32_t)a01 * w01 +
                             (uint32_t)a10 * w10 +
                             (uint32_t)a11 * w11;
                a = (a + 8192u) >> 14;
                if (a == 0) continue;
                const uint16_t p00 = row0[x0], p01 = row0[x1];
                const uint16_t p10 = row1[x0], p11 = row1[x1];
                // TJpgDec JD_FORMAT=1 outputs BGR565: low 5 bits = R, high 5 = B.
                const uint32_t r5 = ((uint32_t)(p00 & 31u) * w00 +
                                     (uint32_t)(p01 & 31u) * w01 +
                                     (uint32_t)(p10 & 31u) * w10 +
                                     (uint32_t)(p11 & 31u) * w11 + 8192u) >> 14;
                const uint32_t g6 = ((uint32_t)((p00 >> 5) & 63u) * w00 +
                                     (uint32_t)((p01 >> 5) & 63u) * w01 +
                                     (uint32_t)((p10 >> 5) & 63u) * w10 +
                                     (uint32_t)((p11 >> 5) & 63u) * w11 + 8192u) >> 14;
                const uint32_t b5 = ((uint32_t)((p00 >> 11) & 31u) * w00 +
                                     (uint32_t)((p01 >> 11) & 31u) * w01 +
                                     (uint32_t)((p10 >> 11) & 31u) * w10 +
                                     (uint32_t)((p11 >> 11) & 31u) * w11 + 8192u) >> 14;
                dst_row[cx] = blend_rgb565_over(expand5(r5), expand6(g6), expand5(b5),
                                                dst_row[cx], a);
                ctx->written++;
            }
        }
        ctx->next_dy++;
    }
    return true;
}

static int decode_out_soft(JDEC *jd, void *bitmap, JRECT *rect)
{
    decode_ctx_t *ctx = (decode_ctx_t *)jd->device;
    if (ctx->src_w > AIR_SOFT_MAX_W) return 0;
    const int mcu_h = (int)jd->msy * 8;
    if (mcu_h < 1 || mcu_h > AIR_SOFT_MAX_H) return 0;
    uint32_t left = rect->left, right = rect->right;
    uint32_t top = rect->top, bottom = rect->bottom;
    if (left >= ctx->src_w || top >= ctx->src_h) return 1;
    if (right >= ctx->src_w) right = ctx->src_w - 1u;
    if (bottom >= ctx->src_h) bottom = ctx->src_h - 1u;
    const int stripe_top = (int)top;
    if (stripe_top != ctx->stripe_top) {
        ctx->stripe_top = stripe_top;
        int rows = (int)ctx->src_h - stripe_top;
        if (rows > mcu_h) rows = mcu_h;
        ctx->stripe_rows = rows;
        ctx->decoded_bottom = stripe_top - 1;
    }
    const uint16_t *src = (const uint16_t *)bitmap;
    const int block_w = (int)(right - left + 1u);
    for (uint32_t sy = top; sy <= bottom; ++sy) {
        const int row = (int)sy - ctx->stripe_top;
        if (row < 0 || row >= ctx->stripe_rows) continue;
        memcpy(&s_soft_rows[row][left],
               src + (size_t)(sy - top) * (size_t)block_w,
               (size_t)block_w * sizeof(uint16_t));
    }
    if ((int)right + 1 >= (int)ctx->src_w) {
        ctx->decoded_bottom = ctx->stripe_top + ctx->stripe_rows - 1;
        if (!emit_soft_rows(ctx)) return 0;
        if (ctx->stripe_rows > 0) {
            memcpy(s_soft_prev, s_soft_rows[ctx->stripe_rows - 1],
                   (size_t)ctx->src_w * sizeof(uint16_t));
        }
    }
    return 1;
}

static void fill_rect(uint16_t *canvas, int x, int y, int w, int h, uint16_t color)
{
    for (int yy = y; yy < y + h; ++yy) {
        if (yy < 0 || yy >= AIR_CANVAS_H) continue;
        uint16_t *row = canvas + (size_t)yy * AIR_CANVAS_W;
        for (int xx = x; xx < x + w; ++xx) {
            if (xx >= 0 && xx < AIR_CANVAS_W) row[xx] = color;
        }
    }
}

static bool decode_index(air_canvas_t *img, const air_pack_t *pack, uint32_t index,
                         int dst_x, int dst_y, int dst_w, int dst_h, bool use_mask,
                         int clip_h)
{
    if (!img || !img->pixels || !pack) return false;
    const air_image_t *entry = air_image(pack, index);
    if (!entry) return false;
    if (dst_w <= 0 || dst_h <= 0) return false;
    const bool soft_alpha = (entry->flags & AIR_IMG_FLAG_ALPHA_RLE) && entry->mask_len > 0;
    if (soft_alpha) {
        if (!use_mask) return false;
        if (entry->w > AIR_SOFT_MAX_W) {
            IMG_LOGE("soft alpha image too wide index=%u", (unsigned)index);
            return false;
        }
        int mw = 0, mh = 0;
        if (air_image_alpha_bits(entry) != 4 ||
            !alpha_expand_packed(pack, (uint16_t)index, s_mask_bits, sizeof(s_mask_bits),
                                 &mw, &mh)) {
            IMG_LOGE("alpha expand failed index=%u", (unsigned)index);
            return false;
        }
        if (mw != entry->w || mh != entry->h) return false;
        decode_ctx_t ctx = {
            .jpeg = pack->imgdata + entry->off,
            .len = entry->len,
            .pos = 0,
            .canvas = img->pixels,
            .dst_x = dst_x,
            .dst_y = dst_y,
            .src_w = entry->w,
            .src_h = entry->h,
            .dst_w = (uint16_t)dst_w,
            .dst_h = (uint16_t)dst_h,
            .canvas_h = img->canvas_h,
            .clip_h = clip_h > img->canvas_h ? img->canvas_h : clip_h,
            .written = 0,
            .alpha = s_mask_bits,
            .stripe_top = -1,
            .stripe_rows = 0,
            .decoded_bottom = -1,
            .next_dy = 0,
        };
        JDEC jd;
        const JRESULT prep = jd_prepare(&jd, decode_in, s_jpeg_pool, sizeof(s_jpeg_pool), &ctx);
        if (prep != JDR_OK) {
            IMG_LOGE("JPEG parse failed %d index=%u", (int)prep, (unsigned)index);
            return false;
        }
        if (jd.width != entry->w || jd.height != entry->h) {
            IMG_LOGE("JPEG size mismatch %ux%u != %ux%u", (unsigned)jd.width,
                     (unsigned)jd.height, (unsigned)entry->w, (unsigned)entry->h);
            return false;
        }
        const JRESULT res = jd_decomp(&jd, decode_out_soft, 0);
        if (res != JDR_OK) {
            IMG_LOGE("JPEG decode failed %d index=%u", (int)res, (unsigned)index);
            return false;
        }
        return ctx.next_dy == dst_h;
    }
    const uint8_t *mask = NULL;
    if (use_mask && entry->mask_len > 0) {
        int mw = 0, mh = 0;
        if (!air_mask_expand(pack, (uint16_t)index, s_mask_bits, sizeof(s_mask_bits), &mw, &mh)) {
            IMG_LOGE("mask expand failed index=%u", (unsigned)index);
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
        .clip_h = clip_h > img->canvas_h ? img->canvas_h : clip_h,
        .written = 0,
    };
    JDEC jd;
    const JRESULT prep = jd_prepare(&jd, decode_in, s_jpeg_pool, sizeof(s_jpeg_pool), &ctx);
    if (prep != JDR_OK) {
        IMG_LOGE("JPEG parse failed %d index=%u", (int)prep, (unsigned)index);
        return false;
    }
    if (jd.width != entry->w || jd.height != entry->h) {
        IMG_LOGE("JPEG size mismatch %ux%u != %ux%u", (unsigned)jd.width, (unsigned)jd.height,
                 (unsigned)entry->w, (unsigned)entry->h);
        return false;
    }
    const JRESULT res = jd_decomp(&jd, decode_out, 0);
    if (res != JDR_OK) {
        IMG_LOGE("JPEG decode failed %d index=%u", (int)res, (unsigned)index);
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

static bool draw_cover(air_canvas_t *img, const air_pack_t *pack, uint16_t index,
                       int dst_x, int dst_y, int max_w, int max_h, int clip_h)
{
    const air_image_t *entry = air_image(pack, index);
    if (!entry) return false;
    int dw = entry->w, dh = entry->h;
    if (dw * max_h > dh * max_w) { dw = max_w; dh = entry->h * max_w / entry->w; }
    else { dh = max_h; dw = entry->w * max_h / entry->h; }
    if (dw < 1) dw = 1;
    if (dh < 1) dh = 1;
    const int dx = dst_x + (max_w - dw) / 2;
    const int dy = dst_y + (max_h - dh) / 2;
    return decode_index(img, pack, index, dx, dy, dw, dh, false, clip_h);
}

static bool draw_background(air_canvas_t *img, const air_pack_t *pack, uint16_t bg)
{
    air_image_clear(img);
    if (bg == AIR_NONE16) return true;
    if (!draw_cover(img, pack, bg, 0, 0, AIR_ART_W, AIR_ART_H, AIR_ART_H)) {
        fill_rect(img->pixels, 0, 0, AIR_CANVAS_W, AIR_CANVAS_H, 0);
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
    for (uint8_t i = 0; i < pic->count && i < AIR_MAX_SPRITES; ++i) {
        const air_sprite_t *sp = air_sprite(pack, pic->sprites[i]);
        if (!sp || sp->opacity == 0) continue;
        if (sp->body_img != AIR_NONE16) {
            const air_image_t *body = air_image(pack, sp->body_img);
            /* Pack art is stored at meta.art_w x art_h; stage canvas is 320x180. */
            const int aw = pack->meta.art_w > 0 ? (int)pack->meta.art_w : AIR_ART_W;
            const int ah = pack->meta.art_h > 0 ? (int)pack->meta.art_h : AIR_ART_H;
            const int dx = ((int)sp->bx * AIR_ART_W + aw / 2) / aw;
            const int dy = ((int)sp->by * AIR_ART_H + ah / 2) / ah;
            const int dw = body ? (int)(((int)body->w * AIR_ART_W + aw / 2) / aw) : 0;
            const int dh = body ? (int)(((int)body->h * AIR_ART_H + ah / 2) / ah) : 0;
            if (!body || !decode_index(img, pack, sp->body_img, dx, dy,
                                       dw, dh, true, AIR_ART_H)) {
                (void)draw_background(img, pack, pic->bg);
                air_image_invalidate(img);
                return false;
            }
        }
        if (sp->face_img != AIR_NONE16) {
            if (!decode_index(img, pack, sp->face_img, sp->fx, sp->fy,
                              sp->fw, sp->fh, true, AIR_ART_H)) {
                (void)draw_background(img, pack, pic->bg);
                air_image_invalidate(img);
                return false;
            }
        }
    }
    air_image_invalidate(img);
    return true;
}

bool air_image_stage(air_canvas_t *img, const air_pack_t *pack, uint16_t image_index)
{
    if (!img || !pack) return false;
    air_image_clear(img);
    if (!draw_cover(img, pack, image_index, 0, 0, AIR_ART_W, AIR_ART_H, AIR_ART_H)) {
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
    if (!draw_cover(img, pack, image_index, 0, 0, AIR_ART_W, AIR_ART_H, AIR_ART_H)) {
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
    if (!draw_cover(img, pack, image_index, 0, 30, AIR_ART_W, AIR_ART_H, 210)) {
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
    if (entry->mask_len > 0) {
        int w = 0, h = 0;
        if (entry->flags & AIR_IMG_FLAG_ALPHA_RLE) {
            if (air_image_alpha_bits(entry) != 4 ||
                !alpha_expand_packed(pack, image_index, s_mask_bits, sizeof(s_mask_bits),
                                     &w, &h)) {
                return false;
            }
        } else if (!air_mask_expand(pack, image_index, s_mask_bits,
                                    sizeof(s_mask_bits), &w, &h)) {
            return false;
        }
        if (w != entry->w || h != entry->h) return false;
    }
    if (entry->len < 4) return false;
    decode_ctx_t ctx = { .jpeg = pack->imgdata + entry->off, .len = entry->len, .pos = 0 };
    JDEC jd;
    if (jd_prepare(&jd, decode_in, s_jpeg_pool, sizeof(s_jpeg_pool), &ctx) != JDR_OK) return false;
    return jd.width == entry->w && jd.height == entry->h;
}

#ifdef AIR_IMAGE_HOST
bool air_image_host_sprite_test(air_canvas_t *img, const air_pack_t *pack, uint16_t image_index)
{
    if (!img || !pack) return false;
    const air_image_t *entry = air_image(pack, image_index);
    if (!entry) return false;
    const int aw = pack->meta.art_w > 0 ? (int)pack->meta.art_w : AIR_ART_W;
    const int ah = pack->meta.art_h > 0 ? (int)pack->meta.art_h : AIR_ART_H;
    const int dw = ((int)entry->w * AIR_ART_W + aw / 2) / aw;
    const int dh = ((int)entry->h * AIR_ART_H + ah / 2) / ah;
    air_image_clear(img);
    return decode_index(img, pack, image_index, 0, 0, dw, dh, true, AIR_ART_H);
}

bool air_alpha_expand_packed_host(const air_pack_t *pack, uint16_t image_index,
                                  uint8_t *out, size_t cap, int *out_w, int *out_h)
{
    return alpha_expand_packed(pack, image_index, out, cap, out_w, out_h);
}

uint16_t air_image_host_blend_rgb565(uint16_t fg, uint16_t bg, uint8_t alpha)
{
    const uint32_t fr = expand5((fg >> 11) & 31u);
    const uint32_t fg8 = expand6((fg >> 5) & 63u);
    const uint32_t fb = expand5(fg & 31u);
    return blend_rgb565_over(fr, fg8, fb, bg, alpha);
}
#endif
