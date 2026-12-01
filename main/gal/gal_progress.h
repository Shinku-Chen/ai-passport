// main/gal/gal_progress.h —— 自动进度（NVS galprog/pos）与永久资格。
//
// 与上游对应：
//   * 自动进度 = 最后一次「正式周目」的 state（progression='story' 才写）；
//     章节试读（'chapter'）不写，Continue 不会把它当成主线进度。
//   * 永久资格 = progress.clear_{main,teatime,extra,wik}，只在 locate() 到达
//     @end 且 progression != 'chapter' 时置位。
//
// 版本 3 起使用显式小端序列化：magic/版本/长度/CRC32/包身份（版本/大小/
// bodyCRC）+ 位置。读到坏记录或外包记录时 valid=false，绝不清掉 NVS 里的
// 原始 blob；旧 v2 blob 仅迁移 4 个永久资格字节，不迁移位置/VM 旗标。
#pragma once

#include "gal_graph.h"

#include <stdbool.h>
#include <stdint.h>

#define GAL_PROGRESS_VERSION 3
#define GAL_PROGRESS_BLOB_BYTES 52

typedef struct {
    uint16_t version;
    uint16_t pack_version;
    uint32_t pack_size;
    uint32_t body_crc32;
    uint8_t valid;          // 有可继续的自动进度
    uint8_t progression;
    uint8_t section;        // 保存时 node.section
    uint16_t node;
    uint32_t index;
    int32_t flag[GAL_VM_FLAGS];
    uint8_t clear_main;
    uint8_t clear_teatime;
    uint8_t clear_extra;
    uint8_t clear_wik;
} gal_progress_t;

// 读取后按给定内容包身份/表校验；坏记录/外包记录只保留 valid=false。
void gal_progress_load(gal_progress_t *p, const gal_tables_t *t, uint16_t pack_version,
                       uint32_t pack_size, uint32_t body_crc32);
// 序列化 + nvs_set + commit + read-back；任一步失败返回 false。
bool gal_progress_save(const gal_progress_t *p, const gal_tables_t *t);
void gal_progress_clear_position(gal_progress_t *p);
bool gal_progress_configure(const gal_progress_t *p, gal_clear_t *clear);
