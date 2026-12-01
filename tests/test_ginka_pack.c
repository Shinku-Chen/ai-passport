#include "ginka_pack.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int fail(const char *msg) { printf("FAIL: %s\n", msg); return 1; }

int main(int argc, char **argv) {
    if (argc != 2) return 2;
    FILE *f = fopen(argv[1], "rb");
    if (!f) return 3;
    fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
    unsigned char *data = malloc((size_t)n);
    if (!data) return 4;
    if (fread(data, 1, (size_t)n, f) != (size_t)n) return 5;
    fclose(f);
    ginka_pack_t pack;
    if (ginka_pack_open(&pack, data, (size_t)n) != GINKA_PACK_OK) return fail("valid pack rejected");
    if (pack.view_w != 256 || pack.view_h != 144) return fail("view size");
    if (pack.node_count != 25 || pack.frame_count != 1346) return fail("counts");

    unsigned char *bad = malloc((size_t)n);
    if (!bad) return 6;
    memcpy(bad, data, (size_t)n);
    bad[0] ^= 0xFF;
    if (ginka_pack_open(&pack, bad, (size_t)n) != GINKA_PACK_ERR_MAGIC) return fail("magic not rejected");
    memcpy(bad, data, (size_t)n);
    bad[24] ^= 0x01;
    if (ginka_pack_open(&pack, bad, (size_t)n) != GINKA_PACK_ERR_CRC) return fail("crc not rejected");
    memcpy(bad, data, (size_t)n);
    bad[200] ^= 0x01;
    if (ginka_pack_open(&pack, bad, (size_t)n) != GINKA_PACK_ERR_CRC) return fail("header crc not rejected");
    if (ginka_pack_open(&pack, data, 100) != GINKA_PACK_ERR_TOO_SMALL) return fail("truncation not rejected");
    printf("PASS\n");
    free(bad);
    free(data);
    return 0;
}
