// Offline tier-pack media gate: bind + validate every image record.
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
    if (argc != 3) return 2;
    size_t ss = 0, is = 0;
    uint8_t *script = read_file(argv[1], &ss);
    uint8_t *images = read_file(argv[2], &is);
    if (!script || !images) return 2;
    if (!relief_image_bind_bundle(script, ss, images, is)) {
        fprintf(stderr, "bind failed\n"); return 1;
    }
    if (!relief_image_init(NULL)) { fprintf(stderr, "init failed\n"); return 1; }
    uint32_t count = relief_image_asset_count();
    for (uint32_t i = 0; i < count; ++i) {
        if (!relief_image_validate_asset(i)) {
            fprintf(stderr, "image %u invalid\n", i); return 1;
        }
    }
    printf("PASS tier media: %u images validated\n", count);
    return 0;
}

