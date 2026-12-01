// main/gal/gal_text.h —— 阅读器的文本排版纯逻辑（与具体作品无关）。
//
// 分页模型：半角算 1 个单位、全角算 2 个；行首禁则标点（、。！？」等）允许轻微
// 超宽挂在行尾，不会出现在下一行行首。显式 '\n' 强制换行。
// 纯逻辑、可宿主测试：tests/test_gal_text.c。
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// 单句最多支持多少页。本作最长一句 269 字；16px 档 19x3=57 字/页 → 5 页，
// 20px 档 15x2=30 字/页 → 9 页。留到 32 页给更长的补丁文本。
#define GAL_TEXT_MAX_PAGES 32

// 切页：offsets[0..pages-1] 回填每页起始字节偏移；offsets[pages] = 文本长度。
// ends 可为 NULL；非 NULL 时 ends[i] 回填第 i 页结束偏移（不含）。
// 返回页数（至少 1）。max_offsets 至少要 pages+1。
int gal_text_pages(const char *utf8, int units_per_line, int lines_per_page, uint32_t *offsets,
                   uint32_t *ends, int max_offsets);

// 把 [start, end) 这段文本按同样的换行规则渲染成一页：行间插入 '\n'，
// 最多 lines_per_page 行。返回写入 out 的字节数（不含结尾 NUL）。
int gal_text_wrap_page(const char *utf8, uint32_t start, uint32_t end, int units_per_line,
                       int lines_per_page, char *out, size_t cap);

// 单句的字符数（按 UTF-8 码点计，不含换行）。
int gal_text_count(const char *utf8);

// 未解析的 CTD 引用（$nnnnnn）或日语 dummy/占位词：不能当正文显示。
bool gal_text_unresolved(const char *utf8);
