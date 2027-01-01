// Host renderer: decode one TOTONO frame's stage (320x180) to PPM (RGB888).
#include "air_image.h"
#include "air_pack.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static uint16_t g_canvas[AIR_CANVAS_W * AIR_CANVAS_H];
int main(int argc, char **argv) {
    if (argc < 5) { fprintf(stderr, "usage: %s pack node frame_idx out.ppm [width height full_canvas]\n", argv[0]); return 2; }
    FILE *f = fopen(argv[1], "rb"); if (!f) { perror("pack"); return 2; }
    fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
    unsigned char *blob = malloc((size_t)n); if (!blob || fread(blob, 1, (size_t)n, f) != (size_t)n) return 2; fclose(f);
    air_pack_t p; const char *err = NULL;
    if (!air_pack_open(&p, blob, (uint32_t)n, &err)) { fprintf(stderr, "open: %s\n", err ? err : "?"); return 1; }
    int node = -1; char id[64];
    if (strcmp(argv[2], "pic") == 0) {
        int pi = atoi(argv[3]);
        air_canvas_t canvas; memset(&canvas, 0, sizeof(canvas));
        if (!air_image_bind(&canvas, g_canvas)) return 1;
        if (!air_image_scene(&canvas, &p, (uint16_t)pi)) { fprintf(stderr, "picture decode failed\n"); return 1; }
        int w = argc > 5 ? atoi(argv[5]) : AIR_ART_W;
        int h = argc > 6 ? atoi(argv[6]) : AIR_ART_H;
        if (w <= 0 || w > AIR_CANVAS_W) w = AIR_CANVAS_W;
        if (h <= 0 || h > AIR_CANVAS_H) h = AIR_CANVAS_H;
        FILE *o = fopen(argv[4], "wb"); if (!o) { perror("out"); return 2; }
        fprintf(o, "P6\n%d %d\n255\n", w, h);
        for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x) {
            uint16_t v = g_canvas[y * AIR_CANVAS_W + x];
            unsigned char rgb[3] = { (unsigned char)(((v >> 11) & 31u) * 255u / 31u),
                                     (unsigned char)(((v >> 5) & 63u) * 255u / 63u),
                                     (unsigned char)((v & 31u) * 255u / 31u) };
            fwrite(rgb, 1, 3, o);
        }
        fclose(o); printf("rendered picture=%d dims=%dx%d\n", pi, w, h); free(blob); return 0;
    }
    for (uint16_t i = 0; i < p.meta.node_count; ++i) {
        const air_node_t *nd = air_node(&p, i); if (!nd) continue;
        air_text_z(&p, nd->id_off, id, sizeof(id));
        if (strcmp(id, argv[2]) == 0) { node = i; break; }
    }
    if (node < 0) { fprintf(stderr, "node not found: %s\n", argv[2]); return 1; }
    int fi = atoi(argv[3]);
    const air_node_t *nd = air_node(&p, (uint16_t)node);
    if (fi < 0 || fi >= nd->frame_count) { fprintf(stderr, "frame out of range (%u)\n", nd->frame_count); return 1; }
    const air_frame_t *fr = air_frame(&p, (uint16_t)(nd->frame_first + fi));
    air_canvas_t canvas; memset(&canvas, 0, sizeof(canvas));
    if (!air_image_bind(&canvas, g_canvas)) return 1;
    if (!air_image_scene(&canvas, &p, fr->picture)) { fprintf(stderr, "scene decode failed\n"); return 1; }
    int w = argc > 5 ? atoi(argv[5]) : AIR_ART_W;
    int h = argc > 6 ? atoi(argv[6]) : AIR_ART_H;
    if (w <= 0 || w > AIR_CANVAS_W) w = AIR_CANVAS_W;
    if (h <= 0 || h > AIR_CANVAS_H) h = AIR_CANVAS_H;
    FILE *o = fopen(argv[4], "wb"); if (!o) { perror("out"); return 2; }
    fprintf(o, "P6\n%d %d\n255\n", w, h);
    for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x) {
        uint16_t v = g_canvas[y * AIR_CANVAS_W + x];
        unsigned char rgb[3] = { (unsigned char)(((v >> 11) & 31u) * 255u / 31u),
                                 (unsigned char)(((v >> 5) & 63u) * 255u / 63u),
                                 (unsigned char)((v & 31u) * 255u / 31u) };
        fwrite(rgb, 1, 3, o);
    }
    fclose(o);
    printf("rendered node=%s frame=%d picture=%u dims=%dx%d\n", argv[2], fi, fr->picture, w, h);
    free(blob); return 0;
}
