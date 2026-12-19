// main/air/air_store.c -- Shared Hamidashi progress/settings with per-package save slots.
#include "air_store.h"

#include "esp_crc.h"
#include "nvs.h"
#include "esp_log.h"

#include <string.h>

static const char *TAG = "air_store";
#define AIR_SAVE_MAGIC 0x484D5053u   // HMPS
#define AIR_PROGRESS_MAGIC 0x484D5052u // HMPR
#define AIR_SAVE_VERSION 1u
#define AIR_PROGRESS_VERSION 1u
#define STORE_NAMESPACE "hamidashi"

#ifndef HAMIDASHI_PKG
#define HAMIDASHI_PKG 0
#endif

static nvs_handle_t s_nvs;
static bool s_open;

const char *air_store_pkg_prefix(void)
{
#if HAMIDASHI_PKG == 1
    return "hiy";
#elif HAMIDASHI_PKG == 2
    return "kan";
#elif HAMIDASHI_PKG == 3
    return "asu";
#elif HAMIDASHI_PKG == 4
    return "shi";
#else
    return "c";
#endif
}

static const char *slot_key(int slot)
{
    static char keys[AIR_SLOT_COUNT][16];
    static bool made;
    if (!made) {
        for (int i = 0; i < AIR_SLOT_COUNT; ++i) {
            char suffix[8];
            suffix[0] = '_';
            suffix[1] = 's';
            suffix[2] = (char)('0' + i);
            suffix[3] = 0;
            size_t n = strlen(air_store_pkg_prefix());
            memcpy(keys[i], air_store_pkg_prefix(), n);
            memcpy(keys[i] + n, suffix, sizeof(suffix));
        }
        made = true;
    }
    return slot >= 0 && slot < AIR_SLOT_COUNT ? keys[slot] : NULL;
}

static const char *auto_key(void)
{
    static char key[16];
    static bool made;
    if (!made) {
        size_t n = strlen(air_store_pkg_prefix());
        memcpy(key, air_store_pkg_prefix(), n);
        memcpy(key + n, "_auto", 6);
        made = true;
    }
    return key;
}

bool air_store_init(air_store_t *store)
{
    if (!store) return false;
    memset(store, 0, sizeof(*store));
    air_store_default_settings(&store->settings);
    air_store_default_progress(&store->progress);
    const esp_err_t err = nvs_open(STORE_NAMESPACE, NVS_READWRITE, &s_nvs);
    s_open = err == ESP_OK;
    store->available = s_open;
    if (!s_open) {
        ESP_LOGW(TAG, "NVS unavailable: %s", esp_err_to_name(err));
        return false;
    }
    size_t len = sizeof(store->settings);
    if (nvs_get_blob(s_nvs, "cfg", &store->settings, &len) != ESP_OK ||
        len != sizeof(store->settings)) {
        air_store_default_settings(&store->settings);
    }
    len = sizeof(store->progress);
    if (nvs_get_blob(s_nvs, "prog", &store->progress, &len) != ESP_OK ||
        len != sizeof(store->progress) || store->progress.magic != AIR_PROGRESS_MAGIC ||
        store->progress.version != AIR_PROGRESS_VERSION) {
        air_store_default_progress(&store->progress);
    }
    return true;
}

void air_store_default_settings(air_settings_t *s)
{
    if (!s) return;
    s->text_speed = 1;
    s->auto_speed = 1;
    s->volume = 70;
    s->panel_opacity = 2;
    s->large_font = 0;
}

void air_store_default_progress(air_progress_t *p)
{
    if (!p) return;
    memset(p, 0, sizeof(*p));
    p->magic = AIR_PROGRESS_MAGIC;
    p->version = AIR_PROGRESS_VERSION;
}

bool air_store_save_settings(air_store_t *store)
{
    if (!store || !s_open) return false;
    const esp_err_t err = nvs_set_blob(s_nvs, "cfg", &store->settings, sizeof(store->settings));
    if (err != ESP_OK) return false;
    return nvs_commit(s_nvs) == ESP_OK;
}

bool air_store_save_progress(air_store_t *store)
{
    if (!store || !s_open) return false;
    store->progress.magic = AIR_PROGRESS_MAGIC;
    store->progress.version = AIR_PROGRESS_VERSION;
    const esp_err_t err = nvs_set_blob(s_nvs, "prog", &store->progress, sizeof(store->progress));
    if (err != ESP_OK) return false;
    return nvs_commit(s_nvs) == ESP_OK;
}

static uint32_t save_crc(const air_save_t *save)
{
    air_save_t tmp = *save;
    tmp.crc = 0;
    return esp_crc32_le(0, (const uint8_t *)&tmp, sizeof(tmp));
}

static bool write_blob(const char *key, air_save_t *save)
{
    if (!s_open || !key || !save) return false;
    save->magic = AIR_SAVE_MAGIC;
    save->version = AIR_SAVE_VERSION;
    save->pkg = HAMIDASHI_PKG;
    save->crc = save_crc(save);
    const esp_err_t err = nvs_set_blob(s_nvs, key, save, sizeof(*save));
    if (err != ESP_OK) return false;
    return nvs_commit(s_nvs) == ESP_OK;
}

static bool read_blob(const char *key, air_save_t *save, bool *exists)
{
    if (exists) *exists = false;
    if (!s_open || !key || !save) return false;
    size_t len = sizeof(*save);
    const esp_err_t err = nvs_get_blob(s_nvs, key, save, &len);
    if (err != ESP_OK) return false;
    if (exists) *exists = true;
    if (len != sizeof(*save) || save->magic != AIR_SAVE_MAGIC ||
        save->version != AIR_SAVE_VERSION || save->pkg != HAMIDASHI_PKG ||
        save->crc != save_crc(save)) {
        memset(save, 0, sizeof(*save));
        return false;
    }
    return true;
}

bool air_store_write_slot(air_store_t *store, int slot, const air_save_t *save)
{
    (void)store;
    const char *key = slot_key(slot);
    if (!key || !save) return false;
    air_save_t copy = *save;
    return write_blob(key, &copy);
}

bool air_store_read_slot(air_store_t *store, int slot, air_save_t *save)
{
    (void)store;
    return read_blob(slot_key(slot), save, NULL);
}

bool air_store_write_auto(air_store_t *store, const air_save_t *save)
{
    (void)store;
    if (!save) return false;
    air_save_t copy = *save;
    return write_blob(auto_key(), &copy);
}

bool air_store_read_auto(air_store_t *store, air_save_t *save)
{
    (void)store;
    return read_blob(auto_key(), save, NULL);
}

bool air_store_slot_exists(air_store_t *store, int slot)
{
    air_save_t tmp;
    return air_store_read_slot(store, slot, &tmp);
}

bool air_store_auto_exists(air_store_t *store)
{
    air_save_t tmp;
    return air_store_read_auto(store, &tmp);
}

void air_store_clear_slot(air_store_t *store, int slot)
{
    (void)store;
    const char *key = slot_key(slot);
    if (s_open && key) {
        nvs_erase_key(s_nvs, key);
        nvs_commit(s_nvs);
    }
}
