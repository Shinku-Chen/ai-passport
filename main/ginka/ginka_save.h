#pragma once

#include "ginka_pack.h"
#include "ginka_story.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define GINKA_SAVE_SIZE 104u
#define GINKA_PREVIEW_SIZE 32u
#define GINKA_SLOT_COUNT 30u

typedef enum {
    GINKA_SAVE_OK = 0,
    GINKA_SAVE_ERR_ARGUMENT,
    GINKA_SAVE_ERR_SIZE,
    GINKA_SAVE_ERR_MAGIC,
    GINKA_SAVE_ERR_VERSION,
    GINKA_SAVE_ERR_CRC,
    GINKA_SAVE_ERR_PACK,
    GINKA_SAVE_ERR_NODE,
    GINKA_SAVE_ERR_FRAME,
    GINKA_SAVE_ERR_PREVIEW,
} ginka_save_result_t;

typedef struct {
    uint8_t text_speed;
    uint8_t auto_speed;
    uint8_t font_size;
    uint8_t auto_enabled;
} ginka_settings_t;

typedef struct {
    void *ctx;
    bool (*read)(void *ctx, const char *key, uint8_t *buf, size_t cap, size_t *len);
    bool (*write)(void *ctx, const char *key, const uint8_t *buf, size_t len);
    bool (*erase)(void *ctx, const char *key);
} ginka_store_t;

const char *ginka_save_result_str(ginka_save_result_t result);

ginka_save_result_t ginka_save_serialize(const ginka_pack_t *pack,
                                         const ginka_checkpoint_t *checkpoint,
                                         const char *preview, uint32_t saved_at,
                                         uint8_t out[GINKA_SAVE_SIZE]);
ginka_save_result_t ginka_save_deserialize(const ginka_pack_t *pack,
                                           const uint8_t *data, size_t size,
                                           ginka_checkpoint_t *checkpoint,
                                           char preview[GINKA_PREVIEW_SIZE],
                                           uint32_t *saved_at);

void ginka_store_init(ginka_store_t *store, void *ctx,
                      bool (*read)(void *, const char *, uint8_t *, size_t, size_t *),
                      bool (*write)(void *, const char *, const uint8_t *, size_t),
                      bool (*erase)(void *, const char *));

bool ginka_store_read_slot(const ginka_store_t *store, uint32_t slot, const ginka_pack_t *pack,
                           ginka_checkpoint_t *checkpoint, char preview[GINKA_PREVIEW_SIZE],
                           uint32_t *saved_at, bool *occupied, ginka_save_result_t *result);
bool ginka_store_save_slot(const ginka_store_t *store, uint32_t slot, const ginka_pack_t *pack,
                           const ginka_checkpoint_t *checkpoint, const char *preview,
                           uint32_t saved_at, ginka_save_result_t *result);
bool ginka_store_delete_slot(const ginka_store_t *store, uint32_t slot);
bool ginka_store_any_slot(const ginka_store_t *store, const ginka_pack_t *pack, bool *any);

bool ginka_store_load_settings(const ginka_store_t *store, ginka_settings_t *settings);
bool ginka_store_save_settings(const ginka_store_t *store, const ginka_settings_t *settings);
bool ginka_store_load_progress(const ginka_store_t *store, uint32_t *progress);
bool ginka_store_save_progress(const ginka_store_t *store, uint32_t progress);

void ginka_save_preview(const char *text, char out[GINKA_PREVIEW_SIZE]);
