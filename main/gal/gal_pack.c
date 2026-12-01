// main/gal/gal_pack.c —— 内容包加载、CRC 与记录解码。
#include "gal_pack.h"

#include "gal_metrics.h"

#if defined(__has_include)
#if __has_include("miniz.h")
#include "miniz.h"
#define GAL_PACK_HAS_TINFL 1
#endif
#endif

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(__has_include)
#if __has_include("freertos/FreeRTOS.h")
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#define GAL_PACK_TARGET 1
#endif
#endif

#define HDR_BYTES 32u
#define DIR_BYTES 16u
#define DIR_MAX 32
#define NODE_REC 22u
#define EDGE_REC 12u
#define OPT_REC 19u
#define FRAME_REC 8u
#define CHAP_REC 12u
#define GALL_REC 8u
#define BG_REC 16u
#define BLOB_REC 12u
#define ART_REC 4u
#define SPR_REC 26u
_Static_assert(sizeof(gal_art_t) == 4, "ART record ABI must remain 4 bytes");

typedef struct {
    char tag[4];
    uint32_t off;
    uint32_t len;
    uint32_t crc;
    bool present;
} dir_ent_t;

static uint32_t s_crc_table[256];
static bool s_crc_ready;

static void crc_init(void)
{
    if (s_crc_ready) {
        return;
    }
    for (uint32_t i = 0; i < 256; i++) {
        uint32_t c = i;
        for (int k = 0; k < 8; k++) {
            c = (c & 1u) ? (0xEDB88320u ^ (c >> 1)) : (c >> 1);
        }
        s_crc_table[i] = c;
    }
    s_crc_ready = true;
}

uint32_t gal_crc32(const uint8_t *data, size_t len)
{
    crc_init();
    uint32_t c = 0xFFFFFFFFu;
    size_t i = 0;
    while (i < len) {
        // 每 64 KB 让出一次，避免长循环把 IDLE5s 看门狗顶掉。
        const size_t chunk = (len - i > 65536u) ? 65536u : (len - i);
        for (size_t k = 0; k < chunk; k++) {
            c = s_crc_table[(c ^ data[i + k]) & 0xFFu] ^ (c >> 8);
        }
        i += chunk;
#ifdef GAL_PACK_TARGET
        if (i < len) {
            vTaskDelay(1);
        }
#endif
    }
    return c ^ 0xFFFFFFFFu;
}

static gal_blob_t table_rec(const uint8_t *table, uint16_t count, uint16_t index);

static uint16_t rd16(const uint8_t *p) { return (uint16_t)(p[0] | ((uint16_t)p[1] << 8)); }
static uint32_t rd32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) |
           ((uint32_t)p[3] << 24);
}
static int16_t rds16(const uint8_t *p) { return (int16_t)rd16(p); }


static void set_err(char *err, size_t cap, const char *msg)
{
    if (err && cap) {
        snprintf(err, cap, "%s", msg);
    }
}

static const dir_ent_t *find(const dir_ent_t *dir, uint8_t count, const char *tag)
{
    for (uint8_t i = 0; i < count; i++) {
        if (dir[i].present && memcmp(dir[i].tag, tag, 4) == 0) {
            return &dir[i];
        }
    }
    return NULL;
}

typedef struct {
    gal_pack_t *pk;
    dir_ent_t dir[DIR_MAX];
    uint8_t count;
} load_ctx_t;

// 必需的元数据节：边界 + 整节 CRC。
static bool need(load_ctx_t *ctx, const char *tag, const uint8_t **out, uint32_t *len,
                 char *err, size_t cap)
{
    const dir_ent_t *d = find(ctx->dir, ctx->count, tag);
    if (!d) {
        set_err(err, cap, "内容包缺少必要数据节");
        return false;
    }
    if (d->off < HDR_BYTES || (uint64_t)d->off + d->len > ctx->pk->size) {
        set_err(err, cap, "内容包节越界");
        return false;
    }
    if (gal_crc32(ctx->pk->base + d->off, d->len) != d->crc) {
        set_err(err, cap, "内容包校验失败");
        return false;
    }
    if (out) *out = ctx->pk->base + d->off;
    if (len) *len = d->len;
    return true;
}

// 可选的大块节：只查边界，不在这里扫 CRC（大块按记录 CRC 在使用时校验）。
// 大块可选节也做一次整节 CRC（查表 + 每 64 KB 让出），坏包在挂载期拒绝。
static bool verify_optional_crc(load_ctx_t *ctx, const char *tag)
{
    const dir_ent_t *d = find(ctx->dir, ctx->count, tag);
    if (!d) return true;
    if (d->off < HDR_BYTES || (uint64_t)d->off + d->len > ctx->pk->size) return false;
    return gal_crc32(ctx->pk->base + d->off, d->len) == d->crc;
}

static bool optional(load_ctx_t *ctx, const char *tag, const uint8_t **out, uint32_t *len)
{
    const dir_ent_t *d = find(ctx->dir, ctx->count, tag);
    if (!d) {
        return false;
    }
    if (d->off < HDR_BYTES || (uint64_t)d->off + d->len > ctx->pk->size) {
        return false;
    }
    if (out) *out = ctx->pk->base + d->off;
    if (len) *len = d->len;
    return true;
}

