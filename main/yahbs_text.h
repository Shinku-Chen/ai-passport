// main/yahbs_text.h —— 与 LVGL 解耦的分页/断行核心；字形宽度由 metrics 回调提供（像素）。
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define YAHBS_MAX_LINES 3
#define YAHBS_MAX_PAGES 16
#define YAHBS_TEXT_MAX 1024

typedef struct {
    int line_height;
    // Returns the advance in pixels for one code point, or 0 when the glyph is
    // missing. `ctx` is owned by the caller.
    int (*advance)(void *ctx, uint32_t cp);
    void *ctx;
} yahbs_metrics_t;

typedef struct {
    uint16_t start;   // byte offset in text
    uint16_t end;     // byte offset (exclusive)
    uint16_t width;   // pixels
} yahbs_line_t;

typedef struct {
    uint8_t line_count;
    yahbs_line_t lines[YAHBS_MAX_LINES];
    uint16_t end;     // byte offset of the page end (exclusive)
} yahbs_page_t;

typedef struct {
    uint32_t page_count;
    yahbs_page_t pages[YAHBS_MAX_PAGES];
    uint32_t text_len;
    uint32_t missing_cp;   // first code point without a glyph, 0 if none
} yahbs_paginated_t;

// Decode one UTF-8 code point. Returns bytes consumed (1..4), 0 on invalid.
int yahbs_utf8_next(const char *s, uint32_t len, uint32_t *cp);
int yahbs_utf8_prev(const char *s, uint32_t pos, uint32_t *cp);

// Break `text` into pages of at most `max_lines` lines and `max_width` pixels.
// Returns false on invalid UTF-8, a missing glyph, or more than YAHBS_MAX_PAGES
// pages (the caller must surface the failure instead of dropping text).
bool yahbs_text_paginate(const char *text, uint32_t len, const yahbs_metrics_t *m,
                         int max_width, int max_lines, yahbs_paginated_t *out);

int yahbs_text_width(const char *text, uint32_t len, const yahbs_metrics_t *m,
                     uint32_t *missing_cp);

// Copy one page into `dst` with '\n' between the wrapped lines. Returns false
// when the buffer is too small.
bool yahbs_text_page_copy(const char *text, const yahbs_paginated_t *pg,
                          uint32_t page, char *dst, size_t cap);
