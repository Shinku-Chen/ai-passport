#include "nine_store.h"
#include "nine_format.h"

#include "esp_err.h"
#include "esp_log.h"
#include "nvs.h"

#include <string.h>

static const char *TAG = "nine_store";
static nvs_handle_t s_nvs;
static bool s_open;
#ifdef NINE_STORE_HOST
static int s_fail_writes;
#endif

#define CFG_MAGIC 0x4746434eu  // "NCFG"
#define UNLOCK_MAGIC 0x4c4e554eu  // "NUNL"
#define CFG_VERSION 1u
#define UNLOCK_VERSION 1u
#define VERIFY_CAP 1120u

static uint8_t s_verify[VERIFY_CAP];

const char *nine_store_result_name(nine_store_result_t result)
{
    switch (result) {
    case NINE_STORE_OK: return "OK";
    case NINE_STORE_NO_NVS: return "NO_NVS";
    case NINE_STORE_NOT_FOUND: return "NOT_FOUND";
    case NINE_STORE_SET_FAIL: return "SET_FAIL";
    case NINE_STORE_COMMIT_UNKNOWN: return "COMMIT_UNKNOWN";
    case NINE_STORE_READBACK_QUERY_FAIL: return "READBACK_QUERY_FAIL";
    case NINE_STORE_READBACK_LENGTH_FAIL: return "READBACK_LENGTH_FAIL";
    case NINE_STORE_READBACK_DATA_FAIL: return "READBACK_DATA_FAIL";
    case NINE_STORE_READBACK_COMPARE_FAIL: return "READBACK_COMPARE_FAIL";
    case NINE_STORE_CORRUPT: return "CORRUPT";
    case NINE_STORE_IO_ERROR: return "IO_ERROR";
    case NINE_STORE_LENGTH_ERROR: return "LENGTH_ERROR";
    case NINE_STORE_NO_MEM: return "NO_MEM";
    case NINE_STORE_INVALID_ARG: return "INVALID_ARG";
    default: return "UNKNOWN";
    }
}

typedef struct {
    uint32_t magic;
    uint16_t version;
    uint16_t reserved;
    uint8_t text_speed;
    uint8_t font_large;
    uint8_t auto_play;
    uint8_t transparency;
    uint8_t title_bg;
    uint8_t pad[3];
    uint32_t crc;
} cfg_record_t;

static uint32_t crc_with_zero(const void *data, size_t size, size_t offset, size_t len)
{
    const uint8_t *p = (const uint8_t *)data;
    uint32_t crc = UINT32_MAX;
    for (size_t i = 0; i < size; ++i) {
        uint8_t b = i >= offset && i - offset < len ? 0 : p[i];
        crc ^= b;
        for (unsigned k = 0; k < 8; ++k)
            crc = (crc >> 1) ^ (0xedb88320u & (0u - (crc & 1u)));
    }
    return ~crc;
}

bool nine_store_open(nine_store_t *store)
{
    if (!store) return false;
    memset(store, 0, sizeof(*store));
    if (s_open) {
        store->ok = true;
        return true;
    }
    const esp_err_t err = nvs_open(NINE_STORE_NAMESPACE, NVS_READWRITE, &s_nvs);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "NVS namespace unavailable: %s", esp_err_to_name(err));
        return false;
    }
    s_open = true;
    store->ok = true;
    return true;
}

nine_store_result_t nine_store_get_result(nine_store_t *store, const char *key,
                                          void *out, size_t cap, size_t *length)
{
    if (!store || !key || !out || !length || cap == 0) return NINE_STORE_INVALID_ARG;
    if (!store->ok) return NINE_STORE_NO_NVS;
    size_t len = 0;
    esp_err_t err = nvs_get_blob(s_nvs, key, NULL, &len);
    if (err == ESP_ERR_NVS_NOT_FOUND) return NINE_STORE_NOT_FOUND;
    if (err != ESP_OK) return NINE_STORE_IO_ERROR;
    if (len > cap) { *length = len; return NINE_STORE_NO_MEM; }
    size_t got = cap;
    err = nvs_get_blob(s_nvs, key, out, &got);
    if (err == ESP_ERR_NVS_NOT_FOUND) return NINE_STORE_NOT_FOUND;
    if (err == ESP_ERR_NVS_INVALID_LENGTH) return NINE_STORE_LENGTH_ERROR;
    if (err != ESP_OK) return NINE_STORE_IO_ERROR;
    if (got != len) return NINE_STORE_LENGTH_ERROR;
    *length = got;
    return NINE_STORE_OK;
}