// 只读头/目录的探测：真实分区是整块映射（含尾部 0xFF），loader 则要求
// size == 包头 total。先用实际映射长度做有界校验，再把“切好的”total 交给
// 严格 loader——不跳过 total 检查，也不硬编码任何包长。
bool gal_pack_probe(const uint8_t *base, uint32_t mapped, uint32_t *out_total,
                    char *err, size_t err_cap)
{
    if (out_total) *out_total = 0;
    if (!base || mapped < HDR_BYTES + DIR_BYTES) {
        set_err(err, err_cap, "内容包头部过短");
        return false;
    }
    if (memcmp(base, GAL_PACK_MAGIC, 4) != 0) {
        set_err(err, err_cap, "内容包标识不符");
        return false;
    }
    const uint16_t version = rd16(base + 4);
    const uint16_t hdr_bytes = rd16(base + 6);
    const uint8_t count = base[8];
    const uint32_t total = rd32(base + 12);
    if (version != GAL_PACK_VERSION) {
        set_err(err, err_cap, "内容包版本不符");
        return false;
    }
    if (count == 0 || count > DIR_MAX) {
        set_err(err, err_cap, "内容包目录损坏");
        return false;
    }
    if (hdr_bytes < HDR_BYTES + (uint32_t)count * DIR_BYTES || hdr_bytes > mapped ||
        hdr_bytes > total) {
        set_err(err, err_cap, "内容包目录长度越界");
        return false;
    }
    if (total < hdr_bytes || total > mapped) {
        set_err(err, err_cap, "内容包长度越界");
        return false;
    }
    // 目录项必须整段落在声明长度内（单条记录 CRC 仍在取用时校验）。
    for (uint8_t i = 0; i < count; i++) {
        const uint8_t *e = base + HDR_BYTES + i * DIR_BYTES;
        const uint32_t off = rd32(e + 4);
        const uint32_t len = rd32(e + 8);
        if (off < hdr_bytes || (uint64_t)off + len > total) {
            set_err(err, err_cap, "内容包目录项越界");
            return false;
        }
    }
    if (out_total) *out_total = total;
    return true;
}

