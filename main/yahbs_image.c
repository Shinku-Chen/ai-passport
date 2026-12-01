// main/yahbs_image.c —— TJpgDec 逐 MCU 输出到 20 行条带；alpha 为 4bit RLE。
#include "yahbs_image.h"

#include "esp_log.h"
#include "sdkconfig.h"
#include <string.h>

#if !defined(CONFIG_JD_FORMAT) || CONFIG_JD_FORMAT != 1
#error "yahbs needs CONFIG_JD_FORMAT_RGB565 and CONFIG_JD_USE_ROM=n"
#endif
#include "tjpgd.h"

static const char *TAG = "yahbs_img";

#define STRIP_H YAHBS_STRIP_H
#define MAX_W YAHBS_STAGE_W

typedef struct {
    const uint8_t *data;
    uint32_t len;
    uint32_t pos;
    uint16_t *dst;
    uint16_t dst_w;
    uint16_t dst_h;
} jctx_t;

static _Alignas(4) uint8_t s_pool[4096];
static uint16_t s_scratch[MAX_W * STRIP_H];
static uint8_t s_alpha[YAHBS_FIG_W * STRIP_H];

static size_t in_cb(JDEC *jd, uint8_t *buf, size_t nbyte)
{
    jctx_t *c = (jctx_t *)jd->device;
    size_t left = c->pos < c->len ? (size_t)(c->len - c->pos) : 0;
    size_t take = nbyte < left ? nbyte : left;
    if (take && buf) memcpy(buf, c->data + c->pos, take);
    c->pos += (uint32_t)take;
    return take;
}

static int out_cb(JDEC *jd, void *bitmap, JRECT *rect)
{
    jctx_t *c = (jctx_t *)jd->device;
    const uint16_t *src = (const uint16_t *)bitmap;
    int rw = rect->right - rect->left + 1;
    int rh = rect->bottom - rect->top + 1;
    if (rect->left + rw > c->dst_w || rect->top >= c->dst_h) return 0;
    for (int y = 0; y < rh; y++) {
        int dy = rect->top + y;
        if (dy >= c->dst_h) break;
        memcpy(c->dst + (size_t)dy * c->dst_w + rect->left,
               src + (size_t)y * rw, (size_t)rw * sizeof(uint16_t));
    }
    return 1;
}

bool yahbs_image_open(const yahbs_asset_t *asset, yahbs_image_t *img)
{
    if (!asset || !img || asset->strip_count == 0) return false;
    const uint8_t *d = yahbs_pack_media(asset);
    if (!d || asset->data_len < 8) return false;
    if (d[0] != 0x53 || d[1] != 0x54 || d[2] != STRIP_H || d[3] != asset->strip_count ||
        (uint16_t)(d[4] | (d[5] << 8)) != asset->w ||
        (uint16_t)(d[6] | (d[7] << 8)) != asset->h) {
        return false;
    }
    img->data = d;
    img->len = asset->data_len;
    img->w = asset->w;
    img->h = asset->h;
    img->strip_h = STRIP_H;
    img->strip_count = asset->strip_count;
    img->alpha = asset->kind == YAHBS_KIND_FIGURE;
    return true;
}

bool yahbs_image_strip(const yahbs_image_t *img, uint32_t strip, yahbs_strip_t *out)
{
    if (!img || !out || strip >= img->strip_count) return false;
    const uint8_t *r = img->data + 8 + 16 * strip;
    out->c_off = (uint32_t)r[0] | ((uint32_t)r[1] << 8) | ((uint32_t)r[2] << 16) |
                 ((uint32_t)r[3] << 24);
    out->c_len = (uint16_t)(r[4] | (r[5] << 8));
    out->a_off = (uint32_t)r[6] | ((uint32_t)r[7] << 8) | ((uint32_t)r[8] << 16) |
                 ((uint32_t)r[9] << 24);
    out->a_len = (uint16_t)(r[10] | (r[11] << 8));
    out->rows = r[12];
    out->strip = strip;
    if (out->c_off > img->len || out->c_len > img->len - out->c_off ||
        out->rows == 0 || out->rows > STRIP_H || out->c_len < 4) {
        return false;
    }
    if (img->alpha &&
        (out->a_len == 0 || out->a_off > img->len ||
         out->a_len > img->len - out->a_off)) {
        return false;
    }
    return true;
}

