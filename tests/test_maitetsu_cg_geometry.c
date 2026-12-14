#include "air_image.h"
#include "air_pack.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(int argc, char **argv)
{
    if (argc < 2) return 2;
    FILE *f = fopen(argv[1], "rb");
    if (!f) return 2;
    fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
    unsigned char *data = malloc((size_t)n);
    if (!data || fread(data, 1, (size_t)n, f) != (size_t)n) return 2;
    fclose(f);
    air_pack_t pack; const char *err = NULL;
    if (!air_pack_open(&pack, data, (uint32_t)n, &err)) { fprintf(stderr, "open %s\n", err); return 1; }
    const air_gallery_group_t *g = air_gallery_group(&pack, 21);
    if (!g || g->count == 0) return 1;
    const air_gallery_item_t *it = air_gallery_item(&pack, g->first_item);
    if (!it) return 1;
    uint16_t *pixels = calloc(320u * 240u, sizeof(uint16_t));
    if (!pixels) return 1;
    air_canvas_t canvas = { .canvas = NULL, .pixels = pixels, .canvas_h = 240 };
    if (!air_image_cg(&canvas, &pack, it->image)) { fprintf(stderr, "cg failed\n"); return 1; }
    unsigned top_nonzero = 0, bottom_nonzero = 0;
    for (int y = 0; y < 240; ++y)
        for (int x = 0; x < 320; ++x)
            if (pixels[y*320+x]) { if (y < 180) top_nonzero++; else bottom_nonzero++; }
    printf("top_nonzero=%u bottom_nonzero=%u\n", top_nonzero, bottom_nonzero);
    free(pixels); free(data);
    return (top_nonzero > 1000 && bottom_nonzero == 0) ? 0 : 1;
}