nine_store_result_t nine_store_put_result(nine_store_t *store, const char *key,
                                          const void *data, size_t length)
{
    if (!store || !key || !data || !length) return NINE_STORE_INVALID_ARG;
    if (!store->ok) return NINE_STORE_NO_NVS;
    if (length > VERIFY_CAP) return NINE_STORE_NO_MEM;
#ifdef NINE_STORE_HOST
    if (s_fail_writes > 0) {
        --s_fail_writes;
        store->dirty = true;
        return NINE_STORE_SET_FAIL;
    }
#endif
    if (nvs_set_blob(s_nvs, key, data, length) != ESP_OK) {
        store->dirty = true;
        return NINE_STORE_SET_FAIL;
    }
    if (nvs_commit(s_nvs) != ESP_OK) {
        store->dirty = true;
        return NINE_STORE_COMMIT_UNKNOWN;
    }
    size_t qlen = 0;
    esp_err_t err = nvs_get_blob(s_nvs, key, NULL, &qlen);
    if (err != ESP_OK) {
        store->dirty = true;
        return NINE_STORE_READBACK_QUERY_FAIL;
    }
    if (qlen != length) {
        store->dirty = true;
        return NINE_STORE_READBACK_LENGTH_FAIL;
    }
    size_t got = VERIFY_CAP;
    err = nvs_get_blob(s_nvs, key, s_verify, &got);
    if (err == ESP_ERR_NVS_INVALID_LENGTH) {
        store->dirty = true;
        return NINE_STORE_READBACK_LENGTH_FAIL;
    }
    if (err != ESP_OK) {
        store->dirty = true;
        return NINE_STORE_READBACK_DATA_FAIL;
    }
    if (got != length) {
        store->dirty = true;
        return NINE_STORE_READBACK_LENGTH_FAIL;
    }
    if (memcmp(s_verify, data, length) != 0) {
        store->dirty = true;
        return NINE_STORE_READBACK_COMPARE_FAIL;
    }
    store->dirty = false;
    return NINE_STORE_OK;
}

bool nine_store_get(nine_store_t *store, const char *key, void *out, size_t cap,
                    size_t *length)
{
    return nine_store_get_result(store, key, out, cap, length) == NINE_STORE_OK;
}

bool nine_store_put(nine_store_t *store, const char *key, const void *data, size_t length)
{
    return nine_store_put_result(store, key, data, length) == NINE_STORE_OK;
}

void nine_cfg_default(nine_cfg_t *cfg)
{
    if (!cfg) return;
    memset(cfg, 0, sizeof(*cfg));
    gal_settings_default(&cfg->display);
    cfg->title_bg = 0;
}

static void cfg_to_record(const nine_cfg_t *cfg, cfg_record_t *r)
{
    memset(r, 0, sizeof(*r));
    r->magic = CFG_MAGIC;
    r->version = CFG_VERSION;
    r->text_speed = cfg->display.text_speed > 3 ? 1 : cfg->display.text_speed;
    r->font_large = cfg->display.font_large ? 1 : 0;
    r->auto_play = cfg->display.auto_play ? 1 : 0;
    r->transparency = cfg->display.panel_transparency;
    if (r->transparency < GAL_TRANSPARENCY_MIN || r->transparency > GAL_TRANSPARENCY_MAX ||
        (r->transparency - GAL_TRANSPARENCY_MIN) % GAL_TRANSPARENCY_STEP != 0)
        r->transparency = GAL_TRANSPARENCY_DEFAULT;
    r->title_bg = cfg->title_bg > 7 ? 0 : cfg->title_bg;
    r->crc = crc_with_zero(r, sizeof(*r), offsetof(cfg_record_t, crc), sizeof(r->crc));
}

static bool record_to_cfg(const cfg_record_t *r, nine_cfg_t *cfg)
{
    if (r->magic != CFG_MAGIC || r->version != CFG_VERSION) return false;
    if (r->crc != crc_with_zero(r, sizeof(*r), offsetof(cfg_record_t, crc), sizeof(r->crc)))
        return false;
    if (r->text_speed > 3 || r->font_large > 1 || r->auto_play > 1 || r->title_bg > 7)
        return false;
    if (r->transparency < GAL_TRANSPARENCY_MIN || r->transparency > GAL_TRANSPARENCY_MAX ||
        (r->transparency - GAL_TRANSPARENCY_MIN) % GAL_TRANSPARENCY_STEP != 0)
        return false;
    nine_cfg_default(cfg);
    cfg->display.text_speed = r->text_speed;
    cfg->display.font_large = r->font_large;
    cfg->display.auto_play = r->auto_play;
    cfg->display.panel_transparency = r->transparency;
    cfg->title_bg = r->title_bg;
    return true;
}

