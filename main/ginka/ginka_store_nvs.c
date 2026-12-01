#include "ginka_store_nvs.h"

#include "esp_err.h"
#include "esp_log.h"

#include <string.h>

static const char *TAG = "ginka_nvs";

static bool nvs_read(void *ctx, const char *key, uint8_t *buf, size_t cap, size_t *len)
{
    ginka_nvs_ctx_t *nvs = ctx;
    if (!nvs || !nvs->opened || !key || !buf || !len) return false;
    size_t needed = 0;
    esp_err_t err = nvs_get_blob(nvs->handle, key, NULL, &needed);
    if (err == ESP_ERR_NVS_NOT_FOUND) {
        *len = 0;
        return true;
    }
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "read %s: %s", key, esp_err_to_name(err));
        return false;
    }
    if (needed > cap) return false;
    err = nvs_get_blob(nvs->handle, key, buf, &needed);
    if (err != ESP_OK) return false;
    *len = needed;
    return true;
}

static bool nvs_write(void *ctx, const char *key, const uint8_t *buf, size_t len)
{
    ginka_nvs_ctx_t *nvs = ctx;
    if (!nvs || !nvs->opened || !key || !buf) return false;
    esp_err_t err = nvs_set_blob(nvs->handle, key, buf, len);
    if (err == ESP_OK) err = nvs_commit(nvs->handle);
    if (err != ESP_OK) ESP_LOGW(TAG, "write %s: %s", key, esp_err_to_name(err));
    return err == ESP_OK;
}

static bool nvs_erase(void *ctx, const char *key)
{
    ginka_nvs_ctx_t *nvs = ctx;
    if (!nvs || !nvs->opened || !key) return false;
    esp_err_t err = nvs_erase_key(nvs->handle, key);
    if (err == ESP_ERR_NVS_NOT_FOUND) return true;
    if (err == ESP_OK) err = nvs_commit(nvs->handle);
    return err == ESP_OK;
}

bool ginka_nvs_store_init(ginka_store_t *store, ginka_nvs_ctx_t *ctx)
{
    if (!store || !ctx) return false;
    memset(ctx, 0, sizeof(*ctx));
    esp_err_t err = nvs_open("ginka", NVS_READWRITE, &ctx->handle);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "nvs_open: %s", esp_err_to_name(err));
        return false;
    }
    ctx->opened = true;
    ginka_store_init(store, ctx, nvs_read, nvs_write, nvs_erase);
    return true;
}

void ginka_nvs_store_deinit(ginka_nvs_ctx_t *ctx)
{
    if (ctx && ctx->opened) {
        nvs_close(ctx->handle);
        ctx->opened = false;
    }
}
