// main/gal/gal_pack.h —— 内容包（mahoyo.pack）的加载与校验。
//
// 内容包由 tools/mahoyo_pack.py 从固定提交的上游源码生成：扁平小端二进制，
// 32 字节头 + 16 字节/节 的目录 + 各节数据。表项在这里解码成宿主结构体，
// 大块文本/图像仍指向只读区（固件里是 flash mmap，宿主机测试里是文件缓冲）。
//
// 校验策略（真机教训）：不把整包做一次位串 CRC —— 那会在 boot 阶段卡住 IDLE，
// 触发 5 s 任务看门狗。这里只做：头部/目录边界检查 + 元数据各节 CRC（CRC32 查表，
// 每 64 KB 让出一次），图像/音频等大块按使用时的单条记录 CRC 校验；任何一条坏
// 记录都走错误页，绝不跳过未显示的内容。
#pragma once

#include "gal_graph.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define GAL_PACK_MAGIC "MHYO"
#define GAL_PACK_VERSION 2u
#define GAL_TEXT_BLOCK_MAX 8192
// 最大一张表情图集 256x256 缩到 160/432 后约 95x95=9,025 B，加调色板与头 <10 KB。
// 实测：新画布下最大 face 133x133 = 17,689 px（+调色板/头 ≈17,729），
// 最大立绘 124x121。取 20,480 B（4 的倍数，留 ~2.7 KB 余量）。
#define GAL_IMG_SCRATCH 20480
#define GAL_PACK_ERR_MSG 96

// 文本读取结果：把“这一段就是空串”和“解码/寻址失败”分开，
// 调用方不能把失败当空串继续推进。
typedef enum {
    GAL_TEXT_OK = 0,
    GAL_TEXT_EMPTY,
    GAL_TEXT_DECODE_FAILED,
} gal_text_result_t;

typedef struct {
    uint32_t off;
    uint32_t len;
    uint16_t w;
    uint16_t h;
    uint32_t crc;
} gal_blob_t;

typedef struct {
    uint16_t w, h;
    uint8_t palette_count;
    uint8_t alpha_index_bits; // 0: legacy MI1; 3/4: MIR residual alpha
    bool column_major;       // MIV: same codes, stored by columns for compression.
    const uint8_t *palette;   // RGBA x palette_count
    const uint8_t *pixels;    // w*h 索引
} gal_image_t;

typedef struct {
    uint16_t first_sprite;
    uint16_t sprite_count;
} gal_art_t;

typedef struct {
    uint16_t src;          // 体绘下标（0xFFFF = 缺）
    uint16_t w, h;
    int16_t left, top;
    uint8_t opacity;
    uint8_t patch;
    uint16_t patch_w, patch_h;
    int16_t patch_left, patch_top;
    int16_t img_left, img_top;
    uint16_t face;         // 表情图集下标（0xFFFF = 无）
} gal_sprite_t;

typedef struct {
    const uint8_t *base;
    uint32_t size;

    gal_tables_t t;

    uint16_t node_count;
    uint16_t edge_count;
    uint16_t opt_count;

    const uint8_t *bg_table;
    uint16_t bg_count;
    const uint8_t *bg_blob;
    uint32_t bg_blob_len;

    const uint8_t *port_table;
    uint16_t port_count;
    const uint8_t *port_blob;
    uint32_t port_blob_len;

    const uint8_t *face_table;
    uint16_t face_count;
    const uint8_t *face_blob;
    uint32_t face_blob_len;

    const gal_art_t *arts;
    uint16_t art_count;
    const uint8_t *spr_table;     // 原始 26 B/条记录，按需解码
    uint16_t sprite_count;
    bool spr_compressed;
    uint32_t spr_len;

    const uint8_t *op_table;
    uint16_t op_count;
    const uint8_t *op_blob;
    uint32_t op_blob_len;

    const uint8_t *jpeg_pool;
    uint32_t jpeg_pool_len;
    const uint8_t *ui_blob;
    uint32_t ui_blob_len;

    struct {
        uint16_t initial;
        uint16_t wik_initial;
        uint16_t wik_starts[4];
        uint8_t shared_jpeg;
        uint8_t no_op;          // META flags bit0：本包显式不含 OP 视频
    } meta;

    // 文本块索引（format 2）
    uint16_t text_blocks;
    const uint8_t *text_index;     // 12 B/块
    const uint8_t *text_payload;
    uint32_t text_payload_len;

    // 音频（format 2）：AUDT 记录 + AUDI 包长 + AUDP 包体
    const uint8_t *audio_table;
    uint16_t audio_count;
    const uint8_t *audio_index;
    uint32_t audio_index_len;
    const uint8_t *audio_packets;
    uint32_t audio_packets_len;
    bool audio_compact; // AUDT2: u7 packet length + 1 TOC bit, payload omits TOC.

    // 运行时缓存（非线程安全：只在 LVGL/音频任务各自串行使用）
    void *inflate;   // tinfl_decompressor*（只在固件里实例化；宿主测试不跑解压）
    uint8_t text_cache[GAL_TEXT_BLOCK_MAX + 1];
    int text_cache_block;
    gal_text_result_t text_status;
    uint8_t img_scratch[GAL_IMG_SCRATCH];

    uint16_t pack_version; // 包头版本（GAL_PACK_VERSION），用于自动进度身份
    uint32_t body_crc32;   // 包体 CRC32（header+目录之后的全部 body），用于存档身份
    uint32_t media_bytes;
    bool has_media;
} gal_pack_t;

