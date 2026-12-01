// main/yahbs_text.c —— UTF-8 校验/断行/分页。宽度一律以像素计（LVGL 9 的 adv_w 即像素）。
#include "yahbs_text.h"

#include <string.h>

int yahbs_utf8_next(const char *s, uint32_t len, uint32_t *cp)
{
    if (!s || !cp || len == 0) return 0;
    const uint8_t *p = (const uint8_t *)s;
    uint8_t c = p[0];
    if (c < 0x80) { *cp = c; return 1; }
    uint32_t v;
    int n;
    if ((c & 0xE0) == 0xC0) { v = c & 0x1F; n = 2; }
    else if ((c & 0xF0) == 0xE0) { v = c & 0x0F; n = 3; }
    else if ((c & 0xF8) == 0xF0) { v = c & 0x07; n = 4; }
    else return 0;
    if (len < (uint32_t)n) return 0;
    for (int i = 1; i < n; i++) {
        if ((p[i] & 0xC0) != 0x80) return 0;
        v = (v << 6) | (p[i] & 0x3F);
    }
    if ((n == 2 && v < 0x80) || (n == 3 && v < 0x800) ||
        (n == 4 && v < 0x10000) || v > 0x10FFFF ||
        (v >= 0xD800 && v <= 0xDFFF)) {
        return 0;
    }
    *cp = v;
    return n;
}

int yahbs_utf8_prev(const char *s, uint32_t pos, uint32_t *cp)
{
    if (!s || !cp || pos == 0) return 0;
    uint32_t start = pos - 1;
    while (start > 0 && ((uint8_t)s[start] & 0xC0) == 0x80) start--;
    if (start >= pos) return 0;
    uint32_t v;
    int n = yahbs_utf8_next(s + start, pos - start, &v);
    if (n <= 0 || (uint32_t)start + n != pos) return 0;
    *cp = v;
    return (int)(pos - start);
}

static bool is_space(uint32_t cp)
{
    return cp == ' ' || cp == '\t' || cp == 0x3000;
}

static bool is_ascii_word(uint32_t cp)
{
    return (cp >= '0' && cp <= '9') || (cp >= 'A' && cp <= 'Z') ||
           (cp >= 'a' && cp <= 'z') || cp == '_' || cp == '-' || cp == '\'';
}

static bool no_line_start(uint32_t cp)
{
    switch (cp) {
    case 0x3001: case 0x3002: case 0xFF0C: case 0xFF0E: case 0xFF1A:
    case 0xFF1B: case 0xFF01: case 0xFF1F: case 0x2026: case 0x2014:
    case 0x300D: case 0x300F: case 0x3011: case 0x300B: case 0x3009:
    case 0x3007: case 0xFF09: case 0x005D: case 0x007D: case 0x0029:
    case 0x002C: case 0x002E: case 0x003A: case 0x003B: case 0x0021:
    case 0x003F: case 0x201D: case 0x2019: case 0xFF3D: case 0xFF3B:
        return true;
    default:
        return false;
    }
}

static bool no_line_end(uint32_t cp)
{
    switch (cp) {
    case 0x300C: case 0x300E: case 0x3010: case 0x300A: case 0x3008:
    case 0x3005: case 0xFF08: case 0x005B: case 0x007B: case 0x0028:
    case 0x201C: case 0x2018:
        return true;
    default:
        return false;
    }
}

static int adv_of(const yahbs_metrics_t *m, uint32_t cp, uint32_t *missing)
{
    int a = m->advance(m->ctx, cp);
    if (a <= 0 && missing) *missing = cp;
    return a;
}

int yahbs_text_width(const char *text, uint32_t len, const yahbs_metrics_t *m,
                     uint32_t *missing_cp)
{
    if (!text || !m || !m->advance) return -1;
    uint32_t off = 0;
    int width = 0;
    while (off < len) {
        uint32_t cp = 0;
        int n = yahbs_utf8_next(text + off, len - off, &cp);
        if (n <= 0) return -1;
        int a = adv_of(m, cp, missing_cp);
        if (a <= 0) return -1;
        width += a;
        off += (uint32_t)n;
    }
    return width;
}

// Move a tentative line end back to a safer boundary (kinsoku / Latin word).
static uint32_t back_up_break(const char *text, uint32_t start, uint32_t end,
                              uint32_t next_cp, bool have_next)
{
    if (end <= start) return end;
    uint32_t pos = end;
    uint32_t last_cp = 0;
    int n = yahbs_utf8_prev(text, pos, &last_cp);
    if (n > 0 && no_line_end(last_cp)) {
        pos -= (uint32_t)n;
        if (pos <= start) return end;
    }
    if (have_next && no_line_start(next_cp)) {
        uint32_t prev = 0;
        int pn = yahbs_utf8_prev(text, pos, &prev);
        if (pn > 0 && pos - (uint32_t)pn > start && !is_space(prev)) {
            pos -= (uint32_t)pn;
        }
    }
    uint32_t left_cp = 0, right_cp = have_next ? next_cp : 0;
    (void)yahbs_utf8_prev(text, pos, &left_cp);
    if (is_ascii_word(left_cp) && is_ascii_word(right_cp)) {
        uint32_t p = pos;
        while (p > start) {
            uint32_t c = 0;
            int pn = yahbs_utf8_prev(text, p, &c);
            if (pn <= 0) break;
            if (is_space(c)) return p;
            p -= (uint32_t)pn;
        }
    }
    return pos;
}

