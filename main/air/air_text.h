// main/air_text.h —— 正文分页/折行（纯逻辑，宿主机可测）。
//
// 16px 档：320 宽屏、左右各 8px、行宽 36 个单位（每单位 8px = 288px），
// 一页 3 行。字形宽度来自 air_font_metrics.h 的实际 advance，ASCII 不再按
// 固定半角宽度估算。大字号用 28 个单位（224px）、一页 2 行，LVGL 1.25x 放大。
// 行首禁则：收尾标点不落到下一行行首。
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define AIR_MAX_PAGES 16
// Longest source frame is 246 UTF-8 bytes; 384 leaves headroom for the
// engine buffer without keeping two unused 1 KiB buffers in static RAM.
#define AIR_PAGE_TEXT_CAP 384

typedef struct {
    int units_per_line;   // 行宽预算，单位 8px
    int lines_per_page;
    int px;               // actual font size 16 / 20
} air_layout_t;

extern const air_layout_t AIR_LAYOUT_16;
extern const air_layout_t AIR_LAYOUT_20;

// 返回从 pos 开始的下一个 UTF-8 字符起点；非法字节按 1 字节前进。
size_t air_utf8_next(const char *utf8, size_t len, size_t pos);

// 把整段 UTF-8 切成屏：offsets 至少 max_offsets 项，offsets[0]=0，
// offsets[pages]=len。返回页数（>=1）。
int air_text_pages(const char *utf8, const air_layout_t *layout,
                      uint32_t *offsets, int max_offsets);

// 取出第 page 页并插入换行（输出不超过 cap-1 字节）。成功返回 true。
bool air_text_page_text(const char *utf8, const air_layout_t *layout, int page,
                           uint32_t *out_start, uint32_t *out_end, char *out, size_t cap);

// 打字机用：从 pos 取下一个 UTF-8 字符的字节长度（1..4）。
size_t air_utf8_char_len(const char *utf8, size_t len, size_t pos);