// 在已映射到内存的内容包上建表。失败时 err 写入原因（UTF-8，可直接显示）。
typedef struct { uint32_t off; uint32_t len; uint32_t idx_off; uint32_t packets;
                 uint32_t samples; uint32_t rate; uint32_t pre_skip; } gal_audio_t;
typedef struct { const uint8_t *data; uint16_t len, stored_len; } gal_audio_packet_t;

bool gal_pack_load(gal_pack_t *pk, const uint8_t *base, uint32_t size, char *err, size_t err_cap);
// 读头/目录做有界校验并给出声明长度；调用方再把 total 交给严格 loader。
uint32_t gal_pack_mapped_len(void);
// STRS 段（章节名/标题/CG 标签/选项文案）的边界安全读取：返回 "" 表示越界。
const char *gal_pack_str(const gal_pack_t *pk, uint32_t off);
bool gal_pack_probe(const uint8_t *base, uint32_t mapped, uint32_t *out_total,
                    char *err, size_t err_cap);

// 从 flash 的 assets 分区映射并加载（真机路径；宿主机测试直接用 gal_pack_load）。
bool gal_pack_mount(gal_pack_t *pk, char *err, size_t err_cap);
void gal_pack_unmount(gal_pack_t *pk);

void gal_pack_release(gal_pack_t *pk);

// 字节级 CRC32（多项式与上游/zip 相同）。查表实现，不阻塞看门狗。
uint32_t gal_crc32(const uint8_t *data, size_t len);

// 取一条记录并校验它的 CRC。返回 NULL 表示越界或校验失败。
const uint8_t *gal_pack_blob(const uint8_t *table, uint16_t count, const gal_blob_t *rec,
                             const uint8_t *blob, uint32_t blob_len);

gal_blob_t gal_pack_bg(const gal_pack_t *pk, uint16_t index);
gal_blob_t gal_pack_portrait(const gal_pack_t *pk, uint16_t index);
gal_blob_t gal_pack_face(const gal_pack_t *pk, uint16_t index);
const gal_art_t *gal_pack_art(const gal_pack_t *pk, uint16_t index);
gal_audio_t gal_pack_audio(const gal_pack_t *pk, uint16_t index);
// Compact packets are reconstructed byte-exactly into caller-owned 128 B scratch.
bool gal_pack_audio_packet(const gal_pack_t *pk, const gal_audio_t *audio,
                           uint32_t packet, uint32_t data_offset,
                           uint8_t *scratch, size_t capacity, gal_audio_packet_t *out);
uint32_t gal_pack_audio_offset(const gal_pack_t *pk, const gal_audio_t *a, uint32_t index,
                               uint32_t *len);

// format 2：按帧文本偏移取一条字符串（内部按 8 KB 块解压并缓存）。
// 返回的指针在下一次调用前有效；找不到/解压失败返回 ""。
const char *gal_pack_text_at(gal_pack_t *pk, uint32_t off);
gal_text_result_t gal_pack_text_result(const gal_pack_t *pk);
// 离开阅读路径（回到封面/播放 OP）时释放 11 KB 的解压状态；下次取文本会重新分配。
void gal_pack_text_release(gal_pack_t *pk);

// format 2：解压一张 MI1 调色板图（体绘/表情），pixels 指向 pk->img_scratch。
bool gal_pack_image(gal_pack_t *pk, const uint8_t *blob, uint32_t blob_len,
                    const uint8_t *table, uint16_t count, uint16_t index, gal_image_t *out);
bool gal_pack_sprite(gal_pack_t *pk, uint16_t index, gal_sprite_t *out);

// Reconstruct into the existing bounded image workspace; full JPEG CRC retained.
const uint8_t *gal_pack_jpeg(gal_pack_t *pk, uint16_t index, uint32_t *len);
const uint8_t *gal_pack_ui_jpeg(gal_pack_t *pk, uint16_t index, uint32_t *len);
static inline uint8_t gal_image_code_at(const gal_image_t *img, uint16_t x, uint16_t y)
{
    return img->pixels[img->column_major ? (size_t)x * img->h + y : (size_t)y * img->w + x];
}
static inline uint8_t gal_image_index(const gal_image_t *img, uint8_t code)
{
    return img->alpha_index_bits ? (uint8_t)(code & (img->palette_count - 1u)) : code;
}
static inline uint8_t gal_image_alpha(const gal_image_t *img, uint8_t code)
{
    const uint8_t index = gal_image_index(img, code);
    if (index >= img->palette_count) return 0;
    if (!img->alpha_index_bits) return img->palette[index * 4u + 3u];
    const uint32_t levels = (1u << (8u - img->alpha_index_bits)) - 1u;
    const uint32_t q = ((code >> img->alpha_index_bits) + img->palette[index * 4u + 3u]) & levels;
    return (uint8_t)((q * 255u + levels / 2u) / levels);
}
