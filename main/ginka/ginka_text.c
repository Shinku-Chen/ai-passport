#include "ginka_text.h"

#include <string.h>

int ginka_text_utf8_decode(const char *text, uint32_t *codepoint)
{
    const uint8_t *s = (const uint8_t *)text;
    if (!s || !s[0]) {
        if (codepoint) *codepoint = 0;
        return 0;
    }
    if (s[0] < 0x80u) {
        if (codepoint) *codepoint = s[0];
        return 1;
    }
    if ((s[0] & 0xE0u) == 0xC0u && (s[1] & 0xC0u) == 0x80u) {
        if (codepoint) *codepoint = ((uint32_t)(s[0] & 0x1Fu) << 6) | (uint32_t)(s[1] & 0x3Fu);
        return 2;
    }
    if ((s[0] & 0xF0u) == 0xE0u && (s[1] & 0xC0u) == 0x80u && (s[2] & 0xC0u) == 0x80u) {
        if (codepoint) *codepoint = ((uint32_t)(s[0] & 0x0Fu) << 12) | ((uint32_t)(s[1] & 0x3Fu) << 6) | (uint32_t)(s[2] & 0x3Fu);
        return 3;
    }
    if ((s[0] & 0xF8u) == 0xF0u && (s[1] & 0xC0u) == 0x80u && (s[2] & 0xC0u) == 0x80u && (s[3] & 0xC0u) == 0x80u) {
        if (codepoint) *codepoint = ((uint32_t)(s[0] & 0x07u) << 18) | ((uint32_t)(s[1] & 0x3Fu) << 12) | ((uint32_t)(s[2] & 0x3Fu) << 6) | (uint32_t)(s[3] & 0x3Fu);
        return 4;
    }
    if (codepoint) *codepoint = 0xFFFDu;
    return 1;
}

int ginka_text_utf8_encode(uint32_t codepoint, char *out)
{
    if (!out) return 0;
    if (codepoint < 0x80u) {
        out[0] = (char)codepoint;
        return 1;
    }
    if (codepoint < 0x800u) {
        out[0] = (char)(0xC0u | (codepoint >> 6));
        out[1] = (char)(0x80u | (codepoint & 0x3Fu));
        return 2;
    }
    if (codepoint < 0x10000u) {
        out[0] = (char)(0xE0u | (codepoint >> 12));
        out[1] = (char)(0x80u | ((codepoint >> 6) & 0x3Fu));
        out[2] = (char)(0x80u | (codepoint & 0x3Fu));
        return 3;
    }
    out[0] = (char)(0xF0u | (codepoint >> 18));
    out[1] = (char)(0x80u | ((codepoint >> 12) & 0x3Fu));
    out[2] = (char)(0x80u | ((codepoint >> 6) & 0x3Fu));
    out[3] = (char)(0x80u | (codepoint & 0x3Fu));
    return 4;
}

bool ginka_text_is_closing(uint32_t cp)
{
    switch (cp) {
    case 0x3001: case 0x3002: case 0xFF0C: case 0xFF01: case 0xFF1F:
    case 0xFF1B: case 0xFF1A: case 0x300D: case 0x300F: case 0xFF09:
    case 0x3011: case 0x300B: case 0x3009: case 0x2026: case 0x2014:
    case 0x201D: case 0x2019: case 0xFF5E: case 0x002C: case 0x002E:
    case 0x0021: case 0x003F: case 0x003B: case 0x003A: case 0x0029:
    case 0x005D: case 0x007D:
        return true;
    default:
        return false;
    }
}

uint16_t ginka_text_default_width(void *ctx, uint32_t codepoint)
{
    (void)ctx;
    if (codepoint < 0x80u) return 8u;
    return 16u;
}

int ginka_text_paginate(const char *text, ginka_text_width_fn width, void *ctx,
                        uint16_t max_width, uint8_t max_lines,
                        ginka_text_page_t *pages, int max_pages)
{
    if (!text || !pages || max_pages <= 0 || max_width == 0u || max_lines == 0u) return -1;
    if (!width) width = ginka_text_default_width;
    int page_count = 0;
    uint32_t pos = 0;
    uint32_t line_width = 0;
    uint8_t line_count = 1;
    pages[0].start = 0;
    pages[0].end = 0;
    pages[0].lines = 0;

    while (text[pos]) {
        uint32_t cp = 0;
        int bytes = ginka_text_utf8_decode(text + pos, &cp);
        if (bytes <= 0) break;
        uint16_t w = width(ctx, cp);
        if (w == 0u) w = 1u;

        if (cp == '\n') {
            if (line_count >= max_lines) {
                pages[page_count].end = pos + (uint32_t)bytes;
                pages[page_count].lines = line_count;
                if (++page_count >= max_pages) return -1;
                pages[page_count].start = pos + (uint32_t)bytes;
                pages[page_count].end = pages[page_count].start;
                pages[page_count].lines = 0;
                line_count = 0;
                line_width = 0;
            } else {
                line_count++;
                line_width = 0;
            }
            pos += (uint32_t)bytes;
            continue;
        }

        bool fits = line_width == 0u || (uint32_t)line_width + w <= max_width;
        if (!fits && ginka_text_is_closing(cp) && (uint32_t)line_width + w <= (uint32_t)max_width + 16u) {
            fits = true;
        }
        if (!fits) {
            if (line_count >= max_lines) {
                pages[page_count].end = pos;
                pages[page_count].lines = line_count;
                if (++page_count >= max_pages) return -1;
                pages[page_count].start = pos;
                pages[page_count].end = pos;
                pages[page_count].lines = 0;
                line_count = 0;
                line_width = 0;
                continue;
            }
            line_count++;
            line_width = 0;
            continue;
        }

        line_width += w;
        pos += (uint32_t)bytes;
    }

    pages[page_count].end = pos;
    pages[page_count].lines = line_count;
    return page_count + 1;
}

int ginka_text_render_page(const char *text, const ginka_text_page_t *page,
                           ginka_text_width_fn width, void *ctx,
                           uint16_t max_width, char *out, size_t out_size)
{
    if (!text || !page || !out || out_size == 0u) return -1;
    if (!width) width = ginka_text_default_width;
    size_t used = 0;
    uint32_t pos = page->start;
    uint32_t line_width = 0;
    while (pos < page->end && text[pos]) {
        uint32_t cp = 0;
        int bytes = ginka_text_utf8_decode(text + pos, &cp);
        if (bytes <= 0) break;
        uint16_t w = width(ctx, cp);
        if (w == 0u) w = 1u;
        if (cp == '\n') {
            if (used + 1u >= out_size) return -1;
            out[used++] = '\n';
            line_width = 0;
            pos += (uint32_t)bytes;
            continue;
        }
        bool fits = line_width == 0u || (uint32_t)line_width + w <= max_width;
        if (!fits && ginka_text_is_closing(cp) && (uint32_t)line_width + w <= (uint32_t)max_width + 16u) {
            fits = true;
        }
        if (!fits) {
            if (used + 1u >= out_size) return -1;
            out[used++] = '\n';
            line_width = 0;
            continue;
        }
        if (used + (size_t)bytes >= out_size) return -1;
        memcpy(out + used, text + pos, (size_t)bytes);
        used += (size_t)bytes;
        line_width += w;
        pos += (uint32_t)bytes;
    }
    out[used] = 0;
    return (int)used;
}
