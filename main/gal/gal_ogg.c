// main/gal/gal_ogg.c —— Ogg 页/包遍历实现。
#include "gal_ogg.h"

#include <string.h>

static uint32_t rd32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) |
           ((uint32_t)p[3] << 24);
}

bool gal_ogg_walk(const uint8_t *data, uint32_t len, uint8_t *scratch, uint32_t scratch_cap,
                  gal_ogg_packet_cb cb, void *ctx, gal_ogg_info_t *info, uint32_t *packet_count)
{
    if (!data || !scratch || !cb || !info) {
        return false;
    }
    memset(info, 0, sizeof(*info));
    uint32_t count = 0;
    uint32_t i = 0;
    uint32_t have = 0;   // scratch 中已拼好的字节数（跨页包）
    while (i + 27 <= len) {
        if (memcmp(data + i, "OggS", 4) != 0) {
            return false;
        }
        const uint8_t header_type = data[i + 5];
        const uint64_t granule = (uint64_t)rd32(data + i + 6) |
                                 ((uint64_t)rd32(data + i + 10) << 32);
        const uint8_t segs = data[i + 26];
        uint32_t off = i + 27;
        if (off + segs > len) {
            return false;
        }
        uint32_t body = 0;
        for (uint8_t s = 0; s < segs; s++) {
            body += data[off + s];
        }
        off += segs;
        if (off + body > len) {
            return false;
        }
        if (granule != 0 && granule != 0xFFFFFFFFFFFFFFFFull) {
            info->last_granule = granule;
        }
        uint32_t pos = 0;
        for (uint8_t s = 0; s < segs; s++) {
            const uint32_t seg_len = data[off - segs + s];
            if (have + seg_len > scratch_cap) {
                return false;
            }
            memcpy(scratch + have, data + off + pos, seg_len);
            have += seg_len;
            pos += seg_len;
            if (seg_len < 255) {
                // 完整包
                if (info->channels == 0 && have >= 19 && memcmp(scratch, "OpusHead", 8) == 0) {
                    info->version = scratch[8];
                    info->channels = scratch[9] ? scratch[9] : 1;
                    info->pre_skip = (uint32_t)(scratch[10] | (scratch[11] << 8));
                }
                if (!cb(ctx, scratch, have)) {
                    return false;
                }
                count++;
                have = 0;
            }
        }
        i = off + body;
        (void)header_type;
    }
    if (packet_count) {
        *packet_count = count;
    }
    return have == 0;
}

uint64_t gal_ogg_playable_samples(const gal_ogg_info_t *info)
{
    if (!info || info->last_granule <= info->pre_skip) {
        return 0;
    }
    return info->last_granule - info->pre_skip;
}
