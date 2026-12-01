#include "ginka_pack.h"
#include <stdio.h>
#include <stdlib.h>

int main(int argc, char **argv) {
    if (argc != 2) return 2;
    FILE *f = fopen(argv[1], "rb");
    if (!f) return 3;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    unsigned char *buf = malloc((size_t)n);
    if (!buf) return 4;
    if (fread(buf, 1, (size_t)n, f) != (size_t)n) return 5;
    fclose(f);
    ginka_pack_t pack;
    ginka_pack_result_t r = ginka_pack_open(&pack, buf, (size_t)n);
    printf("open=%d (%s) nodes=%u frames=%u assets=%u files=%u chapters=%u\n",
           (int)r, ginka_pack_result_str(r), pack.node_count, pack.frame_count,
           pack.asset_count, pack.file_count, pack.chapter_count);
    if (r != GINKA_PACK_OK) return 1;
    for (uint32_t i = 0; i < pack.node_count; ++i) {
        ginka_node_t node;
        if (!ginka_pack_get_node(&pack, i, &node)) { printf("bad node %u\n", i); return 1; }
        if (i < 3) printf("node %u %s frames=%u choices=%u next=%u\n", i, node.title, node.frame_count, node.choice_count, node.next_count);
    }
    ginka_frame_t frame;
    if (!ginka_pack_get_frame(&pack, 0, &frame)) { printf("bad frame\n"); return 1; }
    printf("frame0 speaker=%s text=%s bg=%u sprites=%u\n", frame.speaker, frame.text, frame.bg_asset, frame.sprite_count);
    free(buf);
    return 0;
}
