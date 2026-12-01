// main/gal/gal_jpeg_probe.c —— esp_jpeg(TJpgDec) 的真实链接成本探针。
//
// 媒体层接线后会直接用 esp_jpeg_decode()；这里保留一个可被链接的最小调用，
// 用来在构建产物里测量解码器的实际 flash/栈成本，而不是靠估计。
#include "jpeg_decoder.h"

#include <stddef.h>
#include <stdint.h>

int gal_jpeg_probe(const unsigned char *in, size_t len, unsigned char *out, size_t out_cap)
{
    esp_jpeg_image_cfg_t cfg = {0};
    cfg.indata = (uint8_t *)in;
    cfg.indata_size = (uint32_t)len;
    cfg.outbuf = out;
    cfg.outbuf_size = (uint32_t)out_cap;
    cfg.out_format = JPEG_IMAGE_FORMAT_RGB565;
    cfg.out_scale = JPEG_IMAGE_SCALE_0;
    esp_jpeg_image_output_t info = {0};
    return esp_jpeg_decode(&cfg, &info) == ESP_OK ? (int)info.output_len : -1;
}
