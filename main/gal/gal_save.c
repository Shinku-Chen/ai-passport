// main/gal/gal_save.c —— 30 槽存读档。
#include "gal_save.h"

#include "nvs.h"

#include <stdio.h>
#include <string.h>

#define NS "galsave"

static void key_of(int index, char *buf, size_t cap)
{
    snprintf(buf, cap, "slot%02d", index + 1);
}

void gal_save_load_all(gal_save_t *s)
{
    memset(s, 0, sizeof(*s));
    nvs_handle_t h;
    if (nvs_open(NS, NVS_READONLY, &h) != ESP_OK) {
        return;
    }
    for (int i = 0; i < GAL_SAVE_SLOTS; i++) {
        char key[12];
        key_of(i, key, sizeof(key));
        gal_save_slot_t slot;
        size_t len = sizeof(slot);
        if (nvs_get_blob(h, key, &slot, &len) != ESP_OK) {
            continue;
        }
        if (len != sizeof(slot) || slot.version != GAL_SAVE_VERSION ||
            slot.preview_len >= GAL_SAVE_PREVIEW || slot.pack_crc32 == 0) {
            continue;   // 坏记录：当作空槽，不污染 live
        }
        slot.preview[GAL_SAVE_PREVIEW - 1] = 0;
        s->slots[i] = slot;
        s->valid[i] = 1;
    }
    nvs_close(h);
}

bool gal_save_write(int index, const gal_save_slot_t *slot)
{
    if (index < 0 || index >= GAL_SAVE_SLOTS || !slot) {
        return false;
    }
    nvs_handle_t h;
    if (nvs_open(NS, NVS_READWRITE, &h) != ESP_OK) {
        return false;
    }
    gal_save_slot_t copy = *slot;
    copy.version = GAL_SAVE_VERSION;
    if (copy.preview_len >= GAL_SAVE_PREVIEW) {
        copy.preview_len = GAL_SAVE_PREVIEW - 1;
    }
    copy.preview[copy.preview_len] = 0;
    char key[12];
    key_of(index, key, sizeof(key));
    const esp_err_t err = nvs_set_blob(h, key, &copy, sizeof(copy));
    if (err == ESP_OK) {
        (void)nvs_commit(h);
    }
    nvs_close(h);
    return err == ESP_OK;
}

bool gal_save_erase(int index)
{
    if (index < 0 || index >= GAL_SAVE_SLOTS) {
        return false;
    }
    nvs_handle_t h;
    if (nvs_open(NS, NVS_READWRITE, &h) != ESP_OK) {
        return false;
    }
    char key[12];
    key_of(index, key, sizeof(key));
    const esp_err_t err = nvs_erase_key(h, key);
    if (err == ESP_OK) {
        (void)nvs_commit(h);
    }
    nvs_close(h);
    return err == ESP_OK;
}

bool gal_save_any(const gal_save_t *s)
{
    for (int i = 0; i < GAL_SAVE_SLOTS; i++) {
        if (s->valid[i]) return true;
    }
    return false;
}
