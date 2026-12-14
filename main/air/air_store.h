// main/air/air_store.h —— AIR 的 NVS 持久化：设置、进度、3 个手动档 + 自动档。
#pragma once

#include "air_engine.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define AIR_SLOT_COUNT 3
#define AIR_SAVE_MAX 640
#define AIR_PREVIEW_LEN 96
#define AIR_CHAPTER_LEN 64

typedef struct {
    uint8_t text_speed;     // 0 即时；1/2/3 = 快/标准/慢
    uint8_t auto_speed;     // 0 慢 / 1 标准 / 2 快
    uint8_t volume;         // 0..100
    uint8_t panel_opacity;  // 0..4
    uint8_t large_font;     // 0 small (3 lines), 1 large (2 lines)
} air_settings_t;

typedef struct {
    uint32_t clear;         // AIR_CLEAR_*
    uint16_t endings;       // 15 个结局位
    uint8_t cg_seen[(AIR_GALLERY_MAX + 7) / 8];
} air_progress_t;

typedef struct {
    uint32_t magic;
    uint16_t version;
    uint16_t flags;
    air_engine_t engine;
    uint32_t progress_clear;
    uint32_t crc;
    uint16_t chapter;
    uint16_t endings;
    char preview[AIR_PREVIEW_LEN];
    char chapter_name[AIR_CHAPTER_LEN];
} air_save_t;

typedef struct {
    bool available;
    air_settings_t settings;
    air_progress_t progress;
} air_store_t;

bool air_store_init(air_store_t *store);
void air_store_default_settings(air_settings_t *settings);
bool air_store_save_settings(air_store_t *store);
bool air_store_save_progress(air_store_t *store);

bool air_store_write_slot(air_store_t *store, int slot, const air_save_t *save);
bool air_store_read_slot(air_store_t *store, int slot, air_save_t *save);
bool air_store_write_auto(air_store_t *store, const air_save_t *save);
bool air_store_read_auto(air_store_t *store, air_save_t *save);
bool air_store_slot_exists(air_store_t *store, int slot);
void air_store_clear_slot(air_store_t *store, int slot);