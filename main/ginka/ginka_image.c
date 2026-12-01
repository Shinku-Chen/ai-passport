#include "ginka_image.h"

#include "libs/tjpgd/tjpgd.h"
#include "misc/cache/instance/lv_image_cache.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"

#include <stdlib.h>
#include <string.h>

#define JPEG_WORK_BYTES 4096
// One source image at a time. The largest opaque art in the current pack is
// the 256x192 title. No 320x240 canvas or extra display buffer is needed.
#define SOURCE_PIXEL_LIMIT (256u * 192u)
#define SOURCE_EDGE_LIMIT 512u

typedef struct {
    const ginka_file_t *file;
    size_t offset;
    uint16_t *pixels;
} jpeg_source_t;

static size_t jpeg_read(JDEC *decoder, uint8_t *buf, size_t count)
{
    jpeg_source_t *source = decoder->device;
    const size_t available = source->file->size - source->offset;
    if (count > available) count = available;
    if (buf) memcpy(buf, source->file->data + source->offset, count);
    source->offset += count;
    return count;
}

static int jpeg_copy_pixels(JDEC *decoder, void *data, JRECT *rect)
{
    jpeg_source_t *source = decoder->device;
    const uint8_t *bgr = data; // LVGL's TJpgDec emits B, G, R bytes.
    for (unsigned y = rect->top; y <= rect->bottom; ++y) {
        uint16_t *out = source->pixels + y * (decoder->width + 1u) + rect->left;
        for (unsigned x = rect->left; x <= rect->right; ++x) {
            *out++ = (uint16_t)(((bgr[2] & 0xf8u) << 8) |
                                ((bgr[1] & 0xfcu) << 3) | (bgr[0] >> 3));
            bgr += 3;
        }
    }
    return 1;
}

void ginka_image_release(ginka_image_t *image)
{
    if (!image->pixels) return;
    lv_image_cache_drop(&image->descriptor);
    free(image->pixels);
    *image = (ginka_image_t){0};
}

bool ginka_image_prepare(ginka_image_t *image, const ginka_file_t *file)
{
    if (image->pixels && image->source == file->data) return true;
    ginka_image_release(image);
    const size_t pixel_count = (size_t)file->width * file->height;
    if (file->format != GINKA_FILE_JPEG || pixel_count == 0 || pixel_count > SOURCE_PIXEL_LIMIT ||
        file->width > SOURCE_EDGE_LIMIT || file->height > SOURCE_EDGE_LIMIT) {
        ESP_LOGE("ginka_image", "unsupported opaque art format=%u source=%ux%u", file->format,
                 file->width, file->height);
        return false;
    }

    // The software sampler needs a valid adjacent pixel at the right and
    // bottom edge. Extend those edges by one source pixel without changing
    // the dimensions used to compute the fit or crop.
    const size_t row_pixels = file->width + 1u;
    const size_t pixel_bytes = row_pixels * (file->height + 1u) * sizeof(uint16_t);
    const unsigned caps = MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT;
    const size_t before = heap_caps_get_free_size(caps);
    const int64_t started = esp_timer_get_time();
    uint16_t *pixels = malloc(pixel_bytes);
    void *work = malloc(JPEG_WORK_BYTES);
    if (!pixels || !work) {
        ESP_LOGE("ginka_image", "source alloc failed pixels=%u heap=%u largest=%u",
                 (unsigned)pixel_count, (unsigned)before,
                 (unsigned)heap_caps_get_largest_free_block(caps));
        free(pixels);
        free(work);
        return false;
    }

    jpeg_source_t source = {.file = file, .pixels = pixels};
    JDEC decoder;
    JRESULT result = jd_prepare(&decoder, jpeg_read, work, JPEG_WORK_BYTES, &source);
    if (result == JDR_OK) {
        result = decoder.width == file->width && decoder.height == file->height
                     ? jd_decomp(&decoder, jpeg_copy_pixels, 0)
                     : JDR_FMT1;
    }
    const size_t peak_free = heap_caps_get_free_size(caps);
    free(work);
    if (result != JDR_OK) {
        ESP_LOGE("ginka_image", "JPEG decode failed code=%d source=%ux%u crc=%08x",
                 (int)result, file->width, file->height, (unsigned)file->crc32);
        free(pixels);
        return false;
    }

    for (unsigned y = 0; y < file->height; ++y) {
        uint16_t *row = pixels + y * row_pixels;
        row[file->width] = row[file->width - 1u];
    }
    memcpy(pixels + file->height * row_pixels, pixels + (file->height - 1u) * row_pixels,
           row_pixels * sizeof(*pixels));
    image->pixels = pixels;
    image->source = file->data;
    image->descriptor = (lv_image_dsc_t){
        .header = {.magic = LV_IMAGE_HEADER_MAGIC, .cf = LV_COLOR_FORMAT_RGB565,
                   .w = file->width + 1u, .h = file->height + 1u, .stride = row_pixels * 2u},
        .data_size = pixel_bytes, .data = (const uint8_t *)pixels,
    };
    ESP_LOGI("ginka_image", "prepared crc=%08x source=%ux%u decode_us=%lld peak_bytes=%u heap=%u->%u largest=%u",
             (unsigned)file->crc32, file->width, file->height,
             (long long)(esp_timer_get_time() - started),
             (unsigned)(pixel_bytes + JPEG_WORK_BYTES),
             (unsigned)before, (unsigned)peak_free,
             (unsigned)heap_caps_get_largest_free_block(caps));
    return true;
}

lv_obj_t *ginka_image_show(lv_obj_t *parent, const ginka_image_t *image,
                           int width, int height, bool cover)
{
    if (!image->pixels || width <= 0 || height <= 0) return NULL;
    const int src_w = image->descriptor.header.w - 1;
    const int src_h = image->descriptor.header.h - 1;
    const int scale_w = (width * LV_SCALE_NONE + src_w - 1) / src_w;
    const int scale_h = (height * LV_SCALE_NONE + src_h - 1) / src_h;
    const int scale = cover && scale_h > scale_w ? scale_h : scale_w;
    const int scaled_w = src_w * scale / LV_SCALE_NONE;
    const int scaled_h = src_h * scale / LV_SCALE_NONE;
    lv_obj_t *obj = lv_image_create(parent);
    if (!obj) return NULL;

    lv_image_set_src(obj, &image->descriptor);
    lv_image_set_inner_align(obj, LV_IMAGE_ALIGN_TOP_LEFT);
    lv_image_set_antialias(obj, true);
    lv_image_set_pivot(obj, 0, 0);
    // Width-fit uses one scale for both axes; center the resulting height
    // so any vertical crop or margin is shared by the top and bottom.
    lv_obj_set_pos(obj, (width - scaled_w) / 2, (height - scaled_h) / 2);
    lv_obj_set_size(obj, image->descriptor.header.w, image->descriptor.header.h);
    lv_image_set_scale(obj, scale);
    return obj;
}
