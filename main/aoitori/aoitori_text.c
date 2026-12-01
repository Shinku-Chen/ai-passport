// main/aoitori/aoitori_text.c —— UTF-8 分页，不依赖 LVGL。
#include "aoitori_text.h"

#include <string.h>

size_t aoi_utf8_len(const char *s, size_t remain)
{
    if (!s || !remain) return 1;
    const unsigned char c = (unsigned char)s[0];
    size_t n = 1;
    if (c >= 0xF0) n = 4;
    else if (c >= 0xE0) n = 3;
    else if (c >= 0xC0) n = 2;
    if (n > remain) n = 1;
    if (n == 1) return 1;
    for (size_t i = 1; i < n; ++i) {
        if (((unsigned char)s[i] & 0xC0) != 0x80) return 1;
    }
    return n;
}

uint32_t aoi_utf8_decode(const char *s, size_t remain, size_t *used)
{
    const size_t n = aoi_utf8_len(s, remain);
    if (used) *used = n;
    const unsigned char *p = (const unsigned char *)s;
    if (n == 1) return p[0];
    if (n == 2) return ((uint32_t)(p[0] & 0x1F) << 6) | (p[1] & 0x3F);
    if (n == 3) return ((uint32_t)(p[0] & 0x0F) << 12) |
                       ((uint32_t)(p[1] & 0x3F) << 6) | (p[2] & 0x3F);
    return ((uint32_t)(p[0] & 0x07) << 18) | ((uint32_t)(p[1] & 0x3F) << 12) |
           ((uint32_t)(p[2] & 0x3F) << 6) | (p[3] & 0x3F);
}

bool aoi_is_line_start_forbidden(uint32_t cp)
{
    switch (cp) {
    case 0x3001: // 、
    case 0x3002: // 。
    case 0xFF0C: // ，
    case 0xFF0E: // ．
    case 0x300D: // 」
    case 0x300F: // 』
    case 0x3011: // 】
    case 0xFF01: // ！
    case 0xFF1F: // ？
    case 0xFF1A: // ：
    case 0xFF1B: // ；
    case 0x2026: // …
    case 0x2014: // —
    case 0x2015: // ―
    case 0xFF09: // ）
    case 0x3015: // 〕
    case 0x3009: // 〉
    case 0x300B: // 》
    case 0xFF3D: // ］
    case ')': case ']': case '}':
    case ',': case '.': case '!': case '?': case ':': case ';':
        return true;
    default:
        return false;
    }
}

size_t aoi_text_page(const char *text, size_t start_byte, const aoi_layout_t *layout,
                     aoi_glyph_width_fn width, void *ctx,
                     char *out, size_t out_cap, size_t *next_byte, bool *done)
{
    if (next_byte) *next_byte = start_byte;
    if (done) *done = true;
    if (!text || !layout || !width || !out || !out_cap || !layout->max_width ||
        !layout->max_lines) return 0;
    const size_t len = strlen(text);
    if (start_byte > len) start_byte = len;
    size_t pos = start_byte;
    size_t used = 0;
    uint16_t line = 0;
    uint32_t line_w = 0;
    const uint32_t hard = layout->max_width;
    const uint32_t soft = hard > layout->slack ? hard - layout->slack : hard;
    bool at_line_start = true;

    while (pos < len) {
        size_t n = 1;
        const uint32_t cp = aoi_utf8_decode(text + pos, len - pos, &n);
        if (cp == '\r') { pos += n; continue; }
        if (cp == '\n') {
            if (line + 1 >= layout->max_lines) {
                if (next_byte) *next_byte = pos + n;
                if (done) *done = (pos + n) >= len;
                out[used] = 0;
                return used;
            }
            if (used + 1 >= out_cap) break;
            out[used++] = '\n';
            ++line;
            line_w = 0;
            at_line_start = true;
            pos += n;
            continue;
        }
        const uint32_t w = width(ctx, cp);
        // Reserve the trailing closing punctuation before accepting its
        // preceding character. Otherwise a second mark at the hard edge
        // would be forced onto the next line/page despite the soft margin.
        uint32_t tail = 0;
        for (size_t look = pos + n; look < len;) {
            size_t ln;
            const uint32_t next = aoi_utf8_decode(text + look, len - look, &ln);
            if (!aoi_is_line_start_forbidden(next)) break;
            tail += width(ctx, next);
            look += ln;
            if (tail >= hard) break;
        }
        const bool opening = cp == 0x300C || cp == 0x300E || cp == 0x3010 ||
                             cp == '(' || cp == '[' || cp == '{';
        if (opening && !tail && pos + n < len) {
            size_t ln;
            const uint32_t next = aoi_utf8_decode(text + pos + n, len - pos - n, &ln);
            if (next != '\n' && next != '\r') tail = width(ctx, next);
        }
        const bool overflow = !at_line_start &&
            (line_w + w > hard ||
             ((line_w + w > soft || line_w + w + tail > hard) &&
              !aoi_is_line_start_forbidden(cp)));
        if (overflow) {
            if (line + 1 >= layout->max_lines) {
                if (next_byte) *next_byte = pos;
                if (done) *done = false;
                out[used] = 0;
                return used;
            }
            if (used + 1 >= out_cap) break;
            out[used++] = '\n';
            ++line;
            line_w = 0;
            at_line_start = true;
        }
        if (used + n + 1 > out_cap) break;
        memcpy(out + used, text + pos, n);
        used += n;
        line_w += w;
        at_line_start = false;
        pos += n;
    }
    if (next_byte) *next_byte = pos;
    if (done) *done = pos >= len;
    out[used] = 0;
    return used;
}