nine_store_result_t nine_cfg_load_result(nine_store_t *store, nine_cfg_t *cfg)
{
    if (!cfg) return NINE_STORE_INVALID_ARG;
    nine_cfg_default(cfg);
    cfg_record_t r;
    size_t len = 0;
    nine_store_result_t res =
        nine_store_get_result(store, "cfg", &r, sizeof(r), &len);
    if (res != NINE_STORE_OK) return res;
    if (len != sizeof(r)) return NINE_STORE_LENGTH_ERROR;
    return record_to_cfg(&r, cfg) ? NINE_STORE_OK : NINE_STORE_CORRUPT;
}

nine_store_result_t nine_cfg_save_result(nine_store_t *store, const nine_cfg_t *cfg)
{
    if (!store || !cfg) return NINE_STORE_INVALID_ARG;
    cfg_record_t r;
    cfg_to_record(cfg, &r);
    return nine_store_put_result(store, "cfg", &r, sizeof(r));
}

bool nine_cfg_load(nine_store_t *store, nine_cfg_t *cfg)
{
    return nine_cfg_load_result(store, cfg) == NINE_STORE_OK;
}

bool nine_cfg_save(nine_store_t *store, const nine_cfg_t *cfg)
{
    return nine_cfg_save_result(store, cfg) == NINE_STORE_OK;
}

void nine_unlock_clear(nine_unlock_blob_t *out)
{
    if (!out) return;
    memset(out, 0, sizeof(*out));
    out->magic = UNLOCK_MAGIC;
    out->version = UNLOCK_VERSION;
}

nine_store_result_t nine_unlock_load_result(nine_store_t *store, nine_unlock_blob_t *out)
{
    if (!out) return NINE_STORE_INVALID_ARG;
    nine_unlock_clear(out);
    nine_unlock_blob_t r;
    size_t len = 0;
    nine_store_result_t res =
        nine_store_get_result(store, "unlock", &r, sizeof(r), &len);
    if (res != NINE_STORE_OK) return res;
    if (len != sizeof(r)) return NINE_STORE_LENGTH_ERROR;
    if (r.magic != UNLOCK_MAGIC || r.version != UNLOCK_VERSION) return NINE_STORE_CORRUPT;
    if (r.crc != crc_with_zero(&r, sizeof(r), offsetof(nine_unlock_blob_t, crc),
                               sizeof(r.crc)))
        return NINE_STORE_CORRUPT;
    if (r.endings & ~0x7u) return NINE_STORE_CORRUPT;
    if (r.bg > 7) return NINE_STORE_CORRUPT;
    if (r.chapters & ~0x7FFFFFu) return NINE_STORE_CORRUPT;
    *out = r;
    return NINE_STORE_OK;
}

nine_store_result_t nine_unlock_save_result(nine_store_t *store, const nine_unlock_blob_t *in)
{
    if (!store || !in) return NINE_STORE_INVALID_ARG;
    nine_unlock_blob_t r = *in;
    r.magic = UNLOCK_MAGIC;
    r.version = UNLOCK_VERSION;
    r.endings &= 0x7u;
    r.bg = r.bg > 7 ? 0 : r.bg;
    r.chapters &= 0x7FFFFFu;
    r.crc = crc_with_zero(&r, sizeof(r), offsetof(nine_unlock_blob_t, crc), sizeof(r.crc));
    return nine_store_put_result(store, "unlock", &r, sizeof(r));
}

bool nine_unlock_load(nine_store_t *store, nine_unlock_blob_t *out)
{
    return nine_unlock_load_result(store, out) == NINE_STORE_OK;
}

bool nine_unlock_save(nine_store_t *store, const nine_unlock_blob_t *in)
{
    return nine_unlock_save_result(store, in) == NINE_STORE_OK;
}

#ifdef NINE_STORE_HOST
void nine_store_test_clear(void)
{
    s_open = false;
    s_fail_writes = 0;
    memset(&s_nvs, 0, sizeof(s_nvs));
}

void nine_store_test_fail_writes(int fail)
{
    s_fail_writes = fail < 0 ? 0 : fail;
}
#endif