bool gal_pack_load(gal_pack_t *pk, const uint8_t *base, uint32_t size, char *err, size_t err_cap)
{
    memset(pk, 0, sizeof(*pk));
    if (err && err_cap) err[0] = 0;
    if (!base || size < HDR_BYTES + DIR_BYTES) {
        set_err(err, err_cap, "内容包缺失");
        return false;
    }
    if (memcmp(base, GAL_PACK_MAGIC, 4) != 0) {
        set_err(err, err_cap, "内容包标识不符");
        return false;
    }
    const uint16_t version = rd16(base + 4);
    const uint16_t hdr_bytes = rd16(base + 6);
    const uint8_t count = base[8];
    const uint32_t total = rd32(base + 12);
    const uint32_t body_crc = rd32(base + 16);
    if (version != GAL_PACK_VERSION) {
        set_err(err, err_cap, "内容包版本不符");
        return false;
    }
    if (count == 0 || count > DIR_MAX || hdr_bytes != HDR_BYTES + count * DIR_BYTES) {
        set_err(err, err_cap, "内容包目录损坏");
        return false;
    }
    if (total != size) {
        set_err(err, err_cap, "内容包长度不符");
        return false;
    }

    pk->base = base;
    pk->size = size;
    pk->pack_version = version;
    pk->body_crc32 = body_crc;

    load_ctx_t ctx = {.pk = pk, .count = count};
    for (uint8_t i = 0; i < count; i++) {
        const uint8_t *e = base + HDR_BYTES + i * DIR_BYTES;
        memcpy(ctx.dir[i].tag, e, 4);
        ctx.dir[i].off = rd32(e + 4);
        ctx.dir[i].len = rd32(e + 8);
        ctx.dir[i].crc = rd32(e + 12);
        ctx.dir[i].present = true;
    }

    const uint8_t *p = NULL;
    uint32_t len = 0;

    // ---- META ----
    if (!need(&ctx, "META", &p, &len, err, err_cap)) return false;
    if (len < 14) { set_err(err, err_cap, "内容包元数据损坏"); return false; }
    pk->meta.initial = rd16(p);
    pk->meta.wik_initial = rd16(p + 2);
    for (int i = 0; i < 4; i++) pk->meta.wik_starts[i] = rd16(p + 4 + i * 2);
    const uint16_t meta_flags = len >= 14 ? rd16(p + 12) : 0;
    pk->meta.shared_jpeg = (meta_flags & 2u) != 0;
    if (meta_flags & ~3u) { set_err(err, err_cap, "Unsupported media flags"); return false; }
    pk->meta.no_op = (meta_flags & 1u) != 0;

    // ---- NODE ----
    if (!need(&ctx, "NODE", &p, &len, err, err_cap)) return false;
    if (len < 2) { set_err(err, err_cap, "剧情节点表损坏"); return false; }
    const uint16_t node_count = rd16(p);
    if (node_count == 0 || node_count > 4096 || len < 2 + (size_t)node_count * NODE_REC) {
        set_err(err, err_cap, "剧情节点表损坏");
        return false;
    }
    // 表留在 flash，按需解码（gal_node_at）；不整表进堆。
    pk->node_count = node_count;
    pk->t.node_count = node_count;
    pk->t.node_raw = p + 2;

    // ---- EDGE ----
    if (!need(&ctx, "EDGE", &p, &len, err, err_cap)) return false;
    if (len < 2) { set_err(err, err_cap, "剧情边表损坏"); return false; }
    const uint16_t edge_count = rd16(p);
    if (len < 2 + (size_t)edge_count * EDGE_REC) {
        set_err(err, err_cap, "剧情边表损坏");
        return false;
    }
    pk->edge_count = edge_count;
    pk->t.edge_count = edge_count;
    pk->t.edge_raw = p + 2;

    // ---- OPT ----
    if (!need(&ctx, "OPT", &p, &len, err, err_cap)) return false;
    if (len < 2) { set_err(err, err_cap, "选项表损坏"); return false; }
    const uint16_t opt_count = rd16(p);
    if (len < 2 + (size_t)opt_count * OPT_REC) {
        set_err(err, err_cap, "选项表损坏");
        return false;
    }
    pk->opt_count = opt_count;
    pk->t.opt_count = opt_count;
    pk->t.opt_raw = p + 2;

    // ---- FRAM ----
    if (!need(&ctx, "FRAM", &p, &len, err, err_cap)) return false;
    if (len < 4) { set_err(err, err_cap, "剧情帧表损坏"); return false; }
    const uint32_t frame_count = rd32(p);
    if (frame_count == 0 || frame_count > 200000 ||
        len < 4 + (size_t)frame_count * FRAME_REC) {
        set_err(err, err_cap, "剧情帧表损坏");
        return false;
    }
    // 帧表 8 字节/条且与 gal_frame_t 同布局；直接引用只读区（真机是 flash mmap）。
    pk->t.frame_count = frame_count;
    pk->t.frame_raw = p + 4;

    // ---- TEXT / STRS ----
    if (!need(&ctx, "TEXT", &p, &len, err, err_cap)) return false;
    if (len < 2) { set_err(err, err_cap, "正文块表损坏"); return false; }
    pk->text_blocks = rd16(p);
    if (pk->text_blocks == 0 || len < 2 + (size_t)pk->text_blocks * 12u) {
        set_err(err, err_cap, "正文块表损坏");
        return false;
    }
    pk->text_index = p + 2;
    pk->text_payload = p + 2 + (size_t)pk->text_blocks * 12u;
    pk->text_payload_len = len - 2 - (size_t)pk->text_blocks * 12u;
    pk->text_cache_block = -1;
    // 解压状态按需分配（首次取文本/图像），离开阅读时由 gal_pack_text_release 释放。
    pk->t.text = NULL;
    pk->t.text_len = 0;
    if (!need(&ctx, "STRS", &p, &len, err, err_cap)) return false;
    pk->t.strings = (const char *)p;
    pk->t.strings_len = len;

    // ---- CHAP ----
    if (!need(&ctx, "CHAP", &p, &len, err, err_cap)) return false;
    if (len < 2) { set_err(err, err_cap, "章节表损坏"); return false; }
    const uint16_t chap_count = rd16(p);
    if (len < 2 + (size_t)chap_count * CHAP_REC) {
        set_err(err, err_cap, "章节表损坏");
        return false;
    }
    pk->t.chapter_count = chap_count;
    pk->t.chap_raw = p + 2;

    // ---- GALL ----
    if (!need(&ctx, "GALL", &p, &len, err, err_cap)) return false;
    if (len < 2) { set_err(err, err_cap, "CG 目录损坏"); return false; }
    const uint16_t gall_count = rd16(p);
    if (len < 2 + (size_t)gall_count * GALL_REC) {
        set_err(err, err_cap, "CG 目录损坏");
        return false;
    }
    pk->t.gallery_count = gall_count;
    pk->t.gall_raw = p + 2;

    // ---- 可选媒体 --------------------------------------------------------
    uint32_t mlen = 0;
    if (optional(&ctx, "SPR", &p, &mlen) && mlen >= 2) {
        const uint16_t sprites = rd16(p);
        // 立绘表不整表进 RAM（8306 条会让堆直接爆掉）：保留 flash 原表，按需解码。
        if (mlen >= 2 + (size_t)sprites * SPR_REC) {
            pk->spr_table = p + 2;
            pk->sprite_count = sprites;
        }
    }
    if (optional(&ctx, "SPCZ", &p, &mlen)) {
        if (!need(&ctx, "SPCZ", &p, &mlen, err, err_cap)) return false;
        if (mlen < 8 || rd16(p + 6) ||
            rd16(p + 4) != 512 || rd16(p + 2) != (rd16(p) + 511u) / 512u ||
            8u + 12u * rd16(p + 2) > mlen) {
            set_err(err, err_cap, "Invalid compressed sprite table"); return false;
        }
        pk->sprite_count = rd16(p);
        const uint32_t head = 8u + 12u * rd16(p + 2);
        uint32_t total = 0;
        for (uint16_t i = 0; i < rd16(p + 2); i++) {
            const uint8_t *entry = p + 8u + 12u * i;
            const uint32_t off = rd32(entry), size = rd16(entry + 4), n = rd16(entry + 6);
            if (!size || !n || n > 512 || (i + 1 < rd16(p + 2) && n != 512) ||
                off > mlen - head || size > mlen - head - off) {
                set_err(err, err_cap, "Compressed sprite block out of bounds"); return false;
            }
            total += n;
        }
        if (total != pk->sprite_count) { set_err(err, err_cap, "Sprite count mismatch"); return false; }
        pk->spr_table = p; pk->spr_len = mlen; pk->spr_compressed = true;
    }
    if (optional(&ctx, "ART", &p, &mlen) && mlen >= 2) {
        const uint16_t arts = rd16(p);
        if (mlen >= 2 + (size_t)arts * ART_REC) {
            pk->art_count = arts;
            pk->arts = (const gal_art_t *)(const void *)(p + 2);
        }
    }
    if (optional(&ctx, "BGTB", &p, &mlen) && mlen >= 2) {
        pk->bg_table = p;
        pk->bg_count = rd16(p);
        if (mlen < 2 + (size_t)pk->bg_count * BG_REC) {
            pk->bg_table = NULL;
            pk->bg_count = 0;
        }
    }
    optional(&ctx, "IMGS", &pk->bg_blob, &pk->bg_blob_len);
    if (optional(&ctx, "PORT", &p, &mlen) && mlen >= 2) {
        pk->port_table = p;
        pk->port_count = rd16(p);
        if (mlen < 2 + (size_t)pk->port_count * BLOB_REC) {
            pk->port_table = NULL;
            pk->port_count = 0;
        }
    }
    optional(&ctx, "PIMG", &pk->port_blob, &pk->port_blob_len);
    if (optional(&ctx, "FACE", &p, &mlen) && mlen >= 2) {
        pk->face_table = p;
        pk->face_count = rd16(p);
        if (mlen < 2 + (size_t)pk->face_count * BLOB_REC) {
            pk->face_table = NULL;
            pk->face_count = 0;
        }
    }
    optional(&ctx, "FIMG", &pk->face_blob, &pk->face_blob_len);
    optional(&ctx, "OPFR", &pk->op_table, &mlen);
    pk->op_count = pk->op_table ? rd16(pk->op_table) : 0;
    optional(&ctx, "OPBL", &pk->op_blob, &pk->op_blob_len);
    if (pk->meta.no_op) {
        // 显式无 OP：清掉可能残留的表，避免半截数据被当成可播。
        pk->op_count = 0;
    } else if (pk->op_count == 0 || !pk->op_blob || pk->op_blob_len == 0) {
        // 未声明无 OP 却缺帧表/数据：这是坏包，不能当“没有 OP”放行。
        set_err(err, err_cap, "OP 数据缺失");
        return false;
    }
    optional(&ctx, "UI__", &pk->ui_blob, &pk->ui_blob_len);
    if (optional(&ctx, "AUDT", &p, &mlen) && mlen >= 4) {
        const uint16_t aud_version = rd16(p);
        const uint16_t aud_count = rd16(p + 2);
        // 严格版本 + 精确记录长度：旧 24 B 格式或截断数据一律拒绝。
        if ((aud_version != 1 && aud_version != 2) || mlen != 4 + (size_t)aud_count * 28u) {
            set_err(err, err_cap, "音频表格式不符");
            return false;
        }
        pk->audio_table = p;
        pk->audio_count = aud_count;
        pk->audio_compact = aud_version == 2;
    }
    if (optional(&ctx, "AUDI", &pk->audio_index, &pk->audio_index_len)) {
        if (!verify_optional_crc(&ctx, "AUDI")) {
            set_err(err, err_cap, "音频索引校验失败");
            return false;
        }
    }
    if (optional(&ctx, "AUDP", &pk->audio_packets, &pk->audio_packets_len)) {
        if (!verify_optional_crc(&ctx, "AUDP")) {
            set_err(err, err_cap, "音频数据校验失败");
            return false;
        }
    }
    if (optional(&ctx, "OPBL", &pk->op_blob, &pk->op_blob_len)) {
        if (!verify_optional_crc(&ctx, "OPBL")) {
            set_err(err, err_cap, "OP 数据校验失败");
            return false;
        }
    }
    if (pk->meta.shared_jpeg) {
        if (!need(&ctx, "JPS1", &pk->jpeg_pool, &pk->jpeg_pool_len, err, err_cap) ||
            !verify_optional_crc(&ctx, "IMGS") || !verify_optional_crc(&ctx, "UI__")) {
            set_err(err, err_cap, "JPEG pool integrity failure"); return false;
        }
        const uint8_t *jp = pk->jpeg_pool;
        if (pk->jpeg_pool_len < 8 || memcmp(jp, "JPS1", 4) || rd16(jp + 6) != 0 ||
            rd16(jp + 4) == 0 || 8u + 5u * (uint32_t)rd16(jp + 4) > pk->jpeg_pool_len) {
            set_err(err, err_cap, "Invalid JPEG pool header"); return false;
        }
        const uint32_t head = 8u + 5u * (uint32_t)rd16(jp + 4);
        for (uint32_t i = 0; i < rd16(jp + 4); i++) {
            const uint8_t *r = jp + 8u + 5u * i;
            const uint32_t off = r[0] | ((uint32_t)r[1] << 8) | ((uint32_t)r[2] << 16);
            const uint32_t n = rd16(r + 3);
            if (!n || off > pk->jpeg_pool_len - head || n > pk->jpeg_pool_len - head - off) {
                set_err(err, err_cap, "JPEG pool entry out of bounds"); return false;
            }
        }
    }
    pk->has_media = (pk->bg_count > 0 && pk->bg_blob != NULL);
    pk->media_bytes = pk->bg_blob_len + pk->port_blob_len + pk->face_blob_len + pk->op_blob_len + pk->jpeg_pool_len;
    return true;
}

