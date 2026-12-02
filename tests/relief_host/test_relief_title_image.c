// Host gate for the real title artwork: bind the checked-in pack, decode the
// title image through the production compositor, and report first-frame pixels.
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "relief_image.h"

static uint8_t *read_file(const char *path, size_t *size)
{
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    if (fseek(f, 0, SEEK_END) != 0) { fclose(f); return NULL; }
    long n = ftell(f);
    if (n <= 0 || fseek(f, 0, SEEK_SET) != 0) { fclose(f); return NULL; }
    uint8_t *buf = malloc((size_t)n);
    if (!buf) { fclose(f); return NULL; }
    if (fread(buf, 1, (size_t)n, f) != (size_t)n) { free(buf); fclose(f); return NULL; }
    fclose(f);
    *size = (size_t)n;
    return buf;
}

static unsigned luma(uint16_t p)
{
    unsigned r = (p >> 11) & 0x1f, g = (p >> 5) & 0x3f, b = p & 0x1f;
    return r * 8 * 3 + g * 4 * 4 + b * 8 * 3;
}

int main(int argc, char **argv)
{
    if (argc != 3) {
        fprintf(stderr, "usage: %s relief_script.bin relief_images.bin\n", argv[0]);
        return 2;
    }
    size_t script_size = 0, image_size = 0;
    uint8_t *script = read_file(argv[1], &script_size);
    uint8_t *images = read_file(argv[2], &image_size);
    if (!script || !images) { fprintf(stderr, "read failed\n"); return 2; }

    if (!relief_image_bind_bundle(script, script_size, images, image_size)) {
        fprintf(stderr, "bind failed\n");
        return 1;
    }
    if (!relief_image_init(NULL)) { fprintf(stderr, "init failed\n"); return 1; }
    uint32_t id = 0;
    if (!relief_image_title(0, &id)) { fprintf(stderr, "no title image\n"); return 1; }
    if (!relief_image_show_asset_full(id)) { fprintf(stderr, "title decode failed\n"); return 1; }

    unsigned black = 0, nonblack = 0, distinct = 0;
    uint16_t seen[64];
    uint64_t sum = 0;
    unsigned min = 0xffff, max = 0;
    for (unsigned y = 0; y < 192; ++y) {
        for (unsigned x = 0; x < 256; ++x) {
            uint16_t p = relief_image_pixel(x, y);
            unsigned l = luma(p);
            if (p == 0) ++black; else ++nonblack;
            if (l < min) min = l;
            if (l > max) max = l;
            sum += l;
            bool found = false;
            for (unsigned i = 0; i < distinct; ++i) if (seen[i] == p) { found = true; break; }
            if (!found && distinct < 64) seen[distinct++] = p;
        }
    }
    relief_image_stats_t st;
    relief_image_stats(&st);
    printf("title id=%u renders=%u jpeg=%u crc=%u\n", id, st.renders, st.jpeg_decodes, st.crc_checks);
    printf("pixels nonblack=%u black=%u distinct>=%u min=%u max=%u mean=%llu\n",
           nonblack, black, distinct, min, max, (unsigned long long)(sum / (256u * 192u)));
    printf("p(160,60)=%04x p(160,120)=%04x p(160,180)=%04x p(10,10)=%04x\n",
           relief_image_pixel(160, 60), relief_image_pixel(160, 120),
           relief_image_pixel(160, 180), relief_image_pixel(10, 10));

    static const char ramp[] = " .:-=+*#%@";
    for (unsigned gy = 0; gy < 12; ++gy) {
        for (unsigned gx = 0; gx < 32; ++gx) {
            unsigned x = gx * 8 + 4, y = gy * 16 + 6;   // source canvas is 256x192
            unsigned l = luma(relief_image_pixel(x, y));
            putchar(ramp[l * 9u / 2496u]);
        }
        putchar('\n');
    }
    for (unsigned band = 0; band < 8; ++band) {
        unsigned bblack = 0;
        for (unsigned y = band * 24; y < band * 24 + 24; ++y)
            for (unsigned x = 0; x < 256; ++x)
                if (relief_image_pixel(x, y) == 0) ++bblack;
        printf("band %u black=%u\n", band, bblack);
    }
    if (nonblack < 256u * 192u * 95u / 100u) {
        fprintf(stderr, "FAIL: most of the title frame is black\n");
        return 1;
    }
    puts("PASS title first frame is non-black");
    return 0;
}

