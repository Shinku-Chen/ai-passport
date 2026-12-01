// main/gal/gal_ogg.h —— Ogg 页/包遍历（纯逻辑，宿主可测）。
//
// Opus 曲目在内容包里是原始 Ogg 文件：播放前必须按页取出音频包，再交给
// libopus 解码；同时要用 OpusHead 的 pre-skip 与末页 granule 做首尾裁剪，
// 保证时长与源一致（304.481 s / 199.161 s），而不是“能出声”。
#pragma once

#include <stdbool.h>
#include <stdint.h>

typedef struct {
    uint32_t pre_skip;      // OpusHead pre-skip（48 kHz 样本数）
    uint8_t channels;
    uint16_t version;
    uint64_t last_granule;  // 最后一个非零 granule（48 kHz 计数）
} gal_ogg_info_t;

// 遍历所有包；整个包（含跨页续包）通过 cb 交出，len 不含头部。
// scratch 用于拼跨页包，建议 4096 字节；返回 false 表示数据被截断/损坏。
typedef bool (*gal_ogg_packet_cb)(void *ctx, const uint8_t *pkt, uint32_t len);

bool gal_ogg_walk(const uint8_t *data, uint32_t len, uint8_t *scratch, uint32_t scratch_cap,
                  gal_ogg_packet_cb cb, void *ctx, gal_ogg_info_t *info, uint32_t *packet_count);

// 解码后应保留的样本数（48 kHz）：last_granule - pre_skip。
uint64_t gal_ogg_playable_samples(const gal_ogg_info_t *info);
