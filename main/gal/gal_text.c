// main/gal/gal_text.c —— 文本排版纯逻辑实现。
#include "gal_text.h"

#include <stdbool.h>
#include <string.h>

// 判断 UTF-8 字符是否为“半角”：ASCII 与半角片假名（U+FF61..U+FF9F）。其余按全角算。
static bool codepoint_half_width(uint32_t cp)
{
    if (cp < 0x80u) return true;
    if (cp >= 0xFF61u && cp <= 0xFF9Fu) return true;
    return false;
}

// 行首禁则：这些标点不允许出现在行首，遇到时把它拉回上一行。
static bool no_line_start(uint32_t cp)
{
    switch (cp) {
    case 0x3001:   // 、
    case 0x3002:   // 。
    case 0xFF0C:   // ，
    case 0xFF0E:   // ．
    case 0xFF01:   // ！
    case 0xFF1F:   // ？
    case 0xFF1A:   // ：
    case 0xFF1B:   // ；
    case 0xFF09:   // )
    case 0x300D:   // 」
    case 0x300F:   // 』
    case 0x3011:   // 】
    case 0x300B:   // 》
    case 0x3009:   // 〉
    case 0x2026:   // …
    case 0x2015:   // ―
    case 0x2014:   // —
    case 0x30FB:   // ・
    case 0xFF5D:   // }
    case 0x3015:   // 〕
        return true;
    default:
        return false;
    }
}

static uint32_t utf8_next(const char *s, size_t len, size_t *pos)
{
    const uint8_t *p = (const uint8_t *)s;
    const size_t i = *pos;
    if (i >= len) return 0;
    const uint8_t lead = p[i];
    uint32_t cp = lead;
    size_t step = 1;
    if ((lead & 0xE0u) == 0xC0u) {
        cp = lead & 0x1Fu;
        step = 2;
    } else if ((lead & 0xF0u) == 0xE0u) {
        cp = lead & 0x0Fu;
        step = 3;
    } else if ((lead & 0xF8u) == 0xF0u) {
        cp = lead & 0x07u;
        step = 4;
    } else if (lead >= 0x80u) {
        *pos = i + 1;
        return 0xFFFDu;
    }
    if (i + step > len) {
        *pos = len;
        return 0xFFFDu;
    }
    for (size_t k = 1; k < step; ++k) {
        if ((p[i + k] & 0xC0u) != 0x80u) {
            *pos = i + 1;
            return 0xFFFDu;
        }
        cp = (cp << 6) | (p[i + k] & 0x3Fu);
    }
    *pos = i + step;
    return cp;
}

int gal_text_pages(const char *utf8, int units_per_line, int lines_per_page, uint32_t *offsets,
                   uint32_t *ends, int max_offsets)
{
    if (!utf8) utf8 = "";
    if (units_per_line < 2) units_per_line = 2;
    if (lines_per_page < 1) lines_per_page = 1;

    const size_t len = strlen(utf8);
    int pages = 1;
    if (offsets && max_offsets > 0) offsets[0] = 0;

    int line_units = 0;
    int line_index = 0;
    size_t pos = 0;

    while (pos < len) {
        const size_t before = pos;
        const uint32_t cp = utf8_next(utf8, len, &pos);
        if (cp == '\n') {
            line_units = 0;
            line_index++;
            if (line_index >= lines_per_page) {
                line_index = 0;
                if (ends && pages - 1 < max_offsets) ends[pages - 1] = (uint32_t)before;
                pages++;
                if (pages > GAL_TEXT_MAX_PAGES) return GAL_TEXT_MAX_PAGES;
                if (offsets && pages - 1 < max_offsets) offsets[pages - 1] = (uint32_t)pos;
            }
            continue;
        }
        const int units = codepoint_half_width(cp) ? 1 : 2;
        if (line_units + units > units_per_line && line_units > 0) {
            const bool hang = no_line_start(cp);
            if (!hang) {
                line_units = units;
            } else {
                line_units = 0;
            }
            line_index++;
            if (line_index >= lines_per_page) {
                line_index = 0;
                if (ends && pages - 1 < max_offsets) {
                    ends[pages - 1] = (uint32_t)(hang ? pos : before);
                }
                pages++;
                if (pages > GAL_TEXT_MAX_PAGES) return GAL_TEXT_MAX_PAGES;
                if (offsets && pages - 1 < max_offsets) {
                    offsets[pages - 1] = (uint32_t)(hang ? pos : before);
                }
            }
            continue;
        }
        line_units += units;
    }

    if (ends && pages - 1 < max_offsets) ends[pages - 1] = (uint32_t)len;
    if (offsets && pages < max_offsets) offsets[pages] = (uint32_t)len;
    return pages;
}

int gal_text_wrap_page(const char *utf8, uint32_t start, uint32_t end, int units_per_line,
                       int lines_per_page, char *out, size_t cap)
{
    if (!utf8 || !out || cap == 0) return 0;
    const size_t len = strlen(utf8);
    if (start > len) start = (uint32_t)len;
    if (end > len) end = (uint32_t)len;
    if (end < start) end = start;

    size_t o = 0;
    int line_units = 0;
    int lines = 1;
    size_t pos = start;
    while (pos < end && o + 1 < cap) {
        const size_t before = pos;
        const uint32_t cp = utf8_next(utf8, end, &pos);
        if (cp == '\n') {
            if (o + 1 >= cap) break;
            out[o++] = '\n';
            line_units = 0;
            lines++;
            if (lines > lines_per_page) break;
            continue;
        }
        const int units = codepoint_half_width(cp) ? 1 : 2;
        if (line_units + units > units_per_line && line_units > 0) {
            const bool hang = no_line_start(cp);
            if (hang) {
                // 标点挂在本行行尾，然后换行。
                const size_t n = pos - before;
                if (o + n + 2 >= cap) break;
                memcpy(out + o, utf8 + before, n);
                o += n;
                out[o++] = '\n';
                lines++;
                if (lines > lines_per_page) {
                    o--;
                    break;
                }
                line_units = 0;
                continue;
            }
            if (o + 2 >= cap) break;
            out[o++] = '\n';
            lines++;
            if (lines > lines_per_page) {
                o--;
                break;
            }
            line_units = units;
        } else {
            line_units += units;
        }
        const size_t n = pos - before;
        if (o + n + 1 >= cap) break;
        memcpy(out + o, utf8 + before, n);
        o += n;
    }
    out[o] = 0;
    return (int)o;
}

bool gal_text_unresolved(const char *utf8)
{
    if (!utf8) return false;
    if (strstr(utf8, "ダミー")) return true;
    for (const char *p = utf8; *p; p++) {
        if (*p != '$') continue;
        int digits = 0;
        while (p[1 + digits] >= '0' && p[1 + digits] <= '9') digits++;
        if (digits == 6 && !(p[1 + digits] >= '0' && p[1 + digits] <= '9')) return true;
    }
    return false;
}

int gal_text_count(const char *utf8)
{
    if (!utf8) return 0;
    const size_t len = strlen(utf8);
    int n = 0;
    size_t pos = 0;
    while (pos < len) {
        uint32_t cp = utf8_next(utf8, len, &pos);
        if (cp != '\n') n++;
    }
    return n;
}
