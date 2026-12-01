// main/aoitori/aoitori_text.h —— 按真实字体宽度分页（纯逻辑、宿主可测）。
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef uint32_t (*aoi_glyph_width_fn)(void *ctx, uint32_t cp);

typedef struct {
    uint32_t max_width;   // 可用像素宽
    uint16_t max_lines;   // 3 (16px) / 2 (20px)
    uint32_t slack;       // 行尾标点可借用的余量（通常一个全角字宽）
} aoi_layout_t;

// 从 text 的 start_byte 开始排一页。返回写出的 UTF-8 字节数（不含 NUL），
// next_byte 指向下一页起点；*done 表示没有更多正文。
size_t aoi_text_page(const char *text, size_t start_byte, const aoi_layout_t *layout,
                     aoi_glyph_width_fn width, void *ctx,
                     char *out, size_t out_cap, size_t *next_byte, bool *done);

// 当前码位的 UTF-8 长度（非法/截断返回 1）。
size_t aoi_utf8_len(const char *s, size_t remain);
// 解码一个码位；失败返回 U+FFFD。
uint32_t aoi_utf8_decode(const char *s, size_t remain, size_t *used);
// 行首禁则（、。，．！？：；）」』】…—等）。
bool aoi_is_line_start_forbidden(uint32_t cp);
