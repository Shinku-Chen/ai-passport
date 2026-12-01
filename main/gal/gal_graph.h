// main/gal/gal_graph.h —— 剧情图虚拟机（《魔法使之夜》移植的纯逻辑层）。
//
// 与上游 mahoyo-rw5 的 src/common/engine.js 一一对应。表数据全部留在内容包
// （flash）里，按需解码单条记录：不在 RAM 里建整表，也不用未对齐的 packed
// 结构体直接强转。宿主可测：tests/test_gal_graph.c。
#pragma once

#include <stdbool.h>
#include <stdint.h>

// 控制帧：无可见正文（CTD 行为空/仅控制）。VM 自动越过，保留帧计数与后续状态。
#define GAL_FRAME_CONTROL 0xFFFFFFFFu

#define GAL_VM_FLAGS 3
#define GAL_VM_VISIBLE_MAX 16
#define GAL_VM_HISTORY 80
#define GAL_VM_PREVIEW 80

enum {
    GAL_SECTION_NONE = 0,
    GAL_SECTION_MAIN = 1,
    GAL_SECTION_TEATIME = 2,
    GAL_SECTION_EXTRA = 3,
    GAL_SECTION_WIK = 4,
};

enum { GAL_PROG_STORY = 0, GAL_PROG_CHAPTER = 1 };

typedef struct {
    uint8_t clear_main;
    uint8_t clear_teatime;
    uint8_t clear_extra;
    uint8_t clear_wik;
} gal_clear_t;

typedef struct {
    uint32_t first_frame;
    uint16_t frame_count;
    uint16_t first_edge;
    uint8_t edge_count;
    uint8_t opt_count;
    uint8_t section;
    uint8_t flags;
    uint16_t first_opt;
    uint32_t chapter_off;
    uint32_t title_off;
} gal_node_t;

typedef struct {
    uint16_t to;
    uint8_t cond_kind;
    uint8_t cond_flag;
    uint8_t cond_op;
    int32_t cond_val;
} gal_edge_t;

typedef struct {
    uint32_t text_off;
    uint16_t to;
    uint8_t effect_kind;
    uint8_t effect_flag;
    uint8_t when_kind;
    uint8_t when_flag;
    uint8_t when_op;
    int32_t effect_val;
    int32_t when_val;
} gal_opt_t;

typedef struct {
    uint32_t text_off;
    uint16_t bg;
    uint16_t art;
} gal_frame_t;

typedef struct {
    uint16_t node;
    uint8_t section;
    uint32_t title_off;
    uint32_t chapter_off;
} gal_chapter_t;

typedef struct {
    uint16_t bg;
    uint32_t title_off;
} gal_gallery_t;

// 内容包表的只读视图：全部指向 flash（或宿主测试的内存缓冲），按需解码。
typedef struct {
    const uint8_t *node_raw;
    uint16_t node_count;
    const uint8_t *edge_raw;
    uint16_t edge_count;
    const uint8_t *opt_raw;
    uint16_t opt_count;
    const uint8_t *frame_raw;      // 8 B/帧，4 字节对齐，可直接按 gal_frame_t 读
    uint32_t frame_count;
    const char *text;
    uint32_t text_len;
    const char *strings;
    uint32_t strings_len;
    const uint8_t *chap_raw;
    uint16_t chapter_count;
    const uint8_t *gall_raw;
    uint16_t gallery_count;
    uint16_t initial_node;
    uint16_t wik_initial_node;
} gal_tables_t;

typedef enum { GAL_LOC_END = 0, GAL_LOC_OP, GAL_LOC_FRAME, GAL_LOC_CHOICE } gal_loc_kind_t;

typedef struct {
    gal_loc_kind_t kind;
    uint16_t node;
    uint32_t index;
    uint32_t total;
    uint16_t visible[GAL_VM_VISIBLE_MAX];
    uint8_t visible_count;
    uint8_t section;
    uint32_t title_off;
    uint32_t chapter_off;
} gal_loc_t;

typedef struct {
    uint16_t node;
    uint32_t index;
    int32_t flag[GAL_VM_FLAGS];
    uint8_t progression;
} gal_vm_checkpoint_t;

typedef struct {
    uint16_t node;
    uint32_t index;
    int32_t flag[GAL_VM_FLAGS];
    uint8_t progression;
    gal_vm_checkpoint_t history[GAL_VM_HISTORY];
    uint8_t history_count;
} gal_vm_t;

// 按需解码单条记录（边界检查；失败返回 false，不读越界）。
bool gal_node_at(const gal_tables_t *t, uint16_t index, gal_node_t *out);
bool gal_edge_at(const gal_tables_t *t, uint16_t index, gal_edge_t *out);
bool gal_opt_at(const gal_tables_t *t, uint16_t index, gal_opt_t *out);
bool gal_chapter_at(const gal_tables_t *t, uint16_t index, gal_chapter_t *out);
bool gal_gallery_at(const gal_tables_t *t, uint16_t index, gal_gallery_t *out);
const gal_frame_t *gal_frame_at(const gal_tables_t *t, uint32_t index);

void gal_vm_create(gal_vm_t *vm, uint8_t progression);
bool gal_vm_restore(gal_vm_t *vm, const gal_vm_checkpoint_t *saved);
void gal_vm_checkpoint(const gal_vm_t *vm, gal_vm_checkpoint_t *out);
bool gal_vm_locate(const gal_tables_t *t, gal_vm_t *vm, gal_clear_t *clear, gal_loc_t *out);
bool gal_vm_advance(const gal_tables_t *t, gal_vm_t *vm, gal_clear_t *clear, gal_loc_t *out);
bool gal_vm_choose(const gal_tables_t *t, gal_vm_t *vm, gal_clear_t *clear, uint8_t visible,
                   gal_loc_t *out);
bool gal_vm_skip_chapter(const gal_tables_t *t, gal_vm_t *vm, gal_clear_t *clear, gal_loc_t *out);
bool gal_vm_previous(const gal_tables_t *t, gal_vm_t *vm, gal_clear_t *clear, gal_loc_t *out);

const char *gal_pack_string(const gal_tables_t *t, uint32_t off);
