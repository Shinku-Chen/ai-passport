#pragma once

#include "ginka_pack.h"
#include "lvgl.h"

typedef struct {
    lv_image_dsc_t descriptor;
    uint16_t *pixels;
    const uint8_t *source;
} ginka_image_t;

// The caller holds the LVGL lock. Remove image objects referencing the
// descriptor before preparing another source or releasing this image.
bool ginka_image_prepare(ginka_image_t *image, const ginka_file_t *file);
void ginka_image_release(ginka_image_t *image);
lv_obj_t *ginka_image_show(lv_obj_t *parent, const ginka_image_t *image,
                           int width, int height, bool cover);
