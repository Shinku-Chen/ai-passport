// main/gal/gal_save.h —— 30 个浮签存档槽（NVS galsave/slotNN）。
//
// 一条存档只保存「实时运行状态」：节点/帧下标、f20/f21/f22、progression，
// 以及给列表用的预览串；永久资格（clear_*）在 gal_progress 里，不进槽位。
// 版本 3：增加 pack_crc32 + section；读档前校验包/节点/帧边界。
// 读到坏记录时返回 false，绝不覆盖 live。
#pragma once

#include "gal_graph.h"

#include <stdbool.h>
#include <stdint.h>

#define GAL_SAVE_SLOTS 30
#define GAL_SAVE_PREVIEW 40
#define GAL_SAVE_VERSION 3

typedef struct {
    uint16_t version;
    uint8_t progression;
    uint8_t section;       // node.section at save time
    uint16_t node;
    uint32_t index;
    uint32_t pack_crc32;   // body_crc32 of the exact pack; 0/foreign rejected
    int32_t flag[GAL_VM_FLAGS];
    uint16_t preview_len;
    char preview[GAL_SAVE_PREVIEW];
} gal_save_slot_t;

typedef struct {
    uint8_t valid[GAL_SAVE_SLOTS];
    gal_save_slot_t slots[GAL_SAVE_SLOTS];
} gal_save_t;

void gal_save_load_all(gal_save_t *s);
bool gal_save_write(int index, const gal_save_slot_t *slot);
bool gal_save_erase(int index);
bool gal_save_any(const gal_save_t *s);
