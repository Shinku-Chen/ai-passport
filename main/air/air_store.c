// main/air/air_store.c -- Kanon shared NVS: settings + progress + 30 manual slots + auto slot.
#include "air_store.h"
#include "esp_crc.h"
#include "nvs.h"
#include "esp_log.h"
#include <stdio.h>
#include <string.h>
static const char *TAG = "air_store";
#define AIR_SAVE_MAGIC 0x4B4E5356u      // KNSV
#define AIR_PROGRESS_MAGIC 0x4B4E5052u  // KNPR
#define AIR_SAVE_VERSION 1u
#define AIR_PROGRESS_VERSION 1u
#define STORE_NAMESPACE "kanon"
static nvs_handle_t s_nvs;
static bool s_open;
const char *air_store_pkg_prefix(void) { return "k"; }
static const char *slot_key(int slot)
{
    static char keys[AIR_SLOT_COUNT][8];
    if (slot < 0 || slot >= AIR_SLOT_COUNT) return NULL;
    snprintf(keys[slot], sizeof(keys[slot]), "k%02d", slot);
    return keys[slot];
}
static const char *auto_key(void) { return "k_auto"; }
bool air_store_init(air_store_t *store)
{
    if (!store) return false;
    memset(store, 0, sizeof(*store));
    air_store_default_settings(&store->settings);
    air_store_default_progress(&store->progress);
    const esp_err_t err = nvs_open(STORE_NAMESPACE, NVS_READWRITE, &s_nvs);
    s_open = err == ESP_OK;
    store->available = s_open;
    if (!s_open) { ESP_LOGW(TAG, "NVS unavailable: %s", esp_err_to_name(err)); return false; }
    size_t len = sizeof(store->settings);
    if (nvs_get_blob(s_nvs, "cfg", &store->settings, &len) != ESP_OK || len != sizeof(store->settings)) {
        air_store_default_settings(&store->settings);
    }
    len = sizeof(store->progress);
    if (nvs_get_blob(s_nvs, "prog", &store->progress, &len) != ESP_OK ||
        len != sizeof(store->progress) || store->progress.magic != AIR_PROGRESS_MAGIC ||
        store->progress.version != AIR_PROGRESS_VERSION ||
        store->progress.crc != esp_crc32_le(0, (const uint8_t *)&store->progress, offsetof(air_progress_t, crc))) {
        ESP_LOGW(TAG, "progress invalid/corrupt, resetting defaults");
        air_store_default_progress(&store->progress);
    }
    return true;
}
void air_store_default_settings(air_settings_t *s)
{
    if (!s) return;
    memset(s,0,sizeof(*s)); s->text_speed=1; s->auto_speed=1; s->volume=70; s->panel_opacity=2; s->large_font=0;
}
void air_store_default_progress(air_progress_t *p)
{
    if (!p) return;
    memset(p,0,sizeof(*p)); p->magic=AIR_PROGRESS_MAGIC; p->version=AIR_PROGRESS_VERSION;
    p->crc=esp_crc32_le(0,(const uint8_t*)p,offsetof(air_progress_t,crc));
}
bool air_store_save_settings(air_store_t *store)
{
    if (!store || !s_open) return false;
    if (nvs_set_blob(s_nvs,"cfg",&store->settings,sizeof(store->settings))!=ESP_OK) return false;
    return nvs_commit(s_nvs)==ESP_OK;
}
bool air_store_save_progress(air_store_t *store)
{
    if (!store || !s_open) return false;
    store->progress.magic=AIR_PROGRESS_MAGIC; store->progress.version=AIR_PROGRESS_VERSION;
    store->progress.crc=esp_crc32_le(0,(const uint8_t*)&store->progress,offsetof(air_progress_t,crc));
    if (nvs_set_blob(s_nvs,"prog",&store->progress,sizeof(store->progress))!=ESP_OK) return false;
    return nvs_commit(s_nvs)==ESP_OK;
}
static uint32_t save_crc(const air_save_t *save)
{
    air_save_t tmp=*save; tmp.crc=0;
    return esp_crc32_le(0,(const uint8_t*)&tmp,sizeof(tmp));
}
static bool write_blob(const char *key, air_save_t *save)
{
    if (!s_open || !key || !save) return false;
    save->magic=AIR_SAVE_MAGIC; save->version=AIR_SAVE_VERSION; save->pkg=0; save->crc=save_crc(save);
    if (nvs_set_blob(s_nvs,key,save,sizeof(*save))!=ESP_OK) return false;
    return nvs_commit(s_nvs)==ESP_OK;
}
static bool read_blob(const char *key, air_save_t *save, bool *exists, bool *corrupt)
{
    if (exists) *exists=false;
    if (corrupt) *corrupt=false;
    if (!s_open || !key || !save) return false;
    size_t len=sizeof(*save);
    const esp_err_t err=nvs_get_blob(s_nvs,key,save,&len);
    if (err!=ESP_OK) { if (err!=ESP_ERR_NVS_NOT_FOUND && corrupt) *corrupt=true; return false; }
    if (exists) *exists=true;
    if (len!=sizeof(*save) || save->magic!=AIR_SAVE_MAGIC || save->version!=AIR_SAVE_VERSION ||
        save->pkg!=0 || save->crc!=save_crc(save)) {
        if (corrupt) *corrupt=true;
        memset(save,0,sizeof(*save));
        return false;
    }
    return true;
}
bool air_store_write_slot(air_store_t *store, int slot, const air_save_t *save)
{
    if (!store) return false;
    const char *key=slot_key(slot); if (!key || !save) return false;
    air_save_t copy=*save; bool ok=write_blob(key,&copy);
    if (ok) store->corrupt_mask &= ~(1u<<slot);
    return ok;
}
bool air_store_read_slot(air_store_t *store, int slot, air_save_t *save)
{
    const char *key=slot_key(slot); if (!key) return false;
    bool corrupt=false;
    bool ok=read_blob(key,save,NULL,&corrupt);
    if (store) {
        if (corrupt) store->corrupt_mask |= (1u<<slot); else store->corrupt_mask &= ~(1u<<slot);
    }
    return ok;
}
bool air_store_write_auto(air_store_t *store, const air_save_t *save)
{
    if (!store || !save) return false;
    air_save_t copy=*save; bool ok=write_blob(auto_key(),&copy);
    if (ok) store->corrupt_mask &= ~(1u<<30);
    return ok;
}
bool air_store_read_auto(air_store_t *store, air_save_t *save)
{
    bool corrupt=false;
    bool ok=read_blob(auto_key(),save,NULL,&corrupt);
    if (store) {
        if (corrupt) store->corrupt_mask |= (1u<<30); else store->corrupt_mask &= ~(1u<<30);
    }
    return ok;
}
bool air_store_slot_exists(air_store_t *store, int slot)
{
    air_save_t tmp; bool ex=false; bool corrupt=false;
    const char *key=slot_key(slot); if (!key) return false;
    (void)read_blob(key,&tmp,&ex,&corrupt);
    if (store) { if (corrupt) store->corrupt_mask |= (1u<<slot); else if (ex) store->corrupt_mask &= ~(1u<<slot); }
    return ex;
}
bool air_store_auto_exists(air_store_t *store)
{
    air_save_t tmp; bool ex=false; bool corrupt=false;
    (void)read_blob(auto_key(),&tmp,&ex,&corrupt);
    if (store) { if (corrupt) store->corrupt_mask |= (1u<<30); else if (ex) store->corrupt_mask &= ~(1u<<30); }
    return ex;
}
void air_store_clear_slot(air_store_t *store, int slot)
{
    const char *key=slot_key(slot);
    if (s_open && key) { nvs_erase_key(s_nvs,key); nvs_commit(s_nvs); if (store) store->corrupt_mask &= ~(1u<<slot); }
}
