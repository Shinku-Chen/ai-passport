// main/aoitori/aoitori_store.c —— 带版本/CRC 的 NVS 持久化。
#include "aoitori_store.h"

#include "aoitori_pack.h"

#include "nvs.h"
#include "nvs_flash.h"

#include <stdio.h>
#include <string.h>

#define NS "aoitori"
#define BLOB_MAGIC 0x414F4954u  // "AOIT"
#define BLOB_VERSION 3u
#define BLOB_MAX 192u
_Static_assert(sizeof(aoi_save_t) <= BLOB_MAX, "save blob exceeds NVS record cap");

typedef struct __attribute__((packed)) {
    uint32_t magic;
    uint16_t version;
    uint16_t kind;
    uint32_t len;
    uint32_t crc;
} blob_hdr_t;

static nvs_handle_t s_nvs;
static bool s_open;

static bool open_ns(void)
{
    if (s_open) return true;
    if (nvs_open(NS, NVS_READWRITE, &s_nvs) != ESP_OK) return false;
    s_open = true;
    return true;
}

void aoi_store_defaults(aoi_settings_t *s)
{
    if (!s) return;
    memset(s, 0, sizeof(*s));
    s->font_size = 16;
    s->text_speed = 24;
    s->auto_speed = 1;
    s->bgm = 1;
    s->title_bg = 0;
}

bool aoi_store_init(void)
{
    esp_err_t err = nvs_flash_init();
    // An NVS fault is not permission to erase every game's namespace.
    return err == ESP_OK && open_ns();
}

void aoi_store_shutdown(void)
{
    if (s_open) {
        nvs_close(s_nvs);
        s_open = false;
    }
}

static bool read_blob(const char *key, uint16_t kind, void *out, size_t cap, size_t *out_len)
{
    if (!open_ns() || !key || !out || !cap) return false;
    size_t len = 0;
    if (nvs_get_blob(s_nvs, key, NULL, &len) != ESP_OK || len < sizeof(blob_hdr_t) ||
        len > cap + sizeof(blob_hdr_t)) return false;
    uint8_t tmp[sizeof(blob_hdr_t) + BLOB_MAX];
    if (len > sizeof(tmp)) return false;
    if (nvs_get_blob(s_nvs, key, tmp, &len) != ESP_OK) return false;
    blob_hdr_t h;
    memcpy(&h, tmp, sizeof(h));
    if (h.magic != BLOB_MAGIC || h.version != BLOB_VERSION || h.kind != kind ||
        h.len != len - sizeof(h) || h.len != cap ||
        aoi_crc32(tmp + sizeof(h), h.len) != h.crc) return false;
    memcpy(out, tmp + sizeof(h), h.len);
    if (out_len) *out_len = h.len;
    return true;
}

static aoi_store_status_t write_blob_status(const char *key, uint16_t kind,
                                             const void *data, size_t len)
{
    if (!open_ns()) return AOI_STORE_ERR_OPEN;
    if (!key || (!data && len) || len > BLOB_MAX) return AOI_STORE_ERR_INVALID;
    uint8_t tmp[sizeof(blob_hdr_t) + BLOB_MAX];
    blob_hdr_t h = {
        .magic = BLOB_MAGIC, .version = BLOB_VERSION, .kind = kind,
        .len = (uint32_t)len, .crc = aoi_crc32((const uint8_t *)data, len),
    };
    memcpy(tmp, &h, sizeof(h));
    if (len) memcpy(tmp + sizeof(h), data, len);
    if (nvs_set_blob(s_nvs, key, tmp, sizeof(h) + len) != ESP_OK)
        return AOI_STORE_ERR_SET;
    if (nvs_commit(s_nvs) != ESP_OK)
        return AOI_STORE_ERR_COMMIT;
    const size_t expected = sizeof(h) + len;
    size_t check_len = 0;
    if (nvs_get_blob(s_nvs, key, NULL, &check_len) != ESP_OK)
        return AOI_STORE_ERR_READBACK_QUERY;
    if (check_len != expected) return AOI_STORE_ERR_READBACK_LENGTH;
    uint8_t check[sizeof(blob_hdr_t) + BLOB_MAX];
    check_len = sizeof(check);
    if (nvs_get_blob(s_nvs, key, check, &check_len) != ESP_OK)
        return AOI_STORE_ERR_READBACK_DATA;
    if (check_len != expected) return AOI_STORE_ERR_READBACK_LENGTH;
    if (memcmp(check, tmp, check_len) != 0) return AOI_STORE_ERR_READBACK_COMPARE;
    return AOI_STORE_OK;
}

