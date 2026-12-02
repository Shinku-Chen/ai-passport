// Offline compositor renderer: source vs tier pack, same script/visual.
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "relief_image.h"

static uint8_t *read_file(const char *path, size_t *size)
{
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
    uint8_t *buf = malloc((size_t)n);
    if (!buf || fread(buf, 1, (size_t)n, f) != (size_t)n) { free(buf); fclose(f); return NULL; }
    fclose(f); *size = (size_t)n; return buf;
}

int main(int argc, char **argv)
{
    if (argc != 6) {
        fprintf(stderr, "usage: %s script images visual|cg|title id out.ppm\n", argv[0]);
        return 2;
    }
    size_t ss = 0, is = 0;
    uint8_t *script = read_file(argv[1], &ss);
    uint8_t *images = read_file(argv[2], &is);
    if (!script || !images) return 2;
    if (!relief_image_bind_bundle(script, ss, images, is)) return 1;
    if (!relief_image_init(NULL)) return 1;
    unsigned id = (unsigned)strtoul(argv[4], NULL, 0);
    int w = 256, h = 144;
    bool ok;
    if (!strcmp(argv[3], "visual")) ok = relief_image_show_visual(id);
    else ok = relief_image_show_asset_full(id);
    if (!ok) { fprintf(stderr, "render failed\n"); return 1; }
    if (!strcmp(argv[3], "cg") || !strcmp(argv[3], "title")) h = 192;
    FILE *f = fopen(argv[5], "wb");
    if (!f) return 2;
    fprintf(f, "P6\n%d %d\n255\n", w, h);
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            uint16_t p = relief_image_pixel((unsigned)x, (unsigned)y);
            unsigned r = ((p >> 11) & 31) * 255 / 31;
            unsigned g = ((p >> 5) & 63) * 255 / 63;
            unsigned b = (p & 31) * 255 / 31;
            fputc((int)r, f); fputc((int)g, f); fputc((int)b, f);
        }
    }
    fclose(f);
    printf("render %s id=%u %dx%d -> %s\n", argv[3], id, w, h, argv[5]);
    return 0;
}

