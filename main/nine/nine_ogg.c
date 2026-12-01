#include "nine_ogg.h"
#include <string.h>

static uint32_t rd16(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8; }
static uint32_t rd32(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
static uint64_t rd64(const uint8_t *p) { return (uint64_t)rd32(p) | (uint64_t)rd32(p + 4) << 32; }
static bool range(size_t total, size_t off, size_t len) { return off <= total && len <= total - off; }
static const char *err(const char *s) { return s; }

static uint32_t ogg_crc(const uint8_t *p, size_t n)
{
    uint32_t c = 0;
    for (size_t i = 0; i < n; ++i) {
        uint8_t b = (i >= 22 && i < 26) ? 0 : p[i];
        c ^= (uint32_t)b << 24;
        for (unsigned k = 0; k < 8; ++k)
            c = (c & 0x80000000u) ? ((c << 1) ^ 0x04c11db7u) : (c << 1);
    }
    return c;
}

static int load_page(nine_ogg_reader_t *r, const char **error)
{
    if (!range(r->size, r->pos, 27) || memcmp(r->data + r->pos, "OggS", 4)) {
        if (error) *error = err("Ogg capture/header");
        return -1;
    }
    const uint8_t *p = r->data + r->pos;
    const uint8_t ht = p[5];
    const uint64_t gran = rd64(p + 6);
    const uint32_t serial = rd32(p + 14), seq = rd32(p + 18), crc = rd32(p + 22);
    const uint8_t nseg = p[26];
    if (p[4] != 0 || !range(r->size, r->pos, 27u + nseg)) {
        if (error) *error = err("Ogg page header/version");
        return -1;
    }
    size_t body = 0;
    for (unsigned i = 0; i < nseg; ++i) body += p[27 + i];
    if (!range(r->size, r->pos, 27u + nseg + body)) {
        if (error) *error = err("Ogg page truncated");
        return -1;
    }
    if (ogg_crc(p, 27u + nseg + body) != crc) {
        if (error) *error = err("Ogg page CRC");
        return -1;
    }
    if (serial != r->serial || seq != r->next_seq) {
        if (error) *error = err("Ogg serial/sequence");
        return -1;
    }
    ++r->next_seq;
    if ((ht & 1u) && !r->packet_open) {
        if (error) *error = err("Ogg continuation without packet");
        return -1;
    }
    if (!(ht & 1u) && r->packet_open) {
        if (error) *error = err("Ogg missing continuation");
        return -1;
    }
    if (ht & 4u) r->eos = true;
    r->page_start = r->pos;
    r->page_body = r->pos + 27u + nseg;
    r->page_end = r->pos + 27u + nseg + (uint32_t)body;
    r->page_nseg = nseg;
    r->page_seg_index = 0;
    r->page_body_offset = 0;
    memcpy(r->page_seg, p + 27, nseg);
    r->page_active = true;
    if (gran != UINT64_MAX && gran != 0xffffffffffffffffULL && gran > r->last_granule)
        r->last_granule = (uint32_t)gran;
    return 0;
}

static int next_raw(nine_ogg_reader_t *r, const uint8_t **packet, size_t *length,
                    const char **error)
{
    if (!r) return -1;
    for (;;) {
        if (!r->page_active) {
            if (r->done || r->pos == r->size) { r->done = true; return 1; }
            const int lr = load_page(r, error);
            if (lr != 0) return lr;
        }
        while (r->page_seg_index < r->page_nseg) {
            const size_t n = r->page_seg[r->page_seg_index++];
            if (n > NINE_OGG_MAX_PACKET - r->packet_len) {
                if (error) *error = err("Ogg packet exceeds workspace");
                return -1;
            }
            memcpy(r->packet + r->packet_len, r->data + r->page_body + r->page_body_offset, n);
            r->packet_len += n;
            r->page_body_offset = (uint16_t)(r->page_body_offset + n);
            if (n < 255) {
                *packet = r->packet;
                *length = r->packet_len;
                r->packet_len = 0;
                r->packet_open = false;
                if (r->page_seg_index == r->page_nseg) {
                    r->pos = r->page_end;
                    r->page_active = false;
                    if (r->eos && r->pos < r->size) {
                        if (error) *error = err("Ogg data after EOS");
                        return -1;
                    }
                    if (r->pos == r->size) r->done = true;
                }
                return 0;
            }
            r->packet_open = true;
        }
        r->pos = r->page_end;
        r->page_active = false;
        if (r->eos && r->pos < r->size) {
            if (error) *error = err("Ogg data after EOS");
            return -1;
        }
        if (r->pos == r->size) {
            if (r->packet_open) { if (error) *error = err("Ogg truncated packet"); return -1; }
            r->done = true;
            return 1;
        }
    }
}

static uint32_t toc_samples(const uint8_t *p, size_t n, bool *ok)
{
    static const uint32_t f10_60[4] = { 480, 960, 1920, 2880 };
    static const uint32_t f10_20[2] = { 480, 960 };
    static const uint32_t f2_5_20[4] = { 120, 240, 480, 960 };
    *ok = false;
    if (!p || !n) return 0;
    const uint8_t toc = p[0], cfg = toc >> 3, code = toc & 3u;
    uint32_t frames;
    if (code == 0) frames = 1;
    else if (code == 1 || code == 2) frames = 2;
    else frames = n > 1 ? (p[1] & 0x3f) : 0;
    if (!frames) return 0;
    uint32_t frame;
    if (cfg < 12) frame = f10_60[cfg & 3];
    else if (cfg < 16) frame = f10_20[cfg & 1];
    else frame = f2_5_20[cfg & 3];
    *ok = true;
    return frame * frames;
}

bool nine_ogg_reader_init(nine_ogg_reader_t *r, const uint8_t *data, size_t size,
                          uint32_t serial, uint32_t pre_skip, uint32_t max_frame,
                          const char **error)
{
    if (!r || !data || size < 27 || memcmp(data, "OggS", 4)) return false;
    memset(r, 0, sizeof(*r));
    r->data = data; r->size = size; r->serial = serial; r->pre_skip = pre_skip;
    r->max_frame = max_frame ? max_frame : NINE_OGG_MAX_FRAME;
    const uint8_t *pkt = NULL; size_t len = 0;
    if (next_raw(r, &pkt, &len, error) != 0) return false;
    if (len < 19 || memcmp(pkt, "OpusHead", 8) || pkt[8] != 1) {
        if (error) *error = err("OpusHead");
        return false;
    }
    const uint8_t ch = pkt[9];
    if ((ch != 1 && ch != 2) || pkt[18] != 0) {
        if (error) *error = err("Opus channel mapping");
        return false;
    }
    r->pre_skip = rd16(pkt + 10);
    r->channels = ch;
    r->input_rate = rd32(pkt + 12);
    r->gain_q8 = (uint32_t)(int32_t)(int16_t)rd16(pkt + 16);
    r->mapping = pkt[18];
    if (next_raw(r, &pkt, &len, error) != 0) return false;
    if (len < 8 || memcmp(pkt, "OpusTags", 8)) {
        if (error) *error = err("OpusTags");
        return false;
    }
    return true;
}

int nine_ogg_next_packet(nine_ogg_reader_t *r, const uint8_t **packet,
                         size_t *len, const char **error)
{
    if (!r || !packet || !len) return -1;
    const int rc = next_raw(r, packet, len, error);
    if (rc != 0) return rc;
    bool ok = false;
    const uint32_t samples = toc_samples(*packet, *len, &ok);
    if (!ok || samples > r->max_frame) {
        if (error) *error = err("Opus packet TOC/frame exceeds bound");
        return -1;
    }
    return 0;
}

bool nine_ogg_scan(const uint8_t *data, size_t size, nine_ogg_info_t *out,
                   const char **error)
{
    if (!out || !data || size < 27 || memcmp(data, "OggS", 4)) return false;
    memset(out, 0, sizeof(*out));
    const uint32_t serial = rd32(data + 14);
    nine_ogg_reader_t r;
    if (!nine_ogg_reader_init(&r, data, size, serial, 0, NINE_OGG_MAX_FRAME, error)) return false;
    out->serial = serial;
    out->pre_skip = r.pre_skip;
    out->channels = r.channels;
    out->input_rate = r.input_rate;
    out->gain_q8 = r.gain_q8;
    out->mapping = r.mapping;
    const uint8_t *pkt;
    size_t len;
    int rc;
    while ((rc = nine_ogg_next_packet(&r, &pkt, &len, error)) == 0) {
        if (len > out->max_packet) out->max_packet = (uint32_t)len;
        bool ok = false;
        const uint32_t samples = toc_samples(pkt, len, &ok);
        if (!ok) { if (error) *error = err("Opus packet TOC"); return false; }
        if (samples > out->max_frame_samples) out->max_frame_samples = samples;
        out->packet_samples += samples;
        ++out->packets;
    }
    if (rc < 0 || !r.eos) return false;
    out->last_granule = r.last_granule;
    out->pages = r.next_seq;
    out->eos = true;
    return true;
}