static bool line_width(const char *text, uint32_t start, uint32_t end,
                       const yahbs_metrics_t *m, int *width, uint32_t *missing)
{
    int w = 0;
    uint32_t p = start;
    while (p < end) {
        uint32_t cp = 0;
        int n = yahbs_utf8_next(text + p, end - p, &cp);
        if (n <= 0) return false;
        int a = adv_of(m, cp, missing);
        if (a <= 0) return false;
        w += a;
        p += (uint32_t)n;
    }
    *width = w;
    return true;
}

bool yahbs_text_paginate(const char *text, uint32_t len, const yahbs_metrics_t *m,
                         int max_width, int max_lines, yahbs_paginated_t *out)
{
    if (!text || !m || !m->advance || !out || m->line_height <= 0 ||
        max_width <= 0 || max_lines <= 0 || max_lines > YAHBS_MAX_LINES ||
        len > YAHBS_TEXT_MAX) {
        return false;
    }
    memset(out, 0, sizeof(*out));
    out->text_len = len;

    uint32_t pos = 0;
    while (pos < len) {
        if (out->page_count >= YAHBS_MAX_PAGES) return false;
        yahbs_page_t *pg = &out->pages[out->page_count];
        uint32_t line_start = pos;
        for (int li = 0; li < max_lines && line_start < len; li++) {
            uint32_t p = line_start;
            int width = 0;
            uint32_t last_space = line_start;
            int last_space_width = 0;
            bool hard_break = false;
            while (p < len) {
                uint32_t cp = 0;
                int n = yahbs_utf8_next(text + p, len - p, &cp);
                if (n <= 0) return false;
                if (cp == 10) { hard_break = true; break; }
                int a = adv_of(m, cp, &out->missing_cp);
                if (a <= 0) return false;
                if (width + a > max_width && p > line_start) break;
                width += a;
                p += (uint32_t)n;
                if (is_space(cp)) {
                    last_space = p;
                    last_space_width = width;
                }
            }
            uint32_t line_end = p;
            int final_width = width;
            if (!hard_break && line_end < len) {
                uint32_t next_cp = 0;
                bool have_next = yahbs_utf8_next(text + line_end, len - line_end,
                                                 &next_cp) > 0;
                bool use_space = last_space > line_start &&
                                 (width - last_space_width) <= max_width / 3;
                uint32_t candidate = use_space ? last_space
                                               : back_up_break(text, line_start, line_end,
                                                               next_cp, have_next);
                if (candidate > line_start && candidate < line_end) {
                    int w = 0;
                    if (!line_width(text, line_start, candidate, m, &w, &out->missing_cp)) {
                        return false;
                    }
                    line_end = candidate;
                    final_width = w;
                }
            }
            if (line_end <= line_start) {
                uint32_t cp = 0;
                int n = yahbs_utf8_next(text + p, len - p, &cp);
                if (n <= 0) return false;
                line_end = p + (uint32_t)n;
                final_width = max_width;
                hard_break = false;
            }
            yahbs_line_t *ln = &pg->lines[pg->line_count++];
            ln->start = (uint16_t)line_start;
            ln->end = (uint16_t)line_end;
            ln->width = (uint16_t)(final_width > 0xFFFF ? 0xFFFF : final_width);
            line_start = line_end;
            if (hard_break) {
                if (line_start < len && text[line_start] == 10) line_start++;
                break;
            }
        }
        pg->end = (uint16_t)line_start;
        if (pg->line_count == 0) return false;
        out->page_count++;
        pos = line_start;
    }
    if (len == 0) {
        out->page_count = 1;
        out->pages[0].line_count = 0;
        out->pages[0].end = 0;
    }
    return true;
}

bool yahbs_text_page_copy(const char *text, const yahbs_paginated_t *pg,
                          uint32_t page, char *dst, size_t cap)
{
    if (!text || !pg || !dst || page >= pg->page_count || cap == 0) return false;
    size_t out = 0;
    const yahbs_page_t *p = &pg->pages[page];
    for (int i = 0; i < p->line_count; i++) {
        const yahbs_line_t *ln = &p->lines[i];
        size_t n = (size_t)(ln->end - ln->start);
        if (out + (i ? 1 : 0) + n + 1 > cap) return false;
        if (i) dst[out++] = '\n';
        memcpy(dst + out, text + ln->start, n);
        out += n;
    }
    dst[out] = 0;
    return true;
}
