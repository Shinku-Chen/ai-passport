// tests/test_gal_text.c —— 排版纯逻辑测试（宿主运行，不需要设备）。
//
// 覆盖本作真实约束：16px 档 19 字 × 3 行、20px 档 15 字 × 2 行、最长句 269 字、
// 行首禁则、显式换行、ASCII 半角计重，以及「整页渲染的字符数与分页边界一致」。
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "gal/gal_text.h"

static void test_basic(void)
{
    uint32_t starts[GAL_TEXT_MAX_PAGES + 1];
    uint32_t ends[GAL_TEXT_MAX_PAGES + 1];

    // 19 个全角字正好一行（16px 档：19 字 × 2 单位 = 38）。
    assert(gal_text_pages("一二三四五六七八九十一二三四五六七八九", 38, 3, starts, ends,
                          GAL_TEXT_MAX_PAGES + 1) == 1);

    // 每行 2 个单位、每页 1 行：4 个全角字 = 4 页，偏移按 3 字节递进。
    assert(gal_text_pages("中中中中", 2, 1, starts, ends, GAL_TEXT_MAX_PAGES + 1) == 4);
    assert(starts[0] == 0 && starts[1] == 3 && starts[2] == 6 && starts[3] == 9);
    assert(starts[4] == 12);
    assert(ends[0] == 3 && ends[1] == 6 && ends[2] == 9 && ends[3] == 12);

    // 行首禁则：句号挂在行尾，不另起一行。
    assert(gal_text_pages("中中中。", 6, 2, starts, ends, GAL_TEXT_MAX_PAGES + 1) == 1);
    assert(gal_text_pages("中中中。中中", 6, 2, starts, ends, GAL_TEXT_MAX_PAGES + 1) == 1);

    // 显式换行强制断行。
    assert(gal_text_pages("ab\ncd", 20, 1, starts, ends, GAL_TEXT_MAX_PAGES + 1) == 2);
    assert(starts[1] == 3);

    // 空文本算一页；偏移表可省略。
    assert(gal_text_pages("", 19, 3, starts, ends, GAL_TEXT_MAX_PAGES + 1) == 1);
    assert(gal_text_pages("中中中中", 2, 1, NULL, NULL, 0) == 4);

    // ASCII 半角算半个字：38 个 ASCII = 19 个单位 = 一行。
    char ascii[39];
    memset(ascii, 'a', 38);
    ascii[38] = 0;
    assert(gal_text_pages(ascii, 38, 3, starts, ends, GAL_TEXT_MAX_PAGES + 1) == 1);
}

// 最长句（269 字）在 16px 档要 5 页、在 20px 档要 9 页，且每页渲染不超过额定行数。
static void test_long_line(void)
{
    char line[269 * 3 + 1];
    int n = 0;
    for (int i = 0; i < 269; i++) {
        // 用 3 字节的常用汉字填充。
        line[n++] = (char)0xE4;
        line[n++] = (char)0xB8;
        line[n++] = (char)0xAD;
    }
    line[n] = 0;

    uint32_t starts[GAL_TEXT_MAX_PAGES + 1];
    uint32_t ends[GAL_TEXT_MAX_PAGES + 1];
    int pages = gal_text_pages(line, 38, 3, starts, ends, GAL_TEXT_MAX_PAGES + 1);
    assert(pages == 5);
    int seen = 0;
    for (int p = 0; p < pages; p++) {
        char out[2048];
        int len = gal_text_wrap_page(line, starts[p], ends[p], 38, 3, out, sizeof(out));
        assert(len > 0);
        int lines = 1;
        int units = 0;
        int max_units = 0;
        for (int i = 0; i < len; i++) {
            if (out[i] == '\n') {
                lines++;
                if (units > max_units) max_units = units;
                units = 0;
                continue;
            }
            if (((unsigned char)out[i] & 0xC0) != 0x80) units += 2;
        }
        if (units > max_units) max_units = units;
        assert(lines <= 3);
        assert(max_units <= 40);   // 38 单位 + 允许 1 个禁则标点(2 单位)挂行尾
        seen += gal_text_count(out);
    }
    assert(seen == 269);

    pages = gal_text_pages(line, 30, 2, starts, ends, GAL_TEXT_MAX_PAGES + 1);
    assert(pages == 9);
    for (int p = 0; p < pages; p++) {
        char out[2048];
        int len = gal_text_wrap_page(line, starts[p], ends[p], 30, 2, out, sizeof(out));
        assert(len > 0);
        int lines = 1;
        for (int i = 0; i < len; i++) {
            if (out[i] == '\n') lines++;
        }
        assert(lines <= 2);
    }
}

// 分页边界必须无缝拼接：上一页结束 == 下一页开始。
static void test_boundaries(void)
{
    const char *text = "这是第一句。这里有第二句，还有第三句！最后一句。";
    uint32_t starts[GAL_TEXT_MAX_PAGES + 1];
    uint32_t ends[GAL_TEXT_MAX_PAGES + 1];
    for (int lines = 1; lines <= 3; lines++) {
        const int pages = gal_text_pages(text, 14, lines, starts, ends, GAL_TEXT_MAX_PAGES + 1);
        assert(pages >= 1);
        assert(starts[0] == 0);
        assert(ends[pages - 1] == strlen(text));
        for (int p = 0; p + 1 < pages; p++) {
            assert(ends[p] == starts[p + 1]);
            assert(ends[p] > starts[p]);
        }
    }
}

// 本作 10 条未解析 CTD 引用/占位必须被识别，普通对白（含 $ 但不是 6 位引用）不能误杀。
static void test_unresolved(void)
{
    static const char *const bad[] = {
        "x$002480n", "$005273n", "$004295n", "$006200c1n", "x$008606n",
        "x$016646n", "$017078n", "$017087n", "$017103n",
        "＆ダミー＆c5$001615n",
    };
    for (size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); i++) {
        assert(gal_text_unresolved(bad[i]));
    }
    assert(!gal_text_unresolved("你的价钱是 $1234，不是六位引用。"));
    assert(!gal_text_unresolved("$12345678 是八位数字，不是引用。"));
    assert(!gal_text_unresolved("青子说：『走吧。』"));
    assert(!gal_text_unresolved(NULL));
}

int main(void)
{
    test_basic();
    test_long_line();
    test_boundaries();
    test_unresolved();
    puts("gal_text pagination: PASS");
    return 0;
}
