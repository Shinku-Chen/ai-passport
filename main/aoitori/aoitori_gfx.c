// main/aoitori/aoitori_gfx.c —— 320x180 RGB565 场景缓存。
//
// 背景、CG、立绘和 OP 都只解码到这一块 115,200 B 的缓存里；LVGL 通过自定义
// 解码器按行读取，不分配整屏或整图副本。立绘逐像素 4bit alpha 合成，alpha
// 与颜色索引/调色板无关。
#include "aoitori_gfx.h"

#include "lvgl.h"
#include "src/draw/lv_image_decoder_private.h"
#include "src/libs/tjpgd/tjpgd.h"

#include "esp_log.h"
#include <stdio.h>
#include <string.h>

static const char *TAG = "aoigfx";

#define CW 320
#define CH 180
#define JPEG_WORK 4096

static uint16_t s_cache[CW * CH];
static _Alignas(LV_DRAW_BUF_ALIGN) uint16_t s_row_pixels[CW];
static uint8_t s_jpeg_work[JPEG_WORK];
static JDEC s_jd;
static lv_draw_buf_t s_row;
static lv_image_dsc_t s_image;
static lv_obj_t *s_obj;
static bool s_ready;
static bool s_valid;
static uint16_t s_visual = 0xFFFF;
static uint16_t s_image_id = 0xFFFF;
static uint16_t s_op_frame = 0xFFFF;
static uint8_t s_op_crc[(417 + 7) / 8];

typedef struct {
    const uint8_t *ptr;
    uint32_t len;
} seg_t;

typedef struct {
    seg_t seg[8];
    int idx;
    uint32_t pos;
    const aoi_pack_t *pk;
    uint16_t sw, sh;
    int dx, dy, dw, dh;
    const uint8_t *alpha;
} stream_t;

typedef struct {
    int dx, dy, dw, dh;
    int sw, sh;
    const uint8_t *alpha;
} blend_t;

static stream_t s_stream;
static blend_t s_blend;

static void put_px(int x, int y, uint16_t c, unsigned a)
{
    if (x < 0 || x >= CW || y < 0 || y >= CH || a == 0) return;
    uint16_t *dst = &s_cache[y * CW + x];
    if (a >= 255) {
        *dst = c;
        return;
    }
    const uint16_t d = *dst;
    const unsigned r = ((((c >> 11) & 31u) * a + ((d >> 11) & 31u) * (255u - a) + 127u) / 255u);
    const unsigned g = ((((c >> 5) & 63u) * a + ((d >> 5) & 63u) * (255u - a) + 127u) / 255u);
    const unsigned b = (((c & 31u) * a + (d & 31u) * (255u - a) + 127u) / 255u);
    *dst = (uint16_t)((r << 11) | (g << 5) | b);
}

static size_t jpeg_input(JDEC *jd, uint8_t *buf, size_t n)
{
    stream_t *st = (stream_t *)jd->device;
    size_t done = 0;
    while (n && st->idx < 8) {
        const seg_t *sg = &st->seg[st->idx];
        if (st->pos >= sg->len) {
            st->idx++;
            st->pos = 0;
            continue;
        }
        const size_t take = (n < sg->len - st->pos) ? n : (sg->len - st->pos);
        if (buf) {
            memcpy(buf, sg->ptr + st->pos, take);
            buf += take;
        }
        st->pos += take;
        n -= take;
        done += take;
    }
    return done;
}

