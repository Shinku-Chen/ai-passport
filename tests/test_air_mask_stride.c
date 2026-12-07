#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "air_image.h"
#include "air_pack.h"

int main(void)
{
    /* w=10, h=2, each row fully opaque: runs=2, [0 transparent, 10 opaque]. */
    static const uint8_t mask_rle[] = {2, 0, 10, 2, 0, 10};
    air_image_t entry;
    memset(&entry, 0, sizeof(entry));
    entry.kind = AIR_IMG_SPRITE;
    entry.w = 10;
    entry.h = 2;
    entry.mask_off = 0;
    entry.mask_len = sizeof(mask_rle);

    air_pack_t pack;
    memset(&pack, 0, sizeof(pack));
    pack.images = (const uint8_t *)&entry;
    pack.meta.image_count = 1;
    pack.imgdata = mask_rle;

    uint8_t out[8];
    memset(out, 0xAA, sizeof(out));
    int w = 0, h = 0;
    assert(air_mask_expand(&pack, 0, out, sizeof(out), &w, &h));
    assert(w == 10 && h == 2);

    /* stride=(10+7)/8=2; each row is FF C0; padding beyond need stays untouched. */
    const uint8_t expect[4] = {0xFF, 0xC0, 0xFF, 0xC0};
    for (int i = 0; i < 4; ++i) {
        if (out[i] != expect[i]) {
            fprintf(stderr, "byte %d got %02X want %02X\n", i, out[i], expect[i]);
            return 1;
        }
    }
    assert(out[4] == 0xAA);
    puts("air mask stride: PASS");
    return 0;
}
