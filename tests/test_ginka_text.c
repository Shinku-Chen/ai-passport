#include "ginka_text.h"

#include <stdio.h>
#include <string.h>

static uint16_t width(void *ctx, uint32_t cp) {
    (void)ctx;
    return cp < 0x80 ? 8 : 16;
}

static int fail(const char *msg) { printf("FAIL: %s\n", msg); return 1; }

int main(void) {
    const char *samples[] = {
        "暑假的早晨，我们坐在防波堤边的“特等座”上。",
        "我想去现场看巴萨的比赛……想在组手比赛中赢过凛姐……想要新自行车……还有，唔……",
        "ABC 123 混合文本，标点不能丢。",
        ""
    };
    for (unsigned s = 0; s < sizeof(samples)/sizeof(samples[0]); ++s) {
        ginka_text_page_t pages[16];
        int count = ginka_text_paginate(samples[s], width, NULL, 288, 3, pages, 16);
        if (count <= 0) return fail("paginate");
        size_t total = 0;
        for (int i = 0; i < count; ++i) {
            char out[1024];
            int n = ginka_text_render_page(samples[s], &pages[i], width, NULL, 288, out, sizeof(out));
            if (n < 0) return fail("render");
            for (int k = 0; k < n; ++k) if (out[k] != '\n') total++;
            int line = 0, line_width = 0;
            for (size_t j = 0; out[j]; ) {
                if (out[j] == '\n') { line++; line_width = 0; j++; continue; }
                uint32_t cp = 0; int bytes = ginka_text_utf8_decode(out + j, &cp);
                line_width += width(NULL, cp);
                if (line_width > 304) return fail("line overflow");
                j += (size_t)bytes;
            }
            if (line + 1 > 3) return fail("too many lines");
        }
        size_t raw = strlen(samples[s]);
        if (total != raw) return fail("characters lost");
    }
    printf("PASS\n");
    return 0;
}