static bool decode_color_strip(const yahbs_image_t *img, uint32_t strip,
                               uint16_t *dst, uint16_t dst_w, uint16_t *rows)
{
    yahbs_strip_t st;
    if (!yahbs_image_strip(img, strip, &st) || dst_w < img->w) return false;
    memset(dst, 0, (size_t)dst_w * st.rows * sizeof(uint16_t));
    JDEC jd;
    jctx_t ctx = {.data = img->data + st.c_off, .len = st.c_len, .pos = 0,
                  .dst = dst, .dst_w = dst_w, .dst_h = st.rows};
    JRESULT r = jd_prepare(&jd, in_cb, s_pool, sizeof(s_pool), &ctx);
    if (r != JDR_OK) {
        ESP_LOGW(TAG, "jd_prepare strip %u: %d", (unsigned)strip, (int)r);
        return false;
    }
    r = jd_decomp(&jd, out_cb, 0);
    if (r != JDR_OK) {
        ESP_LOGW(TAG, "jd_decomp strip %u: %d", (unsigned)strip, (int)r);
        return false;
    }
    if (jd.width != img->w || jd.height != st.rows) {
        ESP_LOGW(TAG, "strip %u dims %ux%u != %ux%u", (unsigned)strip,
                 (unsigned)jd.width, (unsigned)jd.height,
                 (unsigned)img->w, (unsigned)st.rows);
        return false;
    }
    if (rows) *rows = st.rows;
    return true;
}

bool yahbs_image_decode_color(const yahbs_image_t *img, uint32_t strip,
                              uint16_t *dst, uint16_t dst_w, uint16_t *rows)
{
    return decode_color_strip(img, strip, dst, dst_w, rows);
}

bool yahbs_image_decode_alpha(const yahbs_image_t *img, uint32_t strip,
                              uint8_t *dst, uint16_t dst_w, uint16_t *rows)
{
    yahbs_strip_t st;
    if (!img || !img->alpha || !dst || !yahbs_image_strip(img, strip, &st) ||
        dst_w < img->w) {
        return false;
    }
    const uint8_t *rle = img->data + st.a_off;
    uint32_t i = 0;
    for (uint16_t y = 0; y < st.rows; y++) {
        uint16_t x = 0;
        while (x < img->w) {
            if (i + 1 >= st.a_len) return false;
            uint8_t cnt = rle[i];
            uint8_t val = rle[i + 1];
            i += 2;
            if (cnt == 0 || val > 15 || (uint32_t)x + cnt > img->w) return false;
            memset(dst + (size_t)y * dst_w + x, val, cnt);
            x = (uint16_t)(x + cnt);
        }
    }
    if (i != st.a_len) return false;
    if (rows) *rows = st.rows;
    return true;
}

bool yahbs_image_validate_fast(const yahbs_image_t *img)
{
    if (!img) return false;
    for (uint32_t i = 0; i < img->strip_count; i++) {
        yahbs_strip_t st;
        if (!yahbs_image_strip(img, i, &st)) return false;
        jctx_t ctx = {.data = img->data + st.c_off, .len = st.c_len, .pos = 0,
                      .dst = s_scratch, .dst_w = img->w, .dst_h = st.rows};
        JDEC jd;
        if (jd_prepare(&jd, in_cb, s_pool, sizeof(s_pool), &ctx) != JDR_OK)
            return false;
        if (jd.width != img->w || jd.height != st.rows) return false;
        if (img->alpha) {
            uint16_t rows = 0;
            if (!yahbs_image_decode_alpha(img, i, s_alpha, img->w, &rows) ||
                rows != st.rows) return false;
        }
    }
    return true;
}

bool yahbs_image_validate(const yahbs_image_t *img)
{
    if (!img) return false;
    for (uint32_t i = 0; i < img->strip_count; i++) {
        yahbs_strip_t st;
        if (!yahbs_image_strip(img, i, &st)) return false;
        uint16_t rows = 0;
        if (!decode_color_strip(img, i, s_scratch, img->w, &rows) || rows != st.rows) {
            return false;
        }
        if (img->alpha) {
            if (!yahbs_image_decode_alpha(img, i, s_alpha, img->w, &rows) ||
                rows != st.rows) {
                return false;
            }
        }
    }
    return true;
}

bool yahbs_thumb_view(const yahbs_asset_t *asset, const uint16_t **pixels)
{
    if (!asset || !pixels || asset->kind != YAHBS_KIND_THUMB) return false;
    const uint8_t *d = yahbs_pack_media(asset);
    if (!d || asset->data_len != (uint32_t)asset->w * asset->h * 2u) return false;
    *pixels = (const uint16_t *)d;
    return true;
}
