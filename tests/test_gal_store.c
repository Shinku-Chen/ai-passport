// tests/test_gal_store.c —— 真机挂载路径：真实 gal_store.c + esp_partition 适配层。
//
// 分区是整块映射（尾部 0xFF），内容包只占前 total 字节。这组测试证明：
//   * 真实包 + 尾部 FF 能挂载，且交给 loader 的是声明长度而不是整个分区；
//   * 短头、越界 total、坏标识/目录/CRC、mmap 失败都被拒绝，且不漏 unmap；
//   * 失败后不会留下映射（munmap 计数与 live 状态一致）。
#include "gal_pack.h"
#include "esp_partition.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define PART_SIZE 0x676000u

static int failures;

#define CHECK(c, m)                                                                  \
    do {                                                                             \
        if (!(c)) {                                                                  \
            printf("FAIL: %s (%d)\n", m, __LINE__);                                   \
            failures++;                                                              \
        }                                                                            \
    } while (0)

static uint8_t *s_img;
static uint8_t *s_pristine;   // 每例都从原始包重拷，避免上一例的坏字节污染下一例
static uint32_t s_pack_len;

static void reset_img(void)
{
    memcpy(s_img, s_pristine, s_pack_len);
    memset(s_img + s_pack_len, 0xFF, PART_SIZE - s_pack_len);
}

static void use_img(bool fail_mmap)
{
    stub_part_set(s_img, PART_SIZE, fail_mmap);
    stub_part_reset_counters();
}

static bool mount_once(gal_pack_t *pk, char *err)
{
    memset(pk, 0, sizeof(*pk));
    const bool ok = gal_pack_mount(pk, err, GAL_PACK_ERR_MSG);
    return ok;
}

// 在目录里找节，返回节内偏移；找不到返回 0。
static uint32_t section_off(const char *tag)
{
    const uint8_t count = s_img[8];
    for (uint8_t i = 0; i < count; i++) {
        const uint8_t *e = s_img + 32 + i * 16;
        if (memcmp(e, tag, 4) == 0) return e[4] | (e[5] << 8) | (e[6] << 16) | ((uint32_t)e[7] << 24);
    }
    return 0;
}

static void expect_reject(const char *what, const char *reason)
{
    gal_pack_t pk;
    char err[GAL_PACK_ERR_MSG] = {0};
    const bool ok = mount_once(&pk, err);
    CHECK(!ok, what);
    CHECK(err[0] != 0, "rejection carries a reason");
    if (reason) {
        if (!strstr(err, reason)) {
            printf("reason mismatch: got '%s', want '%s'\n", err, reason);
            failures++;
        }
    }
    CHECK(!stub_part_live(), "no mapping left after a rejected mount");
    CHECK(stub_part_munmap_calls() == 1, "rejected mount unmaps exactly once");
    gal_pack_unmount(&pk);   // 清理（成功或失败都安全），避免影响下一例
}

