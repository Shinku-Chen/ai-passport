#pragma once
#include "esp_err.h"
#include <stddef.h>
typedef int nvs_handle_t;
#define NVS_READWRITE 1
#define NVS_READONLY 0
esp_err_t nvs_open(const char *, int, nvs_handle_t *);
esp_err_t nvs_get_blob(nvs_handle_t, const char *, void *, size_t *);
esp_err_t nvs_set_blob(nvs_handle_t, const char *, const void *, size_t);
esp_err_t nvs_erase_key(nvs_handle_t, const char *);
esp_err_t nvs_commit(nvs_handle_t);
void nvs_close(nvs_handle_t);
extern unsigned aoi_test_nvs_writes;
extern int aoi_test_nvs_fail;
extern int aoi_test_nvs_fail_stage;
#define AOI_TEST_NVS_FAIL_SET 1
#define AOI_TEST_NVS_FAIL_COMMIT 2
#define AOI_TEST_NVS_FAIL_QUERY 3
#define AOI_TEST_NVS_FAIL_DATA 4
#define AOI_TEST_NVS_FAIL_COMPARE 5
#define AOI_TEST_NVS_FAIL_LENGTH 6
