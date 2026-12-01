// tests/aoitori_reader_test.c —— 生产 reader 的宿主全量走查。
//
// 直接加载 AOTPK001 包，按设备同样的 reader 路径取每一句正文、每个视觉状态、
// 每张图片/OP 帧/音频包，并按 16px 3 行 / 20px 2 行两种真实布局分页。
// 不是截图测试：它验证 46,987 句全部非空、分页不丢字、索引不越界、CRC 正确。
#include "aoitori_pack.h"
#include "aoitori_text.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint32_t fake_width(void *ctx, uint32_t cp)
{
    (void)ctx;
    return cp < 0x80 ? 8u : 16u;
}

static int page_line_count(const char *s)
{
    int n = 1;
    for (; *s; ++s) if (*s == '\n') ++n;
    return n;
}

static int check_body(const char *body, unsigned max_lines, unsigned long *pages_out)
{
    aoi_layout_t lay = { .max_width = 304, .max_lines = (uint16_t)max_lines, .slack = 16 };
    size_t start = 0;
    unsigned long pages = 0;
    char flat[2048];
    size_t flat_n = 0;
    while (1) {
        char page[512];
        size_t next = 0;
        bool done = false;
        const size_t n = aoi_text_page(body, start, &lay, fake_width, NULL, page,
                                       sizeof(page), &next, &done);
        if (!n && !done) return -1;
        if (pages > 10000) return -2;
        if (page_line_count(page) > (int)max_lines) return -3;
        for (size_t i = 0; i < n; ++i) {
            if (page[i] == '\n') continue;
            if (flat_n + 1 >= sizeof(flat)) return -4;
            flat[flat_n++] = page[i];
        }
        pages++;
        if (done) break;
        if (next <= start) return -5;
        start = next;
    }
    flat[flat_n] = 0;
    if (strcmp(flat, body) != 0) return -6;
    if (pages_out) *pages_out = pages;
    return 0;
}

