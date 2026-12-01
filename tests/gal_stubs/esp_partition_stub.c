// 宿主 esp_partition 适配层：把测试缓冲区当作整块 assets 分区映射出去。
#include "esp_partition.h"

#include <stdio.h>
#include <string.h>

static esp_partition_t s_part;
static const uint8_t *s_data;
static uint32_t s_size;
static bool s_fail_mmap;
static int s_mmap_calls;
static int s_munmap_calls;
static bool s_live;
static struct esp_partition_mmap_handle s_handle_ids[8];
static int s_handle_next;

void stub_part_set(const uint8_t *data, uint32_t size, bool fail_mmap)
{
    s_data = data;
    s_size = size;
    s_fail_mmap = fail_mmap;
}

void stub_part_reset_counters(void)
{
    s_mmap_calls = 0;
    s_munmap_calls = 0;
    s_live = false;
    s_handle_next = 0;
}

int stub_part_mmap_calls(void) { return s_mmap_calls; }
int stub_part_munmap_calls(void) { return s_munmap_calls; }
int stub_part_live(void) { return s_live ? 1 : 0; }

const esp_partition_t *esp_partition_find_first(uint8_t type, uint8_t subtype,
                                                const char *label)
{
    (void)type;
    (void)subtype;
    if (!s_data || strcmp(label, "assets") != 0) return NULL;
    s_part.address = 0x610000;
    s_part.size = s_size;
    s_part.type = ESP_PARTITION_TYPE_DATA;
    s_part.subtype = 0x40;
    snprintf(s_part.label, sizeof(s_part.label), "%s", label);
    return &s_part;
}

esp_err_t esp_partition_mmap(const esp_partition_t *part, uint32_t offset, uint32_t size,
                             int flags, const void **out, esp_partition_mmap_handle_t *handle)
{
    (void)flags;
    s_mmap_calls++;
    if (s_fail_mmap || !s_data || !part || offset + size > part->size) {
        return ESP_FAIL;
    }
    s_live = true;
    *out = s_data + offset;
    *handle = &s_handle_ids[s_handle_next++ % 8];
    return ESP_OK;
}

void esp_partition_munmap(esp_partition_mmap_handle_t handle)
{
    (void)handle;
    s_munmap_calls++;
    if (!s_live) {
        // 双重 unmap 在真机会 abort；宿主这里记为额外调用让测试发现。
        s_munmap_calls += 100;
        return;
    }
    s_live = false;
}