void gal_pack_release(gal_pack_t *pk)
{
    if (!pk) {
        return;
    }
    free(pk->inflate);
    memset(pk, 0, sizeof(*pk));
}

static const uint8_t *text_block_rec(const gal_pack_t *pk, int index)
{
    if (index < 0 || index >= pk->text_blocks) return NULL;
    return pk->text_index + (size_t)index * 12u;
}

static bool text_block(gal_pack_t *pk, int index)
{
#ifdef GAL_PACK_HAS_TINFL
    const uint8_t *r = text_block_rec(pk, index);
    if (!r) return false;
    const uint32_t comp_off = rd32(r + 4);
    const uint16_t comp_len = rd16(r + 8);
    const uint16_t raw_len = rd16(r + 10);
    if (comp_off > pk->text_payload_len || comp_len > pk->text_payload_len - comp_off) {
        return false;
    }
    if (raw_len > GAL_TEXT_BLOCK_MAX) {
        return false;
    }
    size_t in_rem = comp_len;
    size_t out_rem = raw_len;
    const uint8_t *in = pk->text_payload + comp_off;
    tinfl_init((tinfl_decompressor *)pk->inflate);
    // 块是 zlib 包装（头 + adler32），必须让 tinfl 解析并校验 adler。
    tinfl_status st = tinfl_decompress((tinfl_decompressor *)pk->inflate, in, &in_rem,
                                       pk->text_cache, pk->text_cache, &out_rem,
                                       TINFL_FLAG_USING_NON_WRAPPING_OUTPUT_BUF |
                                           TINFL_FLAG_PARSE_ZLIB_HEADER);
    if (st != TINFL_STATUS_DONE) {
        return false;
    }
    pk->text_cache[raw_len] = 0;
    return true;
#else
    (void)pk;
    (void)index;
    return false;
#endif
}