static bool write_blob(const char *key, uint16_t kind, const void *data, size_t len)
{
    return write_blob_status(key, kind, data, len) == AOI_STORE_OK;
}

const char *aoi_store_status_text(aoi_store_status_t status)
{
    switch (status) {
    case AOI_STORE_OK: return "ok";
    case AOI_STORE_ERR_INVALID: return "invalid";
    case AOI_STORE_ERR_OPEN: return "open failed";
    case AOI_STORE_ERR_SET: return "set failed";
    case AOI_STORE_ERR_COMMIT: return "commit result unknown";
    case AOI_STORE_ERR_READBACK_QUERY: return "committed; readback query failed";
    case AOI_STORE_ERR_READBACK_LENGTH: return "committed; readback length failed";
    case AOI_STORE_ERR_READBACK_DATA: return "committed; readback read failed";
    case AOI_STORE_ERR_READBACK_COMPARE: return "committed; readback compare failed";
    default: return "unknown";
    }
}

bool aoi_store_load_settings(aoi_settings_t *out)
{
    aoi_settings_t tmp;
    if (!out || !read_blob("settings", 1, &tmp, sizeof(tmp), NULL)) return false;
    if ((tmp.font_size != 16 && tmp.font_size != 20) || tmp.auto_speed > 2 ||
        tmp.text_speed > 80 || tmp.title_bg > 3) return false;
    *out = tmp;
    return true;
}

bool aoi_store_save_settings(const aoi_settings_t *in)
{
    return in && write_blob("settings", 1, in, sizeof(*in));
}

bool aoi_store_load_unlock(uint16_t *out)
{
    uint16_t tmp;
    if (!out || !read_blob("unlock", 2, &tmp, sizeof(tmp), NULL)) return false;
    *out = (uint16_t)(tmp & 0x001Fu);
    return true;
}

bool aoi_store_save_unlock(uint16_t bits)
{
    bits &= 0x001Fu;
    return write_blob("unlock", 2, &bits, sizeof(bits));
}

bool aoi_store_load_progress(aoi_save_t *out)
{
    aoi_save_t tmp;
    if (!out || !read_blob("progress", 3, &tmp, sizeof(tmp), NULL)) return false;
    *out = tmp;
    return true;
}

aoi_store_status_t aoi_store_save_progress_status(const aoi_save_t *in)
{
    if (!in) return AOI_STORE_ERR_INVALID;
    return write_blob_status("progress", 3, in, sizeof(*in));
}

bool aoi_store_save_progress(const aoi_save_t *in)
{
    return aoi_store_save_progress_status(in) == AOI_STORE_OK;
}

bool aoi_store_clear_progress(void)
{
    if (!open_ns()) return false;
    if (nvs_erase_key(s_nvs, "progress") != ESP_OK &&
        nvs_erase_key(s_nvs, "progress") != ESP_ERR_NVS_NOT_FOUND) return false;
    return nvs_commit(s_nvs) == ESP_OK;
}

static void slot_key(char *buf, size_t cap, uint8_t slot)
{
    snprintf(buf, cap, "save%u", (unsigned)slot);
}

bool aoi_store_load_slot(uint8_t slot, aoi_save_t *out)
{
    if (slot >= 3 || !out) return false;
    char key[8];
    slot_key(key, sizeof(key), slot);
    return read_blob(key, 4, out, sizeof(*out), NULL);
}

aoi_store_status_t aoi_store_save_slot_status(uint8_t slot, const aoi_save_t *in)
{
    if (slot >= 3 || !in) return AOI_STORE_ERR_INVALID;
    char key[8];
    slot_key(key, sizeof(key), slot);
    return write_blob_status(key, 4, in, sizeof(*in));
}

bool aoi_store_save_slot(uint8_t slot, const aoi_save_t *in)
{
    return aoi_store_save_slot_status(slot, in) == AOI_STORE_OK;
}

bool aoi_store_clear_slot(uint8_t slot)
{
    if (slot >= 3 || !open_ns()) return false;
    char key[8];
    slot_key(key, sizeof(key), slot);
    if (nvs_erase_key(s_nvs, key) != ESP_OK &&
        nvs_erase_key(s_nvs, key) != ESP_ERR_NVS_NOT_FOUND) return false;
    return nvs_commit(s_nvs) == ESP_OK;
}
