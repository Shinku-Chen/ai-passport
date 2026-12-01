// tests/yahbs/nvs_shim.c —— host NVS, with a hook to corrupt a stored byte.
#include "nvs.h"
#include <stdio.h>
#include <string.h>

typedef struct {
    char key[16];
    uint8_t data[256];
    size_t len;
    int used;
    int is_u8;
} entry_t;
static entry_t g_entries[16];

static entry_t *find(const char *key)
{
    for (int i = 0; i < 16; i++) {
        if (g_entries[i].used && strcmp(g_entries[i].key, key) == 0) return &g_entries[i];
    }
    return NULL;
}

esp_err_t nvs_open(const char *ns, int mode, nvs_handle_t *out)
{
    (void)ns; (void)mode;
    *out = 1;
    return ESP_OK;
}
void nvs_close(nvs_handle_t h) { (void)h; }

esp_err_t nvs_set_blob(nvs_handle_t h, const char *key, const void *data, size_t len)
{
    (void)h;
    if (len > 256) return ESP_FAIL;
    entry_t *e = find(key);
    if (!e) {
        for (int i = 0; i < 16; i++) if (!g_entries[i].used) { e = &g_entries[i]; break; }
    }
    if (!e) return ESP_FAIL;
    memset(e, 0, sizeof(*e));
    snprintf(e->key, sizeof(e->key), "%s", key);
    memcpy(e->data, data, len);
    e->len = len;
    e->used = 1;
    return ESP_OK;
}

esp_err_t nvs_get_blob(nvs_handle_t h, const char *key, void *out, size_t *len)
{
    (void)h;
    entry_t *e = find(key);
    if (!e || e->is_u8) return ESP_ERR_NVS_NOT_FOUND;
    if (*len < e->len) { *len = e->len; return ESP_FAIL; }
    memcpy(out, e->data, e->len);
    *len = e->len;
    return ESP_OK;
}

esp_err_t nvs_set_u8(nvs_handle_t h, const char *key, uint8_t v)
{
    return nvs_set_blob(h, key, &v, 1);
}
esp_err_t nvs_get_u8(nvs_handle_t h, const char *key, uint8_t *v)
{
    (void)h;
    entry_t *e = find(key);
    if (!e || e->len != 1) return ESP_ERR_NVS_NOT_FOUND;
    *v = e->data[0];
    return ESP_OK;
}
esp_err_t nvs_erase_key(nvs_handle_t h, const char *key)
{
    (void)h;
    entry_t *e = find(key);
    if (!e) return ESP_ERR_NVS_NOT_FOUND;
    memset(e, 0, sizeof(*e));
    return ESP_OK;
}
esp_err_t nvs_commit(nvs_handle_t h) { (void)h; return ESP_OK; }

// test hook: flip one byte of a stored blob (simulates bit rot)
void nvs_test_corrupt(const char *key, size_t off)
{
    entry_t *e = find(key);
    if (e && off < e->len) e->data[off] ^= 0xFF;
}