int main(int argc, char **argv)
{
    if (argc != 2) {
        fprintf(stderr, "usage: %s pack\n", argv[0]);
        return 2;
    }
    FILE *f = fopen(argv[1], "rb");
    if (!f) { perror("open"); return 2; }
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (n <= 0) return 2;
    uint8_t *blob = malloc((size_t)n);
    if (!blob || fread(blob, 1, (size_t)n, f) != (size_t)n) return 2;
    fclose(f);

    aoi_pack_t *pk = calloc(1, sizeof(*pk));
    if (!pk) return 2;
    char err[96];
    if (!aoi_pack_load(pk, blob, (uint32_t)n, err, sizeof(err))) {
        fprintf(stderr, "load: %s\n", err);
        return 1;
    }
    printf("pack %ld bytes: %u frames, %u chunks, %u nodes, %u visuals, %u images, %u op, %u audio\n",
           n, (unsigned)pk->meta->frame_count, (unsigned)pk->meta->chunk_count,
           (unsigned)pk->meta->node_count, (unsigned)pk->meta->visual_count,
           (unsigned)pk->meta->image_count, (unsigned)pk->meta->op_count,
           (unsigned)pk->meta->audio_count);

    unsigned long pages16 = 0, pages20 = 0, named = 0, chars = 0;
    for (uint32_t i = 0; i < pk->meta->frame_count; ++i) {
        char speaker[64], body[512];
        if (!aoi_pack_text(pk, i, speaker, sizeof(speaker), body, sizeof(body))) {
            fprintf(stderr, "frame %u text failed (%d)\n", (unsigned)i, (int)pk->text_status);
            return 1;
        }
        if (!body[0]) { fprintf(stderr, "frame %u empty\n", (unsigned)i); return 1; }
        if (speaker[0]) named++;
        chars += strlen(body);
        unsigned long p = 0;
        int rc = check_body(body, 3, &p);
        if (rc) { fprintf(stderr, "frame %u 16px layout rc=%d\n", (unsigned)i, rc); return 1; }
        pages16 += p;
        rc = check_body(body, 2, &p);
        if (rc) { fprintf(stderr, "frame %u 20px layout rc=%d\n", (unsigned)i, rc); return 1; }
        pages20 += p;

        const uint16_t visual = aoi_pack_visual_at(pk, i);
        uint16_t bg = 0;
        uint8_t count = 0;
        const uint8_t *rec = aoi_pack_visual_record(pk, visual, &bg, &count, NULL);
        if (!rec || bg >= pk->meta->image_count || count > 5) {
            fprintf(stderr, "frame %u visual %u invalid\n", (unsigned)i, visual);
            return 1;
        }
        for (uint8_t k = 0; k < count; ++k) {
            aoi_visual_inst_t inst;
            if (!aoi_pack_visual_inst(pk, visual, k, &inst) ||
                !aoi_pack_sprite_visual(pk, inst.visual)) {
                fprintf(stderr, "frame %u sprite %u invalid\n", (unsigned)i, k);
                return 1;
            }
        }
    }
    printf("all frames: named=%lu chars=%lu pages16=%lu pages20=%lu\n",
           named, chars, pages16, pages20);

    for (uint32_t i = 0; i < pk->meta->image_count; ++i) {
        const aoi_image_t *im = aoi_pack_image(pk, i);
        aoi_jpeg_ref_t ref;
        if (!aoi_pack_jpeg_ref(pk, im, &ref) || !ref.entropy_len ||
            aoi_crc32(ref.entropy, ref.entropy_len) != im->entropy_crc) {
            fprintf(stderr, "image %u jpeg/crc failed\n", (unsigned)i);
            return 1;
        }
        if (im->alpha_len) {
            const uint8_t *alpha = NULL;
            uint32_t alpha_len = 0;
            if (!aoi_pack_alpha(pk, im, &alpha, &alpha_len) ||
                alpha_len != im->alpha_raw) {
                fprintf(stderr, "image %u alpha failed\n", (unsigned)i);
                return 1;
            }
            for (uint32_t p = 0; p < alpha_len * 2u; ++p) {
                const uint8_t v = alpha[p >> 1];
                const uint8_t q = (p & 1u) ? (v & 15u) : (v >> 4);
                if (q > 15) { fprintf(stderr, "image %u alpha nibble\n", (unsigned)i); return 1; }
            }
            aoi_pack_scratch_release(pk, AOI_SCRATCH_READER);
        }
    }
    for (uint32_t i = 0; i < pk->meta->op_count; ++i) {
        const aoi_op_t *op = aoi_pack_op(pk, i);
        aoi_jpeg_ref_t ref;
        if (!aoi_pack_op_jpeg_ref(pk, (uint16_t)i, &ref) ||
            aoi_crc32(ref.entropy, ref.entropy_len) != op->entropy_crc) {
            fprintf(stderr, "op %u failed\n", (unsigned)i);
            return 1;
        }
    }
    for (uint32_t i = 0; i < pk->meta->audio_count; ++i) {
        const aoi_audio_t *a = aoi_pack_audio(pk, (uint16_t)i);
        uint64_t sum = 0;
        for (uint32_t k = 0; k < a->packets; ++k) {
            sum += (uint64_t)pk->audio_index[a->packet_index + k * 2u] |
                   ((uint64_t)pk->audio_index[a->packet_index + k * 2u + 1u] << 8);
        }
        if (a->data_off + sum > pk->sec_size[AOI_SEC_AUDIO_PACKETS] ||
            a->rate != 48000 || a->channels != 1 || !a->samples) {
            fprintf(stderr, "audio %u invalid\n", (unsigned)i);
            return 1;
        }
        printf("audio %u: %u packets, %u samples\n", (unsigned)i,
               (unsigned)a->packets, (unsigned)a->samples);
    }
    printf("reader walk OK\n");
    free(pk);
    free(blob);
    return 0;
}