static int jpeg_output(JDEC *jd, void *bitmap, JRECT *rect)
{
    (void)jd;
    const blend_t *b = &s_blend;
    const uint8_t *bgr = (const uint8_t *)bitmap;
    const int bw = rect->right - rect->left + 1;
    // Iterate destination pixels so both 1:1 and scaled-up draws cover every
    // destination pixel.  A source-to-destination loop leaves gaps when the
    // source is smaller than 320x180.
    // Exact inverse of floor((dest-origin)*source/dest_size). Include every
    // destination selecting this MCU, without sampling its neighbours.
    int x0 = b->dx + (rect->left * b->dw + b->sw - 1) / b->sw;
    int x1 = b->dx + ((rect->right + 1) * b->dw + b->sw - 1) / b->sw - 1;
    int y0 = b->dy + (rect->top * b->dh + b->sh - 1) / b->sh;
    int y1 = b->dy + ((rect->bottom + 1) * b->dh + b->sh - 1) / b->sh - 1;
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 >= CW) x1 = CW - 1;
    if (y1 >= CH) y1 = CH - 1;
    if (x1 > b->dx + b->dw - 1) x1 = b->dx + b->dw - 1;
    if (y1 > b->dy + b->dh - 1) y1 = b->dy + b->dh - 1;
    for (int dy = y0; dy <= y1; ++dy) {
        const int sy = (dy - b->dy) * b->sh / b->dh;
        if (sy < rect->top || sy > rect->bottom || sy < 0 || sy >= b->sh) continue;
        for (int dx = x0; dx <= x1; ++dx) {
            const int sx = (dx - b->dx) * b->sw / b->dw;
            if (sx < rect->left || sx > rect->right || sx < 0 || sx >= b->sw) continue;
            const uint8_t *p = bgr + ((sy - rect->top) * bw + (sx - rect->left)) * 3;
            const uint16_t c = (uint16_t)(((p[2] & 248u) << 8) |
                                          ((p[1] & 252u) << 3) | (p[0] >> 3));
            unsigned a = 255;
            if (b->alpha) {
                const uint32_t bit = (uint32_t)sy * b->sw + sx;
                const uint8_t v = b->alpha[bit >> 1];
                a = ((bit & 1u) ? (v & 15u) : (v >> 4)) * 17u;
            }
            put_px(dx, dy, c, a);
        }
    }
    return 1;
}

static lv_result_t dec_info(lv_image_decoder_t *d, lv_image_decoder_dsc_t *s,
                            lv_image_header_t *h)
{
    (void)d;
    if (s->src != &s_image) return LV_RESULT_INVALID;
    *h = s_image.header;
    return LV_RESULT_OK;
}

static lv_result_t dec_open(lv_image_decoder_t *d, lv_image_decoder_dsc_t *s)
{
    (void)d;
    if (s->src != &s_image) return LV_RESULT_INVALID;
    s->header = s_image.header;
    s->header.cf = LV_COLOR_FORMAT_RGB565;
    s->header.stride = CW * 2;
    s->decoded = NULL;
    s->args.no_cache = true;
    return LV_RESULT_OK;
}

static lv_result_t dec_area(lv_image_decoder_t *d, lv_image_decoder_dsc_t *s,
                            const lv_area_t *full, lv_area_t *a)
{
    (void)d;
    if (!s_valid) return LV_RESULT_INVALID;
    int y = (a->y1 == LV_COORD_MIN) ? full->y1 : a->y1 + 1;
    if (y < 0) y = 0;
    if (y > full->y2 || y >= CH) return LV_RESULT_INVALID;
    a->x1 = full->x1 < 0 ? 0 : full->x1;
    a->x2 = full->x2 > CW - 1 ? CW - 1 : full->x2;
    a->y1 = a->y2 = y;
    if (a->x2 < a->x1) return LV_RESULT_INVALID;
    const unsigned width = (unsigned)(a->x2 - a->x1 + 1);
    const uint16_t *row = &s_cache[(unsigned)y * CW];
    for (unsigned x = 0; x < width; ++x) s_row_pixels[x] = row[(x + (unsigned)a->x1)];
    lv_draw_buf_init(&s_row, width, 1, LV_COLOR_FORMAT_RGB565, LV_STRIDE_AUTO,
                     s_row_pixels, sizeof(s_row_pixels));
    s->decoded = &s_row;
    return LV_RESULT_OK;
}

static void dec_close(lv_image_decoder_t *d, lv_image_decoder_dsc_t *s)
{
    (void)d;
    s->decoded = NULL;
}