int main(int argc, char **argv)
{
    const char *path = argc > 1 ? argv[1] : "build-pack/mahoyo.pack";
    FILE *f = fopen(path, "rb");
    if (!f) {
        printf("skip: %s not found\n", path);
        return 0;
    }
    fseek(f, 0, SEEK_END);
    const long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (n <= 0 || (uint32_t)n >= PART_SIZE) {
        printf("bad pack size\n");
        fclose(f);
        return 2;
    }
    s_pack_len = (uint32_t)n;
    s_img = malloc(PART_SIZE);
    s_pristine = malloc(PART_SIZE);
    if (fread(s_img, 1, s_pack_len, f) != s_pack_len) {
        printf("short read\n");
        fclose(f);
        return 2;
    }
    fclose(f);
    memcpy(s_pristine, s_img, s_pack_len);

    // ---- 1. 真实包 + 尾部 FF：必须按声明长度挂载 ----
    reset_img();
    use_img(false);
    gal_pack_t pk;
    char err[GAL_PACK_ERR_MSG] = {0};
    CHECK(mount_once(&pk, err), "real pack mounts from a full-partition mapping");
    if (failures == 0) {
        printf("mounted: pack %u B, declared %u B, partition %u B\n",
               (unsigned)s_pack_len, (unsigned)gal_pack_mapped_len(), PART_SIZE);
        CHECK(gal_pack_mapped_len() == (uint32_t)s_pack_len, "mapped length is the declared pack length");
        CHECK(pk.size == s_pack_len, "loader saw exactly the declared length, not the partition");
        CHECK(pk.t.node_count == 244, "node table loaded");
        CHECK(pk.t.frame_count == 23093, "frame table loaded");
        CHECK(stub_part_mmap_calls() == 1, "one mmap");
        CHECK(stub_part_live(), "mapping alive while mounted");
    }
    gal_pack_unmount(&pk);
    CHECK(!stub_part_live(), "unmount releases the mapping");
    CHECK(stub_part_munmap_calls() == 1, "unmount munmaps once");

    // ---- 2. 头短于最小长度 ----
    reset_img();
    use_img(false);
    const uint8_t saved0 = s_img[0];
    (void)saved0;
    // 用一个只有 16 字节的小分区：仍能 mmap，但头不够。
    use_img(false);
    stub_part_set(s_img, 16, false);
    stub_part_reset_counters();
    {
        gal_pack_t p2;
        char e2[GAL_PACK_ERR_MSG] = {0};
        CHECK(!gal_pack_mount(&p2, e2, sizeof(e2)), "short partition rejected");
        CHECK(stub_part_munmap_calls() == 1, "short partition unmapped");
        CHECK(!stub_part_live(), "short partition leaves no mapping");
    }

    // ---- 3. total 越过映射长度 ----
    reset_img();
    use_img(false);
    s_img[12] = 0xFF;
    s_img[13] = 0xFF;
    s_img[14] = 0xFF;
    s_img[15] = 0x7F;   // total 远大于分区
    expect_reject("total beyond the mapping is rejected", "长度越界");

    // ---- 4. total 小于目录头 ----
    reset_img();
    use_img(false);
    s_img[12] = 0x08;
    s_img[13] = 0x00;
    s_img[14] = 0x00;
    s_img[15] = 0x00;
    expect_reject("total smaller than the directory header is rejected", "长度越界");

    // ---- 5. 坏标识 ----
    reset_img();
    use_img(false);
    s_img[0] = 'X';
    expect_reject("bad magic is rejected", "标识不符");

    // ---- 6. 目录项越过 total ----
    reset_img();
    use_img(false);
    // 第一节目录项：tag(4) off(4) len(4) crc(4)，从 32 字节头之后开始。
    s_img[32 + 8] = 0xFF;
    s_img[32 + 9] = 0xFF;
    s_img[32 + 10] = 0xFF;
    s_img[32 + 11] = 0x7F;
    expect_reject("directory entry beyond total is rejected", "目录项越界");

    // ---- 7. 真实包内坏 CRC：loader 仍严格拒绝 ----
    reset_img();
    use_img(false);
    const uint32_t node_off = section_off("NODE");
    const uint32_t audp_off = section_off("AUDP");
    CHECK(node_off != 0 && audp_off != 0, "metadata sections located");
    s_img[node_off + 6] ^= 0xFF;   // NODE 载荷里翻一个字节
    expect_reject("corrupt NODE CRC is rejected", "校验失败");

    reset_img();
    use_img(false);
    s_img[audp_off + 6] ^= 0xFF;   // AUDP 载荷里翻一个字节
    expect_reject("corrupt AUDP CRC is rejected", "音频数据校验失败");

    // The animation is optional only when the checked META explicitly declares it.
    reset_img(); use_img(false);
    const uint32_t moff = section_off("META");
    CHECK(moff != 0, "META located");
    s_img[moff + 12] = 0; s_img[moff + 13] = 0;
    for (uint8_t i = 0; i < s_img[8]; i++) {
        uint8_t *entry = s_img + 32 + 16*i;
        if (memcmp(entry, "META", 4) != 0) continue;
        const uint32_t n = entry[8] | (entry[9]<<8) | (entry[10]<<16) | ((uint32_t)entry[11]<<24);
        const uint32_t crc = gal_crc32(s_img + moff, n);
        for (int b = 0; b < 4; b++) entry[12+b] = (uint8_t)(crc >> (8*b));
    }
    expect_reject("undeclared missing animation is rejected", "OP 数据缺失");

    reset_img(); use_img(false);
    const uint32_t spcz = section_off("SPCZ");
    CHECK(spcz != 0,"compressed sprite table located");
    s_img[spcz + 8] ^= 1;
    expect_reject("corrupt compressed sprite table rejected","校验失败");

    // Shared JPEG pool: integrity and semantic bounds are separate rejection gates.
    reset_img(); use_img(false);
    const uint32_t joff = section_off("JPS1");
    CHECK(joff != 0, "shared JPEG pool located");
    s_img[joff + 8] ^= 1;
    expect_reject("corrupt JPEG pool CRC rejected", "JPEG pool integrity");
    reset_img(); use_img(false);
    s_img[joff + 8] = s_img[joff + 9] = s_img[joff + 10] = 255;
    for (uint8_t i = 0; i < s_img[8]; i++) {
        uint8_t *entry = s_img + 32 + 16*i;
        if (memcmp(entry, "JPS1", 4)) continue;
        const uint32_t n = entry[8] | (entry[9]<<8) | (entry[10]<<16) | ((uint32_t)entry[11]<<24);
        const uint32_t crc = gal_crc32(s_img + joff, n);
        for (int b = 0; b < 4; b++) entry[12+b] = (uint8_t)(crc >> (8*b));
    }
    expect_reject("corrected-CRC JPEG pool bounds rejected", "JPEG pool entry out of bounds");

    // ---- 8. mmap 失败 ----
    reset_img();
    use_img(true);
    {
        gal_pack_t p3;
        char e3[GAL_PACK_ERR_MSG] = {0};
        CHECK(!gal_pack_mount(&p3, e3, sizeof(e3)), "mmap failure rejected");
        CHECK(stub_part_mmap_calls() == 1, "mmap attempted once");
        CHECK(stub_part_munmap_calls() == 0, "nothing to unmap after mmap failure");
        CHECK(!stub_part_live(), "no mapping after mmap failure");
    }

    free(s_img);
    free(s_pristine);
    printf(failures ? "test_gal_store: %d failure(s)\n" : "test_gal_store: PASS\n", failures);
    return failures ? 1 : 0;
}