void gal_pack_text_release(gal_pack_t *pk)
{
    if (!pk) return;
    free(pk->inflate);
    pk->inflate = NULL;
    pk->text_cache_block = -1;
}

const char *gal_pack_str(const gal_pack_t *pk, uint32_t off)
{
    if (!pk || !pk->t.strings || off >= pk->t.strings_len) return "";
    const char *base = pk->t.strings + off;
    const size_t left = (size_t)(pk->t.strings_len - off);
    if (!memchr(base, 0, left)) return "";
    return base;
}

gal_text_result_t gal_pack_text_result(const gal_pack_t *pk)
{
    return pk ? pk->text_status : GAL_TEXT_DECODE_FAILED;
}

const char *gal_pack_text_at(gal_pack_t *pk, uint32_t off)
{
    if (!pk || !pk->text_index) {
        if (pk) pk->text_status = GAL_TEXT_DECODE_FAILED;
        return "";
    }
    pk->text_status = GAL_TEXT_OK;
#ifdef GAL_PACK_HAS_TINFL
    if (!pk->inflate) {
        pk->inflate = malloc(sizeof(tinfl_decompressor));
        if (!pk->inflate) {
            gal_metrics_note_fault("oom: inflate state (text)");
            pk->text_status = GAL_TEXT_DECODE_FAILED;
            return "";
        }
    }
#endif
    // 二分找 raw_off <= off 的最后一个块
    int lo = 0, hi = (int)pk->text_blocks - 1, best = -1;
    while (lo <= hi) {
        const int mid = (lo + hi) / 2;
        const uint32_t raw = rd32(pk->text_index + (size_t)mid * 12u);
        if (raw <= off) { best = mid; lo = mid + 1; } else { hi = mid - 1; }
    }
    if (best < 0) {
        pk->text_status = GAL_TEXT_DECODE_FAILED;
        return "";
    }
    if (pk->text_cache_block != best) {
        if (!text_block(pk, best)) {
            pk->text_cache_block = -1;
            gal_metrics_note_fault("text block decode failed");
            pk->text_status = GAL_TEXT_DECODE_FAILED;
            return "";
        }
        pk->text_cache_block = best;
    }
    const uint8_t *r = text_block_rec(pk, best);
    const uint32_t raw = rd32(r);
    const uint32_t rel = off - raw;
    if (rel >= rd16(r + 10)) {
        pk->text_status = GAL_TEXT_DECODE_FAILED;
        return "";
    }
    const char *out = (const char *)pk->text_cache + rel;
    pk->text_status = (*out == 0) ? GAL_TEXT_EMPTY : GAL_TEXT_OK;
    return out;
}

