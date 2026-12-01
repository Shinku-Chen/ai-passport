// tests/host_media/jpeg_oracle.c —— 独立 JPEG 解码参照（stb_image），仅用于交叉核对。
//
// 不是“和生产完全一致”的证明：TJpgDec 与 stb_image 是两套实现，逐像素会有差异。
// 这里给出同一张 JPEG 的 RGB565 结果，由测试比较平均绝对差，作为结构正确性的
// 独立 oracle。
#define STB_IMAGE_IMPLEMENTATION
#include "../vendor/stb_image.h"

#include <stdint.h>
#include <stdlib.h>

int jpeg_oracle_rgb565(const unsigned char *data, int len, uint16_t *out, int out_w, int out_h)
{
    int w = 0, h = 0, n = 0;
    unsigned char *rgb = stbi_load_from_memory(data, len, &w, &h, &n, 3);
    if (!rgb) return -1;
    if (w != out_w || h != out_h) {
        stbi_image_free(rgb);
        return -2;
    }
    for (int i = 0; i < w * h; i++) {
        const uint8_t r = rgb[i * 3], g = rgb[i * 3 + 1], b = rgb[i * 3 + 2];
        out[i] = (uint16_t)(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3));
    }
    stbi_image_free(rgb);
    return 0;
}
