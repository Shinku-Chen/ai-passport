// main/air/air_store.h -- NVS persistence for Hamidashi (namespace "hamidashi").
#pragma once

#include "air_engine.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define AIR_SLOT_COUNT 3
#define AIR_PREVIEW_LEN 96
#define AIR_CHAPTER_LEN 64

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
    uint16_t clear_mask;      // bit 0 normal, 1 hiy, 2 kan, 3 asu, 4 shi
    uint16_t unlocked_mask;   // route entry flags from the common package
    uint16_t selected_route;  // last route handoff
    uint16_t handoff;         // 1 after common handoff until consumed
    uint16_t reserved;
} air_progress_t;

typedef struct {
    uint32_t magic;
    uint16_t version;
    uint16_t pkg;             // 0 common, 1 hiy, 2 kan, 3 asu, 4 shi
    uint16_t chapter;
    uint16_t reserved;
    air_engine_t engine;
    char preview[AIR_PREVIEW_LEN];
    char chapter_name[AIR_CHAPTER_LEN];
    uint32_t crc;
} air_save_t;

typedef struct {
    bool available;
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