bool gal_pack_image(gal_pack_t *pk, const uint8_t *blob, uint32_t blob_len,
                    const uint8_t *table, uint16_t count, uint16_t index, gal_image_t *out)
{
#ifndef GAL_PACK_HAS_TINFL
    (void)pk; (void)blob; (void)blob_len; (void)table; (void)count; (void)index; (void)out;
    return false;
#else
    if (!pk || !out || !blob) return false;
    const gal_blob_t rec = table_rec(table, count, index);
    if (!rec.len || rec.off > blob_len || rec.len > blob_len - rec.off) return false;
    if (!pk->inflate) {
        pk->inflate = malloc(sizeof(tinfl_decompressor));
        if (!pk->inflate) {
            gal_metrics_note_fault("oom: inflate state (image)");
            return false;
        }
    }
    size_t in_rem = rec.len;
    size_t out_rem = sizeof(pk->img_scratch);
    tinfl_init((tinfl_decompressor *)pk->inflate);
    const tinfl_status st = tinfl_decompress((tinfl_decompressor *)pk->inflate, blob + rec.off,
                                             &in_rem, pk->img_scratch, pk->img_scratch,
                                             &out_rem,
                                             TINFL_FLAG_USING_NON_WRAPPING_OUTPUT_BUF |
                                                 TINFL_FLAG_PARSE_ZLIB_HEADER);
    if (st != TINFL_STATUS_DONE) return false;
    // 非回卷输出模式下，out_rem 返回的是“实际写出的字节数”，不是剩余空间。
    if (out_rem > sizeof(pk->img_scratch)) return false;
    const size_t produced = out_rem;
    if (produced < 9) return false;
    const bool column_major = memcmp(pk->img_scratch, "MIV", 3) == 0;
    const bool residual = column_major || memcmp(pk->img_scratch, "MIR", 3) == 0;
    if (!residual && memcmp(pk->img_scratch, "MI1", 3)) return false;
    const uint8_t pc = pk->img_scratch[3];
    const uint16_t w = rd16(pk->img_scratch + 4);
    const uint16_t h = rd16(pk->img_scratch + 6);
    const size_t pal_bytes = (size_t)pc * 4u;
    if (pc == 0 || (residual && pc != 8 && pc != 16) || w == 0 || h == 0 || 8 + pal_bytes + (size_t)w * h != produced) {
        return false;
    }
    if (w != rec.w || h != rec.h) return false;
    if (residual) {
        const uint8_t max_q = pc == 8 ? 31u : 15u;
        for (uint16_t i = 0; i < pc; i++)
            if (pk->img_scratch[8 + i * 4 + 3] > max_q) return false;
    } else {
        const uint8_t *pixels = pk->img_scratch + 8 + pal_bytes;
        for (size_t i = 0; i < (size_t)w * h; i++) if (pixels[i] >= pc) return false;
    }
    out->alpha_index_bits = residual ? (pc == 8 ? 3 : 4) : 0;
    out->column_major = column_major;
    out->w = w;
    out->h = h;
    out->palette_count = pc;
    out->palette = pk->img_scratch + 8;
    out->pixels = pk->img_scratch + 8 + pal_bytes;
    return true;
#endif
}

gal_audio_t gal_pack_audio(const gal_pack_t *pk, uint16_t index)
{
    gal_audio_t a = {0};
    if (!pk || !pk->audio_table || index >= pk->audio_count) return a;
    const uint8_t *r = pk->audio_table + 4 + (size_t)index * 28u;
    a.off = rd32(r);
    a.len = rd32(r + 4);
    a.idx_off = rd32(r + 8);
    a.packets = rd32(r + 12);
    a.samples = rd32(r + 16);
    a.rate = rd32(r + 20);
    a.pre_skip = rd32(r + 24);
    return a;
}

// 包 i 在 AUDP 内的偏移：顺序播放时用游标递增，跳转时才从头累加。
bool gal_pack_audio_packet(const gal_pack_t *pk, const gal_audio_t *a,
                           uint32_t packet, uint32_t data_offset,
                           uint8_t *scratch, size_t capacity, gal_audio_packet_t *out)
{
    if (!pk || !a || !out || !pk->audio_index || !pk->audio_packets || packet >= a->packets ||
        a->off > pk->audio_packets_len || a->len > pk->audio_packets_len - a->off ||
        a->idx_off > pk->audio_index_len) return false;
    const unsigned stride = pk->audio_compact ? 1u : 2u;
    if (a->packets > (pk->audio_index_len - a->idx_off) / stride) return false;
    const uint32_t ix = a->idx_off + packet * stride;
    const uint16_t len = pk->audio_compact ? pk->audio_index[ix] & 127u : rd16(pk->audio_index + ix);
    if (!len || (pk->audio_compact && len < 2)) return false;
    const uint16_t stored = len - (pk->audio_compact ? 1u : 0u);
    const uint32_t end = a->off + a->len;
    if (data_offset < a->off || data_offset > end || stored > end - data_offset) return false;
    const uint8_t *data = pk->audio_packets + data_offset;
    if (pk->audio_compact) {
        if (!scratch || len > capacity) return false;
        scratch[0] = 0x78u | (pk->audio_index[ix] & 128u);
        memcpy(scratch + 1, data, stored);
        data = scratch;
    }
    *out = (gal_audio_packet_t){data, len, stored};
    return true;
}