bool aoi_gfx_init(lv_obj_t *parent)
{
    if (s_ready) return true;
    if (!parent) return false;
    // Remove LVGL's built-in JPEG decoder: this application registers a
    // bounded row decoder for every image object it owns.
    lv_tjpgd_deinit();
    lv_image_decoder_t *d = lv_image_decoder_create();
    if (!d) return false;
    lv_image_decoder_set_info_cb(d, dec_info);
    lv_image_decoder_set_open_cb(d, dec_open);
    lv_image_decoder_set_get_area_cb(d, dec_area);
    lv_image_decoder_set_close_cb(d, dec_close);
    d->name = "aoitori row";

    s_image.header.magic = LV_IMAGE_HEADER_MAGIC;
    s_image.header.cf = LV_COLOR_FORMAT_RAW;
    s_image.header.w = CW;
    s_image.header.h = CH;
    s_image.data = (const uint8_t *)s_cache;
    s_image.data_size = sizeof(s_cache);

    s_obj = lv_image_create(parent);
    if (!s_obj) return false;
    lv_image_set_src(s_obj, &s_image);
    lv_obj_set_pos(s_obj, 0, 0);
    lv_obj_set_size(s_obj, CW, CH);
    lv_obj_remove_flag(s_obj, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_clear_flag(s_obj, LV_OBJ_FLAG_CLICKABLE);
    memset(s_cache, 0, sizeof(s_cache));
    s_valid = false;
    s_ready = true;
    return true;
}

void aoi_gfx_deinit(void)
{
    s_ready = false;
    s_valid = false;
    s_obj = NULL;
}

lv_obj_t *aoi_gfx_object(void) { return s_obj; }
void aoi_gfx_set_visible(bool visible)
{
    if (!s_obj) return;
    if (visible) lv_obj_clear_flag(s_obj, LV_OBJ_FLAG_HIDDEN);
    else lv_obj_add_flag(s_obj, LV_OBJ_FLAG_HIDDEN);
}
void aoi_gfx_invalidate(void)
{
    memset(s_cache, 0, sizeof(s_cache));
    s_valid = false;
    s_visual = 0xFFFF;
    s_image_id = 0xFFFF;
    s_op_frame = 0xFFFF;
    if (s_obj) lv_obj_invalidate(s_obj);
}
const uint16_t *aoi_gfx_pixels(void) { return s_cache; }
uint16_t aoi_gfx_current_visual(void) { return s_visual; }

static bool decode_ref(const aoi_pack_t *pk, const aoi_jpeg_ref_t *ref, uint16_t sw,
                       uint16_t sh, int dx, int dy, int dw, int dh,
                       const uint8_t *alpha)
{
    static const uint8_t soi[2] = {0xFF, 0xD8};
    static const uint8_t eoi[2] = {0xFF, 0xD9};
    if (!ref || !sw || !sh || !dw || !dh) return false;
    s_stream.seg[0] = (seg_t){soi, 2};
    s_stream.seg[1] = (seg_t){ref->pre, ref->pre_len};
    s_stream.seg[2] = (seg_t){ref->sof, ref->sof_len};
    s_stream.seg[3] = (seg_t){ref->dht, ref->dht_len};
    s_stream.seg[4] = (seg_t){ref->sos, ref->sos_len};
    s_stream.seg[5] = (seg_t){ref->entropy, ref->entropy_len};
    s_stream.seg[6] = (seg_t){eoi, 2};
    s_stream.seg[7] = (seg_t){NULL, 0};
    s_stream.idx = 0;
    s_stream.pos = 0;
    s_stream.pk = pk;
    s_stream.sw = sw;
    s_stream.sh = sh;
    s_stream.dx = dx;
    s_stream.dy = dy;
    s_stream.dw = dw;
    s_stream.dh = dh;
    s_stream.alpha = alpha;
    s_blend = (blend_t){dx, dy, dw, dh, sw, sh, alpha};
    const JRESULT r = jd_prepare(&s_jd, jpeg_input, s_jpeg_work, sizeof(s_jpeg_work),
                                 &s_stream);
    if (r != JDR_OK || s_jd.width != sw || s_jd.height != sh) {
        ESP_LOGE(TAG, "jpeg prepare %d size %ux%u != %ux%u", (int)r,
                 (unsigned)s_jd.width, (unsigned)s_jd.height, sw, sh);
        return false;
    }
    if (jd_decomp(&s_jd, jpeg_output, 0) != JDR_OK) {
        ESP_LOGE(TAG, "jpeg decomp failed");
        return false;
    }
    return true;
}

bool aoi_gfx_show_image_at(const aoi_pack_t *pk, uint16_t image_id,
                           int x, int y, int w, int h, char *err, size_t cap)
{
    if (!s_ready) return false;
    const aoi_image_t *im = aoi_pack_image(pk, image_id);
    if (!im) {
        if (err) snprintf(err, cap, "图片不存在");
        aoi_gfx_invalidate();
        return false;
    }
    aoi_jpeg_ref_t ref;
    if (!aoi_pack_jpeg_ref(pk, im, &ref)) {
        if (err) snprintf(err, cap, "图片引用越界");
        aoi_gfx_invalidate();
        return false;
    }
    if (aoi_crc32(ref.entropy, ref.entropy_len) != im->entropy_crc) {
        if (err) snprintf(err, cap, "图片 CRC 失败");
        aoi_gfx_invalidate();
        return false;
    }
    memset(s_cache, 0, sizeof(s_cache));
    if (!decode_ref(pk, &ref, im->w, im->h, x, y, w, h, NULL)) {
        if (err) snprintf(err, cap, "图片解码失败");
        memset(s_cache, 0, sizeof(s_cache));
        aoi_gfx_invalidate();
        return false;
    }
    s_valid = true;
    // Placement is part of the cache identity; a later full-screen request
    // must not reuse this decoding.
    s_image_id = 0xFFFF;
    s_visual = 0xFFFF;
    s_op_frame = 0xFFFF;
    if (s_obj) lv_obj_invalidate(s_obj);
    return true;
}

bool aoi_gfx_show_image(const aoi_pack_t *pk, uint16_t image_id, char *err, size_t cap)
{
    if (!s_ready) return false;
    if (s_valid && s_image_id == image_id && s_visual == 0xFFFF) return true;
    const bool ok = aoi_gfx_show_image_at(pk, image_id, 0, 0, CW, CH, err, cap);
    if (ok) s_image_id = image_id;
    return ok;
}

bool aoi_gfx_show_visual(const aoi_pack_t *pk, uint16_t visual, char *err, size_t cap)
{
    if (!s_ready) return false;
    if (s_valid && s_visual == visual) return true;
    uint16_t bg = 0;
    uint8_t count = 0;
    const uint8_t *rec = aoi_pack_visual_record(pk, visual, &bg, &count, NULL);
    if (!rec) {
        if (err) snprintf(err, cap, "视觉状态不存在");
        aoi_gfx_invalidate();
        return false;
    }
    const aoi_image_t *bgim = aoi_pack_image(pk, bg);
    if (!bgim) {
        if (err) snprintf(err, cap, "背景不存在");
        aoi_gfx_invalidate();
        return false;
    }
    aoi_jpeg_ref_t ref;
    if (!aoi_pack_jpeg_ref(pk, bgim, &ref) ||
        aoi_crc32(ref.entropy, ref.entropy_len) != bgim->entropy_crc) {
        if (err) snprintf(err, cap, "背景 CRC/引用失败");
        aoi_gfx_invalidate();
        return false;
    }
    memset(s_cache, 0, sizeof(s_cache));
    if (!decode_ref(pk, &ref, bgim->w, bgim->h, 0, 0, CW, CH, NULL)) {
        if (err) snprintf(err, cap, "背景解码失败");
        aoi_gfx_invalidate();
        return false;
    }

    for (uint8_t i = 0; i < count; ++i) {
        aoi_visual_inst_t inst;
        if (!aoi_pack_visual_inst(pk, visual, i, &inst)) {
            if (err) snprintf(err, cap, "立绘槽位越界");
            aoi_gfx_invalidate();
            return false;
        }
        const aoi_sprite_visual_t *sv = aoi_pack_sprite_visual(pk, inst.visual);
        if (!sv) {
            if (err) snprintf(err, cap, "立绘视觉不存在");
            aoi_gfx_invalidate();
            return false;
        }
        // Upstream sprite-machine suppresses baseSrc for full replacement.
        if (sv->body != AOI_NONE16 && !sv->full_replace) {
            const aoi_image_t *body = aoi_pack_image(pk, sv->body);
            if (!body || !aoi_pack_jpeg_ref(pk, body, &ref) ||
                aoi_crc32(ref.entropy, ref.entropy_len) != body->entropy_crc) {
                if (err) snprintf(err, cap, "立绘引用/CRC失败");
                aoi_gfx_invalidate();
                return false;
            }
            const uint8_t *alpha = NULL;
            uint32_t alpha_len = 0;
            if (!aoi_pack_alpha(pk, body, &alpha, &alpha_len) ||
                alpha_len != body->alpha_raw) {
                aoi_pack_scratch_release(pk, AOI_SCRATCH_READER);
                if (err) snprintf(err, cap, "立绘 alpha 失败");
                aoi_gfx_invalidate();
                return false;
            }
            const bool decoded = decode_ref(pk, &ref, body->w, body->h, inst.x, inst.y,
                                             inst.w, inst.h, alpha);
            aoi_pack_scratch_release(pk, AOI_SCRATCH_READER);
            if (!decoded) {
                if (err) snprintf(err, cap, "立绘解码失败");
                aoi_gfx_invalidate();
                return false;
            }
        }
        if (sv->face != AOI_NONE16) {
            const aoi_image_t *face = aoi_pack_image(pk, sv->face);
            if (!face || !aoi_pack_jpeg_ref(pk, face, &ref) ||
                aoi_crc32(ref.entropy, ref.entropy_len) != face->entropy_crc) {
                if (err) snprintf(err, cap, "表情引用/CRC失败");
                aoi_gfx_invalidate();
                return false;
            }
            const uint8_t *alpha = NULL;
            uint32_t alpha_len = 0;
            if (!aoi_pack_alpha(pk, face, &alpha, &alpha_len) ||
                alpha_len != face->alpha_raw) {
                aoi_pack_scratch_release(pk, AOI_SCRATCH_READER);
                if (err) snprintf(err, cap, "表情 alpha 失败");
                aoi_gfx_invalidate();
                return false;
            }
            const int fx = sv->full_replace ? inst.x : inst.x + sv->fx;
            const int fy = sv->full_replace ? inst.y : inst.y + sv->fy;
            const int fw = sv->full_replace ? inst.w : sv->fw;
            const int fh = sv->full_replace ? inst.h : sv->fh;
            const bool decoded = decode_ref(pk, &ref, face->w, face->h, fx, fy, fw, fh, alpha);
            aoi_pack_scratch_release(pk, AOI_SCRATCH_READER);
            if (!decoded) {
                if (err) snprintf(err, cap, "表情解码失败");
                aoi_gfx_invalidate();
                return false;
            }
        }
    }
    s_valid = true;
    s_visual = visual;
    s_image_id = 0xFFFF;
    s_op_frame = 0xFFFF;
    if (s_obj) lv_obj_invalidate(s_obj);
    return true;
}

bool aoi_gfx_show_op(const aoi_pack_t *pk, uint16_t frame, char *err, size_t cap)
{
    if (!s_ready) return false;
    if (s_valid && s_op_frame == frame) return true;
    const aoi_op_t *op = aoi_pack_op(pk, frame);
    if (!op) {
        if (err) snprintf(err, cap, "OP 帧不存在");
        aoi_gfx_invalidate();
        return false;
    }
    if (frame >= (uint16_t)(sizeof(s_op_crc) * 8u)) {
        if (err) snprintf(err, cap, "OP 帧号越界");
        aoi_gfx_invalidate();
        return false;
    }
    const uint32_t bit = frame;
    const uint8_t mask = (uint8_t)(1u << (bit & 7u));
    if (!(s_op_crc[bit >> 3] & mask)) {
        const uint8_t *ent = pk->op_data + op->entropy_off;
        if (aoi_crc32(ent, op->entropy_len) != op->entropy_crc) {
            if (err) snprintf(err, cap, "OP 帧 CRC 失败");
            aoi_gfx_invalidate();
            return false;
        }
        s_op_crc[bit >> 3] |= mask;
    }
    aoi_jpeg_ref_t ref;
    if (!aoi_pack_op_jpeg_ref(pk, frame, &ref)) {
        if (err) snprintf(err, cap, "OP 引用越界");
        aoi_gfx_invalidate();
        return false;
    }
    if (!decode_ref(pk, &ref, pk->meta->op_w, pk->meta->op_h, 0, 0, CW, CH, NULL)) {
        if (err) snprintf(err, cap, "OP 解码失败");
        memset(s_cache, 0, sizeof(s_cache));
        aoi_gfx_invalidate();
        return false;
    }
    s_valid = true;
    s_op_frame = frame;
    s_visual = 0xFFFF;
    s_image_id = 0xFFFF;
    if (s_obj) lv_obj_invalidate(s_obj);
    return true;
}
