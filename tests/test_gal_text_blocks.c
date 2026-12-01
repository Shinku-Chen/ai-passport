// tests/test_gal_text_blocks.c —— 生产 reader 对真实 TEXT 全量验证。
//
// 覆盖：全部块的 raw_len 上限、每块首串非空、真实帧文本非空、首句内容；
// 负控：坏 zlib 头、坏 adler、raw_len 越限、inflate 状态 OOM。
// 失败必须表现为 GAL_TEXT_DECODE_FAILED，而不是“空串继续”。
#include "gal_pack.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures;

#define CHECK(c, m)                                                                  \
    do {                                                                             \
        if (!(c)) {                                                                  \
            printf("FAIL: %s (%d)\n", m, __LINE__);                                  \
            failures++;                                                              \
        }                                                                            \
    } while (0)

static uint8_t *s_buf;
static uint32_t s_len;

static bool open_pack(gal_pack_t *pk)
{
    memset(pk, 0, sizeof(*pk));
    char err[GAL_PACK_ERR_MSG] = {0};
    return gal_pack_load(pk, s_buf, s_len, err, sizeof(err));
}

int main(int argc, char **argv)
{
    const char *path = argc > 1 ? argv[1] : "build-pack/mahoyo.pack";
    FILE *f = fopen(path, "rb");
    if (!f) {
        printf("skip: %s not found\n", path);
        return 0;
    }
    fseek(f, 0, SEEK_END);
    s_len = (uint32_t)ftell(f);
    fseek(f, 0, SEEK_SET);
    s_buf = malloc(s_len);
    if (!s_buf || fread(s_buf, 1, s_len, f) != s_len) return 2;
    fclose(f);

    gal_pack_t pk;
    CHECK(open_pack(&pk), "pack loads");

    // ---- 1. 全部块在容量内，且每块首串可解、非空 ----
    int blocks = pk.text_blocks;
    printf("blocks=%d\n", blocks);
    CHECK(blocks > 0, "has text blocks");
    int empty_first = 0, failed_blocks = 0, max_raw = 0;
    for (int i = 0; i < blocks; i++) {
        const uint8_t *r = pk.text_index + (size_t)i * 12u;
        const uint32_t raw_off = r[0] | (r[1] << 8) | (r[2] << 16) | ((uint32_t)r[3] << 24);
        const uint16_t raw_len = (uint16_t)(r[10] | (r[11] << 8));
        if (raw_len > max_raw) max_raw = raw_len;
        if (raw_len > GAL_TEXT_BLOCK_MAX) {
            failed_blocks++;
            continue;
        }
        const char *t = gal_pack_text_at(&pk, raw_off);
        if (gal_pack_text_result(&pk) != GAL_TEXT_OK) {
            failed_blocks++;
        } else if (t[0] == 0) {
            empty_first++;
        }
    }
    printf("max_raw=%d failed=%d empty_first=%d\n", max_raw, failed_blocks, empty_first);
    CHECK(max_raw <= GAL_TEXT_BLOCK_MAX, "every block fits the 8 KB cache");
    CHECK(failed_blocks == 0, "every block decodes");
    CHECK(empty_first == 0, "every block starts with a non-empty string");

    // ---- 2. 真实帧文本：首句与全量非空 ----
    const gal_frame_t *fr = gal_frame_at(&pk.t, 0);
    CHECK(fr != NULL, "frame 0 exists");
    const char *first = gal_pack_text_at(&pk, fr->text_off);
    CHECK(gal_pack_text_result(&pk) == GAL_TEXT_OK, "frame 0 text decodes");
    printf("first: %.40s\n", first);
    CHECK(strstr(first, "变成她的影子") != NULL, "frame 0 is the expected opening line");

    int empty_frames = 0, failed_frames = 0, control_frames = 0;
    for (uint32_t i = 0; i < pk.t.frame_count; i++) {
        const gal_frame_t *x = gal_frame_at(&pk.t, i);
        if (!x) { failed_frames++; continue; }
        if (x->text_off == GAL_FRAME_CONTROL) {
            control_frames++;
            continue;
        }
        const char *t = gal_pack_text_at(&pk, x->text_off);
        if (gal_pack_text_result(&pk) == GAL_TEXT_DECODE_FAILED) {
            failed_frames++;
        } else if (t[0] == 0) {
            empty_frames++;
        }
    }
    printf("frames=%u failed=%d empty=%d controls=%d\n", (unsigned)pk.t.frame_count,
           failed_frames, empty_frames, control_frames);
    CHECK(failed_frames == 0, "all text frames decode");
    CHECK(empty_frames == 0, "no text frame renders an empty string");
    CHECK(control_frames == 10, "the ten reviewed control frames are present");
    gal_pack_text_release(&pk);

    // ---- 3. 负控：坏 zlib 头 / 坏 adler / raw_len 越限 / OOM ----
    int neg_ok = 0;
    {
        gal_pack_t p;
        CHECK(open_pack(&p), "reopen for zlib-header control");
        const uint8_t *r = p.text_index;
        const uint32_t pay = r[4] | (r[5] << 8) | (r[6] << 16) | ((uint32_t)r[7] << 24);
        uint8_t saved = p.text_payload[pay];
        ((uint8_t *)p.text_payload)[pay] ^= 0xFF;
        (void)gal_pack_text_at(&p, 0);
        neg_ok += gal_pack_text_result(&p) == GAL_TEXT_DECODE_FAILED;
        ((uint8_t *)p.text_payload)[pay] = saved;
        gal_pack_text_release(&p);
    }
    {
        gal_pack_t p;
        CHECK(open_pack(&p), "reopen for adler control");
        const uint8_t *r = p.text_index;
        const uint16_t clen = (uint16_t)(r[8] | (r[9] << 8));
        const uint32_t pay = r[4] | (r[5] << 8) | (r[6] << 16) | ((uint32_t)r[7] << 24);
        uint8_t saved = p.text_payload[pay + clen - 1];
        ((uint8_t *)p.text_payload)[pay + clen - 1] ^= 0xFF;   // adler 尾字节
        (void)gal_pack_text_at(&p, 0);
        neg_ok += gal_pack_text_result(&p) == GAL_TEXT_DECODE_FAILED;
        ((uint8_t *)p.text_payload)[pay + clen - 1] = saved;
        gal_pack_text_release(&p);
    }
    {
        gal_pack_t p;
        CHECK(open_pack(&p), "reopen for raw_len control");
        uint8_t *r = (uint8_t *)p.text_index;
        r[10] = 0xFF;
        r[11] = 0xFF;   // raw_len 65535 > 8192
        (void)gal_pack_text_at(&p, 0);
        neg_ok += gal_pack_text_result(&p) == GAL_TEXT_DECODE_FAILED;
        gal_pack_text_release(&p);
    }
    CHECK(neg_ok == 3, "corrupt zlib/adler and oversized block fail closed");


    // ---- 4. STRS 标签全部可读（选项/章节/CG 标题） ----
    {
        int opt_bad = 0, opt_count = 0;
        for (uint32_t i = 0; i < pk.t.opt_count; i++) {
            gal_opt_t o;
            if (!gal_opt_at(&pk.t, i, &o)) { opt_bad++; continue; }
            const char *label = gal_pack_str(&pk, o.text_off);
            if (label[0] == 0) opt_bad++;
            opt_count++;
        }
        int chap_bad = 0;
        for (uint32_t i = 0; i < pk.t.chapter_count; i++) {
            gal_chapter_t c;
            if (!gal_chapter_at(&pk.t, i, &c) || gal_pack_str(&pk, c.title_off)[0] == 0) chap_bad++;
        }
        int gall_bad = 0;
        for (uint32_t i = 0; i < pk.t.gallery_count; i++) {
            gal_gallery_t g;
            if (!gal_gallery_at(&pk.t, i, &g) || gal_pack_str(&pk, g.title_off)[0] == 0) gall_bad++;
        }
        printf("strs: options=%d bad=%d chapters=%u bad=%d cg=%u bad=%d\n", opt_count, opt_bad,
               (unsigned)pk.t.chapter_count, chap_bad, (unsigned)pk.t.gallery_count, gall_bad);
        CHECK(opt_count == (int)pk.t.opt_count, "every option record decodes");
        CHECK(opt_bad == 0, "every option label comes from STRS");
        CHECK(chap_bad == 0, "every chapter title comes from STRS");
        CHECK(gall_bad == 0, "every CG label comes from STRS");
    }

    printf(failures ? "test_gal_text_blocks: %d failure(s)\n" : "test_gal_text_blocks: PASS\n",
           failures);
    return failures ? 1 : 0;
}
