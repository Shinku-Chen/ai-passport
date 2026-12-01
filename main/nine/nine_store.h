// Per-title NVS storage. Every record carries a magic, version, episode id and
// CRC32, so a record written by another episode (or a torn write) never loads.
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "gal_settings.h"

#define NINE_STORE_NAMESPACE "ninenewep"
#define NINE_STORE_SLOTS 3u

typedef struct {
    uint32_t magic;
    uint16_t version;
    uint8_t endings;      // bit0 = loop1, bit1 = true, bit2 = special omk
    uint8_t bg;           // preferred title background 0..7
    uint32_t chapters;    // bit per chapter visited (19 used)
    uint32_t crc;
} nine_unlock_blob_t;

typedef struct {
    bool ok;
    bool dirty;
} nine_store_t;

typedef enum {
    NINE_STORE_OK = 0,
    NINE_STORE_NO_NVS,
    NINE_STORE_NOT_FOUND,
    NINE_STORE_SET_FAIL,
    NINE_STORE_COMMIT_UNKNOWN,
    NINE_STORE_READBACK_QUERY_FAIL,
    NINE_STORE_READBACK_LENGTH_FAIL,
    NINE_STORE_READBACK_DATA_FAIL,
    NINE_STORE_READBACK_COMPARE_FAIL,
    NINE_STORE_CORRUPT,
    NINE_STORE_IO_ERROR,
    NINE_STORE_LENGTH_ERROR,
    NINE_STORE_NO_MEM,
    NINE_STORE_INVALID_ARG,
} nine_store_result_t;

const char *nine_store_result_name(nine_store_result_t result);

typedef struct {
    gal_settings_t display;
    uint8_t title_bg;
} nine_cfg_t;

bool nine_store_open(nine_store_t *store);
// Result variants separate absence, medium errors, set/commit/readback stages.
nine_store_result_t nine_store_get_result(nine_store_t *store, const char *key,
                                          void *out, size_t cap, size_t *length);
nine_store_result_t nine_store_put_result(nine_store_t *store, const char *key,
                                          const void *data, size_t length);
bool nine_store_get(nine_store_t *store, const char *key, void *out, size_t cap,
                    size_t *length);
bool nine_store_put(nine_store_t *store, const char *key, const void *data, size_t length);

// Settings: defaults on any failure, never half-applied.
void nine_cfg_default(nine_cfg_t *cfg);
nine_store_result_t nine_cfg_load_result(nine_store_t *store, nine_cfg_t *cfg);
nine_store_result_t nine_cfg_save_result(nine_store_t *store, const nine_cfg_t *cfg);
bool nine_cfg_load(nine_store_t *store, nine_cfg_t *cfg);
bool nine_cfg_save(nine_store_t *store, const nine_cfg_t *cfg);

// Permanent ending / title-background record. Independent from saves.
void nine_unlock_clear(nine_unlock_blob_t *out);
nine_store_result_t nine_unlock_load_result(nine_store_t *store, nine_unlock_blob_t *out);
nine_store_result_t nine_unlock_save_result(nine_store_t *store, const nine_unlock_blob_t *in);
bool nine_unlock_load(nine_store_t *store, nine_unlock_blob_t *out);
bool nine_unlock_save(nine_store_t *store, const nine_unlock_blob_t *in);

#ifdef NINE_STORE_HOST
// Test hooks: inspect the raw record and simulate write failures.
void nine_store_test_clear(void);
void nine_store_test_fail_writes(int fail);
#endif
