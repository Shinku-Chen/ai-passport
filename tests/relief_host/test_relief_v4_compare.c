// v3 vs v4 script equivalence: every frame/text/speaker/layer/gallery record.
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "relief_pack.h"

static uint8_t *read_file(const char *path, size_t *size)
{
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
    uint8_t *b = malloc((size_t)n);
    if (!b || fread(b, 1, (size_t)n, f) != (size_t)n) { free(b); fclose(f); return NULL; }
    fclose(f); *size = (size_t)n; return b;
}

int main(int argc, char **argv)
{
    if (argc != 3) return 2;
    size_t as = 0, bs = 0;
    uint8_t *a = read_file(argv[1], &as), *b = read_file(argv[2], &bs);
    if (!a || !b) return 2;
    relief_pack_t pa, pb;
    if (!relief_pack_open(&pa, a, as) || !relief_pack_open(&pb, b, bs)) return 1;
    if (pa.node_count != pb.node_count || pa.frame_count != pb.frame_count ||
        pa.chapter_count != pb.chapter_count || pa.ending_count != pb.ending_count ||
        pa.gallery_count != pb.gallery_count || pa.visual_count != pb.visual_count)
        return 1;
    unsigned long long text_bytes = 0;
    for (uint32_t i = 0; i < pa.frame_count; ++i) {
        relief_frame_t fa, fb;
        if (!relief_pack_frame(&pa, i, &fa) || !relief_pack_frame(&pb, i, &fb)) return 1;
        if (fa.kind != fb.kind || fa.visual != fb.visual || fa.text_block != fb.text_block ||
            fa.text_offset != fb.text_offset || fa.text_length != fb.text_length ||
            fa.speaker != fb.speaker) return 1;
        const char *sa = relief_pack_string(&pa, fa.speaker);
        const char *sb = relief_pack_string(&pb, fb.speaker);
        if (!sa || !sb || strcmp(sa, sb)) return 1;
        if (fa.kind == RELIEF_FRAME_TEXT) {
            const char *ta = relief_pack_text(&pa, &fa);
            const char *tb = relief_pack_text(&pb, &fb);
            if (!ta || !tb || strcmp(ta, tb)) return 1;
            text_bytes += fa.text_length;
        }
    }
    for (uint32_t i = 0; i < pa.visual_count; ++i) {
        relief_visual_record_t va, vb;
        if (!relief_pack_visual(&pa, i, &va) || !relief_pack_visual(&pb, i, &vb)) return 1;
        if (va.first_layer != vb.first_layer || va.layer_count != vb.layer_count) return 1;
        for (uint32_t j = 0; j < va.layer_count; ++j) {
            relief_layer_record_t la, lb;
            if (!relief_pack_layer(&pa, va.first_layer + j, &la) ||
                !relief_pack_layer(&pb, vb.first_layer + j, &lb)) return 1;
            if (la.image != lb.image || la.x != lb.x || la.y != lb.y ||
                la.width != lb.width || la.height != lb.height || la.opacity != lb.opacity) return 1;
        }
    }
    for (uint32_t i = 0; i < pa.gallery_count; ++i) {
        relief_gallery_record_t ga, gb;
        if (!relief_pack_gallery(&pa, i, &ga) || !relief_pack_gallery(&pb, i, &gb)) return 1;
        if (ga.image != gb.image || ga.group != gb.group) return 1;
        if (strcmp(relief_pack_string(&pa, ga.name_str), relief_pack_string(&pb, gb.name_str))) return 1;
    }
    printf("PASS v3/v4 equivalence: %u frames, %llu text bytes, %u visuals, %u layers, %u gallery\n",
           (unsigned)pa.frame_count, text_bytes, (unsigned)pa.visual_count,
           (unsigned)pa.counts[4], (unsigned)pa.gallery_count);
    return 0;
}

