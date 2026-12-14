// main/air/air_store.c —— NVS 持久化。失败只降级，不擦除现有存档。
#include "air_store.h"

#include "esp_crc.h"
#include "nvs.h"
#include "esp_log.h"

#include <string.h>

static const char *TAG = "air_store";
#define AIR_SAVE_MAGIC 0x41495253u
#define AIR_SAVE_VERSION 1u

#if MAITETSU_PART == 2
#define STORE_PREFIX "p2"
#else
#define STORE_PREFIX "p1"
#endif

static nvs_handle_t s_nvs;
static bool s_open;

static const char *slot_key(int slot)
{
    static const char *keys[AIR_SLOT_COUNT] = { STORE_PREFIX "s0", STORE_PREFIX "s1", STORE_PREFIX "s2" };
    return slot >= 0 && slot < AIR_SLOT_COUNT ? keys[slot] : NULL;
}

bool air_store_init(air_store_t *store)
{
    if (!store) return false;
    memset(store, 0, sizeof(*store));
    air_store_default_settings(&store->settings);
    const esp_err_t err = nvs_open("maitetsu", NVS_READWRITE, &s_nvs);
    s_open = err == ESP_OK;
    store->available = s_open;
    if (!s_open) {
        ESP_LOGW(TAG, "NVS 不可用: %s;本次运行不持久化", esp_err_to_name(err));
        return false;
    }
    size_t len = sizeof(store->settings);
    if (nvs_get_blob(s_nvs, "cfg", &store->settings, &len) != ESP_OK ||
        len != sizeof(store->settings)) {
        air_store_default_settings(&store->settings);
    }
    len = sizeof(store->progress);
    if (nvs_get_blob(s_nvs, "prog", &store->progress, &len) != ESP_OK ||
        len != sizeof(store->progress)) {
        memset(&store->progress, 0, sizeof(store->progress));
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
        save->version != AIR_SAVE_VERSION || save->crc != save_crc(save)) {
        memset(save, 0, sizeof(*save));
        return false;
    }
    return true;
}

bool air_store_write_slot(air_store_t *store, int slot, const air_save_t *save)
{
    (void)store;
    const char *key = slot_key(slot);
    if (!key) return false;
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
    air_save_t copy = *save;
    return write_blob(STORE_PREFIX "auto", &copy);
}

bool air_store_read_auto(air_store_t *store, air_save_t *save)
{
    (void)store;
    return read_blob(STORE_PREFIX "auto", save, NULL);
}

bool air_store_slot_exists(air_store_t *store, int slot)
{
    (void)store;
    if (!s_open) return false;
    const char *key = slot_key(slot);
    if (!key) return false;
    size_t len = 0;
    return nvs_get_blob(s_nvs, key, NULL, &len) == ESP_OK && len == sizeof(air_save_t);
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
