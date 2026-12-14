#include "air_engine.h"
#include "air_pack.h"
#include "air_text.h"
#include "air_font_metrics.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static unsigned char *load_file(const char *path, size_t *size)
{
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (n <= 0) { fclose(f); return NULL; }
    unsigned char *buf = (unsigned char *)malloc((size_t)n);
    if (!buf) { fclose(f); return NULL; }
    if (fread(buf, 1, (size_t)n, f) != (size_t)n) { free(buf); fclose(f); return NULL; }
    fclose(f);
    *size = (size_t)n;
    return buf;
}

static int page_width_ok(const char *page, int max_lines, int max_width)
{
    int lines = 1;
    int width = 0;
    for (size_t i = 0; page[i];) {
        const unsigned char c = (unsigned char)page[i];
        uint32_t cp = 0;
        size_t n = 1;
        if (c < 0x80u) {
            cp = c;
        } else if ((c & 0xE0u) == 0xC0u && page[i + 1]) {
            cp = ((uint32_t)(c & 0x1Fu) << 6) | ((unsigned char)page[i + 1] & 0x3Fu);
            n = 2;
        } else if ((c & 0xF0u) == 0xE0u && page[i + 1] && page[i + 2]) {
            cp = ((uint32_t)(c & 0x0Fu) << 12) |
                 ((uint32_t)((unsigned char)page[i + 1] & 0x3Fu) << 6) |
                 ((unsigned char)page[i + 2] & 0x3Fu);
            n = 3;
        } else if ((c & 0xF8u) == 0xF0u && page[i + 1] && page[i + 2] && page[i + 3]) {
            cp = ((uint32_t)(c & 0x07u) << 18) |
                 ((uint32_t)((unsigned char)page[i + 1] & 0x3Fu) << 12) |
                 ((uint32_t)((unsigned char)page[i + 2] & 0x3Fu) << 6) |
                 ((unsigned char)page[i + 3] & 0x3Fu);
            n = 4;
        } else {
            cp = '?';
        }
        i += n;
        if (cp == '\n') {
            if (++lines > max_lines) return 0;
            width = 0;
            continue;
        }
        width += air_font_advance_px(cp);
        if (width > max_width) return 0;
    }
    return 1;
}

static int check_layout(const char *text, const air_layout_t *layout, int max_width)
{
    uint32_t offs[AIR_MAX_PAGES + 1];
    char page[AIR_PAGE_TEXT_CAP];
    const int count = air_text_pages(text, layout, offs, AIR_MAX_PAGES + 1);
    if (count < 1) return 0;
    for (int i = 0; i < count; ++i) {
        uint32_t s = 0, e = 0;
        if (!air_text_page_text(text, layout, i, &s, &e, page, sizeof(page))) return 0;
        if (page[0] == 0) return 0;
        if (!page_width_ok(page, layout->lines_per_page, max_width)) return 0;
    }
    return 1;
}

static int check_pages(const char *text)
{
    // Large text draws a 243px-wide label, then scales it 1.25x (303.75px).
    return check_layout(text, &AIR_LAYOUT_16, 304) &&
           check_layout(text, &AIR_LAYOUT_20, 243);
}

int main(int argc, char **argv)
{
    if (argc < 2) { fprintf(stderr, "usage: %s pack.bin\n", argv[0]); return 2; }
    size_t size = 0;
    unsigned char *data = load_file(argv[1], &size);
    if (!data) { fprintf(stderr, "load failed\n"); return 2; }
    air_pack_t pack;
    const char *err = NULL;
    if (!air_pack_open(&pack, data, (uint32_t)size, &err)) {
        fprintf(stderr, "pack open failed: %s\n", err ? err : "?");
        free(data);
        return 1;
    }
    char text[AIR_PAGE_TEXT_CAP];
    char speaker[64];
    unsigned total = 0;
    for (uint16_t c = 0; c < pack.meta.chapter_count; ++c) {
        const air_chapter_t *ch = air_chapter(&pack, c);
        if (!ch) { fprintf(stderr, "chapter %u missing\n", c); free(data); return 1; }
        air_engine_t eng;
        air_engine_start(&eng, &pack, ch->node, 0);
        unsigned frames = 0;
        for (;;) {
            air_engine_view_t view;
            air_step_t step = air_engine_view(&eng, &pack, &view);
            if (step == AIR_STEP_ERROR) {
                fprintf(stderr, "chapter %u engine error\n", c); free(data); return 1;
            }
            if (step == AIR_STEP_END) break;
            if (step != AIR_STEP_LINE) { fprintf(stderr, "chapter %u unexpected step\n", c); free(data); return 1; }
            air_engine_text(&pack, &eng, text, sizeof(text));
            air_engine_speaker(&pack, &eng, speaker, sizeof(speaker));
            if (!check_pages(text)) {
                fprintf(stderr, "chapter %u frame %u pagination failed\n", c, frames); free(data); return 1;
            }
            frames++;
            if (!air_engine_advance(&eng, &pack)) {
                fprintf(stderr, "chapter %u advance failed at %u\n", c, frames); free(data); return 1;
            }
            if (eng.node != ch->node) break;
        }
        const air_node_t *n = air_node(&pack, ch->node);
        if (!n || frames != n->frame_count) {
            fprintf(stderr, "chapter %u frame count %u != %u\n", c, frames, n ? n->frame_count : 0);
            free(data); return 1;
        }
        printf("chapter %u frames %u OK\n", c + 1, frames);
        total += frames;
    }
    printf("TOTAL frames %u / meta %u\n", total, pack.meta.frame_count);
    free(data);
    return total == pack.meta.frame_count ? 0 : 1;
}