uint32_t gal_pack_audio_offset(const gal_pack_t *pk, const gal_audio_t *a, uint32_t index,
                               uint32_t *len)
{
    if (!pk || !a || !pk->audio_index || index >= a->packets ||
        a->off > pk->audio_packets_len || a->len > pk->audio_packets_len-a->off) return 0xFFFFFFFFu;
    const unsigned stride = pk->audio_compact ? 1u : 2u;
    if (a->idx_off > pk->audio_index_len || a->packets > (pk->audio_index_len-a->idx_off)/stride) return 0xFFFFFFFFu;
    uint32_t data = 0;
    uint32_t idx = a->idx_off;
    for (uint32_t i = 0; i < index; i++) {
        const uint16_t n = pk->audio_compact ? pk->audio_index[idx] & 127u : rd16(pk->audio_index + idx);
        if (!n || (pk->audio_compact && n < 2) || data > a->len || n-(pk->audio_compact?1u:0u)>a->len-data) return 0xFFFFFFFFu;
        data += n - (pk->audio_compact ? 1u : 0u);
        idx += stride;
    }
    if (len) *len = pk->audio_compact ? pk->audio_index[idx] & 127u : rd16(pk->audio_index + idx);
    return data;
}

gal_blob_t gal_pack_bg(const gal_pack_t *pk, uint16_t index)
{
    gal_blob_t b = {0};
    if (!pk || !pk->bg_table || index >= pk->bg_count) {
        return b;
    }
    const uint8_t *r = pk->bg_table + 2 + (size_t)index * BG_REC;
    b.off = rd32(r);
    b.len = rd32(r + 4);
    b.w = rd16(r + 8);
    b.h = rd16(r + 10);
    b.crc = rd32(r + 12);
    return b;
}

static gal_blob_t table_rec(const uint8_t *table, uint16_t count, uint16_t index)
{
    gal_blob_t b = {0};
    if (!table || index >= count) {
        return b;
    }
    const uint8_t *r = table + 2 + (size_t)index * BLOB_REC;
    b.off = rd32(r);
    b.len = rd32(r + 4);
    b.w = rd16(r + 8);
    b.h = rd16(r + 10);
    return b;
}

gal_blob_t gal_pack_portrait(const gal_pack_t *pk, uint16_t index)
{
    return pk ? table_rec(pk->port_table, pk->port_count, index) : (gal_blob_t){0};
}

gal_blob_t gal_pack_face(const gal_pack_t *pk, uint16_t index)
{
    return pk ? table_rec(pk->face_table, pk->face_count, index) : (gal_blob_t){0};
}

const uint8_t *gal_pack_blob(const uint8_t *table, uint16_t count, const gal_blob_t *rec,
                             const uint8_t *blob, uint32_t blob_len)
{
    (void)table;
    (void)count;
    if (!rec || !blob || rec->len == 0 || rec->off > blob_len ||
        rec->len > blob_len - rec->off) {
        return NULL;
    }
    const uint8_t *p = blob + rec->off;
    if (rec->crc && gal_crc32(p, rec->len) != rec->crc) {
        return NULL;
    }
    return p;
}

const gal_art_t *gal_pack_art(const gal_pack_t *pk, uint16_t index)
{
    if (!pk || index >= pk->art_count) {
        return NULL;
    }
    return &pk->arts[index];
}

