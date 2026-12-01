#pragma once
// 宿主测试用 esp_partition 适配层：只实现 gal_store.c 用到的三个入口。
#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

typedef struct {
    uint32_t address;
    uint32_t size;
    uint8_t type;
    uint8_t subtype;
    char label[17];
} esp_partition_t;

typedef struct esp_partition_mmap_handle {
    int id;
} *esp_partition_mmap_handle_t;

#define ESP_PARTITION_TYPE_DATA 1
#define ESP_PARTITION_MMAP_DATA 0

const esp_partition_t *esp_partition_find_first(uint8_t type, uint8_t subtype,
                                                const char *label);
esp_err_t esp_partition_mmap(const esp_partition_t *part, uint32_t offset, uint32_t size,
                             int flags, const void **out, esp_partition_mmap_handle_t *handle);
void esp_partition_munmap(esp_partition_mmap_handle_t handle);

// ---- 测试钩子 ----
void stub_part_set(const uint8_t *data, uint32_t size, bool fail_mmap);
void stub_part_reset_counters(void);
int stub_part_mmap_calls(void);
int stub_part_munmap_calls(void);
int stub_part_live(void);
