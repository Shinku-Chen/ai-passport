// main/air/air_store.h -- Shared Kanon NVS persistence (namespace "kanon").
#pragma once
#include "air_engine.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#define AIR_SLOT_COUNT 30
#define AIR_PREVIEW_LEN 64
#define AIR_CHAPTER_LEN 64
#define AIR_CG_WORDS 13
typedef struct {
    uint8_t text_speed;
    uint8_t auto_speed;
    uint8_t volume;
    uint8_t panel_opacity;
    uint8_t large_font;
} air_settings_t;
typedef struct {
    uint32_t magic;
    uint16_t version;
    uint16_t ending_mask;
    uint32_t cg_viewed[AIR_CG_WORDS];
    int32_t globals[AIR_FLAG_MAX];
    uint32_t crc;
} air_progress_t;
typedef struct {
    uint32_t magic;
    uint16_t version;
    uint16_t pkg;
    uint16_t chapter;
    uint16_t reserved;
    air_engine_t engine;
    char preview[AIR_PREVIEW_LEN];
    char chapter_name[AIR_CHAPTER_LEN];
    uint32_t crc;
} air_save_t;
typedef struct {
    bool available;
    uint32_t corrupt_mask; // bit0..29 manual slots, bit30 auto
    air_settings_t settings;
    air_progress_t progress;
} air_store_t;
bool air_store_init(air_store_t *store);
void air_store_default_settings(air_settings_t *settings);
void air_store_default_progress(air_progress_t *progress);
bool air_store_save_settings(air_store_t *store);
bool air_store_save_progress(air_store_t *store);
bool air_store_write_slot(air_store_t *store, int slot, const air_save_t *save);
bool air_store_read_slot(air_store_t *store, int slot, air_save_t *save);
bool air_store_write_auto(air_store_t *store, const air_save_t *save);
bool air_store_read_auto(air_store_t *store, air_save_t *save);
bool air_store_slot_exists(air_store_t *store, int slot);
bool air_store_auto_exists(air_store_t *store);
void air_store_clear_slot(air_store_t *store, int slot);
const char *air_store_pkg_prefix(void);
