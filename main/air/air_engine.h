// main/air/air_engine.h —— 《AIR》剧情图状态机（不依赖 ESP-IDF/LVGL）。
//
// AIR 的源引擎是一个节点图：每个节点有若干帧文本，帧末按 next 条件跳转，或
// 展示 choices。本层把条件、flag、章节完成位和结局映射成可宿主机测试的纯 C
// 状态机；文本解码与绘制留在上层。
#pragma once

#include "air_pack.h"

#include <stdbool.h>
#include <stdint.h>

#define AIR_ENGINE_MAX_VISIBLE 8u

typedef enum {
    AIR_STEP_LINE = 0,
    AIR_STEP_CHOICE,
    AIR_STEP_END,
    AIR_STEP_ERROR,
} air_step_t;

typedef struct {
    uint16_t node;
    uint16_t frame;
    int16_t flags[AIR_FLAG_MAX];
    uint16_t picture;
    uint32_t clear;              // 本周目获得的通关位（AIR_CLEAR_*）
    uint16_t ending;             // 当前结局下标；AIR_NONE16 = 无
    uint8_t completed;           // 当前节点的 complete 已结算
    uint8_t ended;
    uint8_t error;
} air_engine_t;

typedef struct {
    air_step_t kind;
    uint16_t node;
    uint16_t frame;
    uint16_t picture;
    uint8_t speaker;
    uint8_t date;
    uint8_t flags;
    uint8_t visible;             // CHOICE: 可见项数
    uint16_t visible_index[AIR_ENGINE_MAX_VISIBLE];  // CHOICE: 实际下标
    uint16_t ending;
} air_engine_view_t;

// 开始新一轮。unlocked 是永久通关位，用来种入 dreamClear/summerClear/airClear。
void air_engine_start(air_engine_t *engine, const air_pack_t *pack, uint16_t node,
                      uint32_t unlocked);

// 读取当前停点；不改变状态。
air_step_t air_engine_view(const air_engine_t *engine, const air_pack_t *pack,
                           air_engine_view_t *view);

// 推进一句 / 从选择进入目标 / 结算节点末尾跳转。
bool air_engine_advance(air_engine_t *engine, const air_pack_t *pack);

// 选择可见项下标（0..view.visible-1）。
bool air_engine_choose(air_engine_t *engine, const air_pack_t *pack, uint8_t visible_index);

// 当前帧文本 / 说话人 / 日期（UTF-8，复制到调用方缓冲）。
uint32_t air_engine_text(const air_pack_t *pack, const air_engine_t *engine, char *buf, size_t cap);
uint32_t air_engine_speaker(const air_pack_t *pack, const air_engine_t *engine, char *buf, size_t cap);
uint32_t air_engine_date(const air_pack_t *pack, const air_engine_t *engine, char *buf, size_t cap);

// 当前节点的原始 id / 章节名 / 路线。
const char *air_engine_node_id(const air_pack_t *pack, const air_engine_t *engine);
const char *air_engine_chapter_title(const air_pack_t *pack, const air_engine_t *engine);
const char *air_engine_route_title(const air_pack_t *pack, const air_engine_t *engine);

// 存档恢复：直接写状态（调用方保证 node/frame 来自同一包版本）。
void air_engine_restore(air_engine_t *engine, const air_engine_t *saved);