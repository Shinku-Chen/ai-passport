// main/aoitori/aoitori_store.h —— NVS 设置/自动进度/3 个手动档/永久解锁。
#pragma once

#include <stdbool.h>
#include <stdint.h>

typedef struct {
    uint8_t font_size;   // 16 / 20
    uint8_t text_speed;  // 0 = instant, else ms/char
    uint8_t auto_speed;  // 0 slow, 1 normal, 2 fast
    uint8_t bgm;
    uint8_t title_bg;    // 0 auto, 1 title01, 2 title02, 3 title03
    uint8_t reserved[3];
} aoi_settings_t;

typedef enum {
    AOI_STORE_OK = 0,
    AOI_STORE_ERR_INVALID,
    AOI_STORE_ERR_OPEN,
    AOI_STORE_ERR_SET,
    AOI_STORE_ERR_COMMIT,
    AOI_STORE_ERR_READBACK_QUERY,
    AOI_STORE_ERR_READBACK_LENGTH,
    AOI_STORE_ERR_READBACK_DATA,
    AOI_STORE_ERR_READBACK_COMPARE,
} aoi_store_status_t;

typedef struct {
    uint64_t pack_id;
    uint32_t pack_bytes;
    uint32_t frame;
    uint16_t node;
    uint16_t chunk;
    uint16_t flags;
    uint16_t page_start;
    uint8_t font_size;
    uint8_t reserved2;
    uint32_t stamp;
    char title[48];
    char preview[96];
} aoi_save_t;

void aoi_store_defaults(aoi_settings_t *s);
bool aoi_store_init(void);
void aoi_store_shutdown(void);
bool aoi_store_load_settings(aoi_settings_t *out);
bool aoi_store_save_settings(const aoi_settings_t *in);
bool aoi_store_load_unlock(uint16_t *out);
bool aoi_store_save_unlock(uint16_t bits);
bool aoi_store_load_progress(aoi_save_t *out);
bool aoi_store_save_progress(const aoi_save_t *in);
aoi_store_status_t aoi_store_save_progress_status(const aoi_save_t *in);
const char *aoi_store_status_text(aoi_store_status_t status);
bool aoi_store_clear_progress(void);
bool aoi_store_load_slot(uint8_t slot, aoi_save_t *out);
bool aoi_store_save_slot(uint8_t slot, const aoi_save_t *in);
aoi_store_status_t aoi_store_save_slot_status(uint8_t slot, const aoi_save_t *in);
bool aoi_store_clear_slot(uint8_t slot);
