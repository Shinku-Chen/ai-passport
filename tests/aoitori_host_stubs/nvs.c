#include "nvs.h"
#include "nvs_flash.h"
#include <string.h>
#include <stdio.h>
static struct { char key[24]; unsigned char data[512]; size_t size; } entries[16];
unsigned aoi_test_nvs_writes;
int aoi_test_nvs_fail;
int aoi_test_nvs_fail_stage;
esp_err_t nvs_flash_init(void) { return ESP_OK; }
esp_err_t nvs_flash_erase(void) { memset(entries, 0, sizeof(entries)); return ESP_OK; }
esp_err_t nvs_open(const char *ns, int mode, nvs_handle_t *h)
{ (void)ns; (void)mode; *h = 1; return ESP_OK; }
void nvs_close(nvs_handle_t h) { (void)h; }
esp_err_t nvs_commit(nvs_handle_t h) { (void)h; return (aoi_test_nvs_fail || aoi_test_nvs_fail_stage == AOI_TEST_NVS_FAIL_COMMIT) ? ESP_FAIL : ESP_OK; }
esp_err_t nvs_get_blob(nvs_handle_t h, const char *key, void *data, size_t *size)
{
    (void)h;
    for (unsigned i = 0; i < 16; ++i) if (!strcmp(entries[i].key, key)) {
        if (!data && aoi_test_nvs_fail_stage == AOI_TEST_NVS_FAIL_QUERY) return ESP_FAIL;
        if (aoi_test_nvs_fail_stage == AOI_TEST_NVS_FAIL_LENGTH) {
            *size = entries[i].size + 1;
            return ESP_OK;
        }
        if (data && *size < entries[i].size) return ESP_FAIL;
        if (data) {
            memcpy(data, entries[i].data, entries[i].size);
            if (aoi_test_nvs_fail_stage == AOI_TEST_NVS_FAIL_DATA) return ESP_FAIL;
            if (aoi_test_nvs_fail_stage == AOI_TEST_NVS_FAIL_COMPARE) ((unsigned char *)data)[0] ^= 0xFF;
        }
        *size = entries[i].size;
        return ESP_OK;
    }
    return ESP_ERR_NVS_NOT_FOUND;
}
esp_err_t nvs_set_blob(nvs_handle_t h, const char *key, const void *data, size_t size)
{
    (void)h;
    if (aoi_test_nvs_fail || aoi_test_nvs_fail_stage == AOI_TEST_NVS_FAIL_SET || size > sizeof(entries[0].data)) return ESP_FAIL;
    for (unsigned i = 0; i < 16; ++i) if (!entries[i].key[0] || !strcmp(entries[i].key, key)) {
        snprintf(entries[i].key, sizeof(entries[i].key), "%s", key);
        memcpy(entries[i].data, data, size); entries[i].size = size;
        ++aoi_test_nvs_writes; return ESP_OK;
    }
    return ESP_FAIL;
}
esp_err_t nvs_erase_key(nvs_handle_t h, const char *key)
{
    (void)h;
    for (unsigned i = 0; i < 16; ++i) if (!strcmp(entries[i].key, key)) {
        memset(&entries[i], 0, sizeof(entries[i])); ++aoi_test_nvs_writes; return ESP_OK;
    }
    return ESP_ERR_NVS_NOT_FOUND;
}