bool gal_pack_sprite(gal_pack_t *pk, uint16_t index, gal_sprite_t *out)
{
    if (!pk || !out || !pk->spr_table || index >= pk->sprite_count) {
        return false;
    }
    const uint8_t *r;
    if (pk->spr_compressed) {
#ifndef GAL_PACK_HAS_TINFL
        return false;
#else
        const uint32_t block = index / 512u;
        if (pk->spr_len < 8 || block >= rd16(pk->spr_table + 2)) return false;
        const uint32_t head = 8u + 12u * rd16(pk->spr_table + 2);
        if (head > pk->spr_len) return false;
        const uint8_t *entry = pk->spr_table + 8u + 12u * block;
        const uint32_t off = rd32(entry), size = rd16(entry + 4), n = rd16(entry + 6);
        if (!n || n > 512 || index % 512u >= n || off > pk->spr_len - head ||
            size > pk->spr_len - head - off || n * SPR_REC > sizeof(pk->img_scratch)) return false;
        if (!pk->inflate) {
            pk->inflate = malloc(sizeof(tinfl_decompressor));
            if (!pk->inflate) { gal_metrics_note_fault("oom: sprite inflate"); return false; }
        }
        size_t input = size, output = sizeof(pk->img_scratch);
        tinfl_init((tinfl_decompressor *)pk->inflate);
        const tinfl_status status = tinfl_decompress((tinfl_decompressor *)pk->inflate,
            pk->spr_table + head + off, &input, pk->img_scratch, pk->img_scratch, &output,
            TINFL_FLAG_USING_NON_WRAPPING_OUTPUT_BUF | TINFL_FLAG_PARSE_ZLIB_HEADER);
        if (status != TINFL_STATUS_DONE || input != size || output != n * SPR_REC ||
            gal_crc32(pk->img_scratch, output) != rd32(entry + 8)) {

            return false;
        }
        r = pk->img_scratch + (index % 512u) * SPR_REC;
#endif
    } else {
        r = pk->spr_table + (size_t)index * SPR_REC;
    }
    out->src = rd16(r);
    out->w = rd16(r + 2);
    out->h = rd16(r + 4);
    out->left = rds16(r + 6);
    out->top = rds16(r + 8);
    out->opacity = r[10];
    out->patch = r[11];
    out->patch_w = rd16(r + 12);
    out->patch_h = rd16(r + 14);
    out->patch_left = rds16(r + 16);
    out->patch_top = rds16(r + 18);
    out->img_left = rds16(r + 20);
    out->img_top = rds16(r + 22);
    out->face = rd16(r + 24);
    return true;
}

// JPS1 references are always bounded before copying. No allocation / large stack.
static const uint8_t *jpeg_rebuild(gal_pack_t *pk, const uint8_t *refs, uint32_t available,
                                  uint32_t expected, uint32_t crc)
{
    if (!pk || !refs || !pk->jpeg_pool || !expected || expected > sizeof(pk->img_scratch) || available < 2)
        return NULL;
    const uint16_t count = rd16(refs);
    if (!count || count > 16 || available < 2u + 2u * count || pk->jpeg_pool_len < 8) return NULL;
    const uint8_t *pool = pk->jpeg_pool;
    const uint16_t entries = rd16(pool + 4);
    const uint32_t head = 8u + 5u * entries;
    if (head > pk->jpeg_pool_len) return NULL;
    uint32_t written = 0;
    for (uint16_t i = 0; i < count; i++) {
        const uint16_t id = rd16(refs + 2u + 2u * i);
        if (id >= entries) return NULL;
        const uint8_t *r = pool + 8u + 5u * id;
        const uint32_t off = r[0] | ((uint32_t)r[1] << 8) | ((uint32_t)r[2] << 16);
        const uint32_t n = rd16(r + 3);
        if (!n || off > pk->jpeg_pool_len - head || n > pk->jpeg_pool_len - head - off ||
            n > expected - written) return NULL;
        memcpy(pk->img_scratch + written, pool + head + off, n);
        written += n;
    }
    if (written != expected || expected < 4 || pk->img_scratch[0] != 255 || pk->img_scratch[1] != 216 ||
        pk->img_scratch[expected - 2] != 255 || pk->img_scratch[expected - 1] != 217 ||
        gal_crc32(pk->img_scratch, written) != crc) return NULL;
    return pk->img_scratch;
}

const uint8_t *gal_pack_jpeg(gal_pack_t *pk, uint16_t index, uint32_t *len)
{
    if (len) *len = 0;
    if (!pk || !len || index >= pk->bg_count) return NULL;
    const gal_blob_t r = gal_pack_bg(pk, index);
    const uint8_t *data;
    if (pk->meta.shared_jpeg) {
        if (!pk->bg_blob || r.off > pk->bg_blob_len) return NULL;
        data = jpeg_rebuild(pk, pk->bg_blob + r.off, pk->bg_blob_len - r.off, r.len, r.crc);
    } else {
        data = gal_pack_blob(pk->bg_table, pk->bg_count, &r, pk->bg_blob, pk->bg_blob_len);
    }
    if (data) *len = r.len;
    return data;
}

const uint8_t *gal_pack_ui_jpeg(gal_pack_t *pk, uint16_t index, uint32_t *len)
{
    if (len) *len = 0;
    if (!pk || !len || !pk->ui_blob || pk->ui_blob_len < 2) return NULL;
    const uint16_t count = rd16(pk->ui_blob);
    const uint32_t head = 2u + 12u * count;
    if (index >= count || head > pk->ui_blob_len) return NULL;
    const uint8_t *r = pk->ui_blob + 2u + 12u * index;
    const uint32_t off = rd32(r), n = rd32(r + 4), size = pk->ui_blob_len - head;
    if (off > size || !n || n > sizeof(pk->img_scratch)) return NULL;
    const uint8_t *data = pk->ui_blob + head + off;
    const uint16_t kind = rd16(r + 8);
    if (kind == 1 && pk->meta.shared_jpeg) {
        if (size - off < 6) return NULL;
        data = jpeg_rebuild(pk, data + 4, size - off - 4, n, rd32(data));
    } else if (kind != 0 || pk->meta.shared_jpeg || n > size - off) {
        return NULL;
    }
    if (data) *len = n;
    return data;
}
