// main/gal/gal_store.c —— 把内容包从 flash 的 assets 分区映射进来。
//
// 分区是整块映射（尾部用 0xFF 填满），而内容包只占前 total 字节。这里先做
// 有界头/目录校验得到声明长度，再把**切好的实际包长度**交给严格 loader：
// 不硬编码包长，也不放宽 total == size 这条检查。
#include "gal_pack.h"

#include "esp_log.h"

#include <stdio.h>
#include "esp_partition.h"

#include <string.h>

static const char *TAG = "galpack";
static const void *s_mapped;
static esp_partition_mmap_handle_t s_handle;
static uint32_t s_pack_len;

bool gal_pack_mount(gal_pack_t *pk, char *err, size_t err_cap)
{
    if (err && err_cap) err[0] = 0;
    const esp_partition_t *part = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, 0x40,
                                                           "assets");
    if (!part) {
        snprintf(err, err_cap, "内容包分区缺失");
        return false;
    }
    if (s_mapped) {
        esp_partition_munmap(s_handle);
        s_mapped = NULL;
        s_pack_len = 0;
    }
    esp_err_t e = esp_partition_mmap(part, 0, part->size, ESP_PARTITION_MMAP_DATA, &s_mapped,
                                     &s_handle);
    if (e != ESP_OK || !s_mapped) {
        snprintf(err, err_cap, "内容包映射失败");
        return false;
    }
    uint32_t total = 0;
    if (!gal_pack_probe((const uint8_t *)s_mapped, part->size, &total, err, err_cap)) {
        ESP_LOGE(TAG, "pack rejected: %s", err);
        esp_partition_munmap(s_handle);
        s_mapped = NULL;
        return false;
    }
    // loader 仍要求 size == total；这里传的是按头校验出来的实际包长。
    if (!gal_pack_load(pk, (const uint8_t *)s_mapped, total, err, err_cap)) {
        ESP_LOGE(TAG, "pack rejected: %s", err);
        esp_partition_munmap(s_handle);
        s_mapped = NULL;
        return false;
    }
    s_pack_len = total;
    ESP_LOGI(TAG, "pack ok: %u B of %u B mapped, %u nodes, %u frames, media %u B",
             (unsigned)total, (unsigned)part->size, (unsigned)pk->t.node_count,
             (unsigned)pk->t.frame_count, (unsigned)pk->media_bytes);
    return true;
}

void gal_pack_unmount(gal_pack_t *pk)
{
    gal_pack_release(pk);
    if (s_mapped) {
        esp_partition_munmap(s_handle);
        s_mapped = NULL;
        s_pack_len = 0;
    }
}

uint32_t gal_pack_mapped_len(void) { return s_pack_len; }
