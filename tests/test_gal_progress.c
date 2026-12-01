// tests/test_gal_progress.c —— 自动进度 v3：CRC/包身份/边界/NVS 失败/旧 blob 迁移。
//
// 真实 gal_progress.c + gal_graph.c；NVS 只在边界注入读/写/commit/read-back 失败。
#include "gal_progress.h"
#include "nvs.h"

#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

// ---- 受控 NVS ----
static uint8_t g_blob[128];
static size_t g_len;
static int g_present;
static int g_fail_open, g_fail_set, g_fail_commit, g_fail_get, g_fail_readback;
static int g_readback_pending;
static int g_writes;

void nvs_test_reset(void)
{
    memset(g_blob, 0, sizeof(g_blob));
    g_len = 0;
    g_present = 0;
    g_fail_open = g_fail_set = g_fail_commit = g_fail_get = g_fail_readback = 0;
    g_readback_pending = 0;
    g_writes = 0;
}

esp_err_t nvs_open(const char *ns, int mode, nvs_handle_t *out)
{
    (void)ns;
    (void)mode;
    if (g_fail_open) return ESP_FAIL;
    *out = 1;
    return ESP_OK;
}

void nvs_close(nvs_handle_t h) { (void)h; }

esp_err_t nvs_get_blob(nvs_handle_t h, const char *key, void *out, size_t *length)
{
    (void)h;
    (void)key;
    if (g_fail_get || (g_readback_pending && g_fail_readback)) return ESP_FAIL;
    if (!g_present) return ESP_ERR_NVS_NOT_FOUND;
    if (!out) { *length = g_len; return ESP_OK; }
    if (*length < g_len) return ESP_ERR_NVS_INVALID_LENGTH;
    memcpy(out, g_blob, g_len);
    *length = g_len;
    g_readback_pending = 0;
    return ESP_OK;
}

esp_err_t nvs_set_blob(nvs_handle_t h, const char *key, const void *data, size_t length)
{
    (void)h;
    (void)key;
    if (g_fail_set || length > sizeof(g_blob)) return ESP_FAIL;
    memcpy(g_blob, data, length);
    g_len = length;
    g_present = 1;
    g_readback_pending = 1;
    g_writes++;
    return ESP_OK;
}

esp_err_t nvs_commit(nvs_handle_t h)
{
    (void)h;
    return g_fail_commit ? ESP_FAIL : ESP_OK;
}

esp_err_t nvs_erase_key(nvs_handle_t h, const char *key)
{
    (void)h;
    (void)key;
    return ESP_OK;
}

// ---- 合成节点表（24 B/节点，与 gal_node_at 一致） ----
static uint8_t g_nodes[4 * 24];
static gal_tables_t g_t;

static void put16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
}
static void put32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16);
    p[3] = (uint8_t)(v >> 24);
}
static void node_set(int i, uint8_t section, uint16_t frames)
{
    uint8_t *r = g_nodes + (size_t)i * 24u;
    memset(r, 0, 24);
    put32(r, 0);
    put16(r + 4, frames);
    r[10] = section;
}

static uint32_t crc32_buf(const uint8_t *data, size_t len)
{
    uint32_t crc = 0xFFFFFFFFu;
    for (size_t i = 0; i < len; i++) {
        crc ^= data[i];
        for (int b = 0; b < 8; b++) crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1u)));
    }
    return ~crc;
}

static void reseal(void)
{
    const uint32_t crc = crc32_buf(g_blob + 12, GAL_PROGRESS_BLOB_BYTES - 12u);
    put32(g_blob + 8, crc);
}

static void base_progress(gal_progress_t *p)
{
    memset(p, 0, sizeof(*p));
    p->version = GAL_PROGRESS_VERSION;
    p->pack_version = 2;
    p->pack_size = 6766566;
    p->body_crc32 = 0x72559AECu;
    p->valid = 1;
    p->progression = GAL_PROG_STORY;
    p->section = 1;
    p->node = 1;
    p->index = 2;
    p->flag[0] = 7;
    p->flag[1] = -3;
    p->flag[2] = 11;
    p->clear_main = 1;
    p->clear_teatime = 0;
    p->clear_extra = 1;
    p->clear_wik = 0;
}

static void load_expect_invalid(void)
{
    gal_progress_t out;
    gal_progress_load(&out, &g_t, 2, 6766566, 0x72559AECu);
    assert(out.valid == 0);
    assert(out.clear_main == 0 && out.clear_teatime == 0 && out.clear_extra == 0 &&
           out.clear_wik == 0);
}

int main(void)
{
    node_set(0, 1, 3);
    node_set(1, 1, 5);
    node_set(2, 2, 2);
    node_set(3, 3, 4);
    memset(&g_t, 0, sizeof(g_t));
    g_t.node_raw = g_nodes;
    g_t.node_count = 4;

    // 正控：保存 → 读回完全一致（含永久资格/旗标/位置）。
    nvs_test_reset();
    gal_progress_t p, out;
    base_progress(&p);
    assert(gal_progress_save(&p, &g_t));
    assert(g_len == GAL_PROGRESS_BLOB_BYTES);
    gal_progress_load(&out, &g_t, 2, 6766566, 0x72559AECu);
    assert(out.valid == 1 && out.node == 1 && out.index == 2 && out.section == 1);
    assert(out.flag[0] == 7 && out.flag[1] == -3 && out.flag[2] == 11);
    assert(out.clear_main == 1 && out.clear_extra == 1 && out.clear_teatime == 0);

    // 只有永久资格（无位置）也必须能存/读。
    p.valid = 0;
    assert(gal_progress_save(&p, &g_t));
    gal_progress_load(&out, &g_t, 2, 6766566, 0x72559AECu);
    assert(out.valid == 0 && out.clear_main == 1 && out.clear_extra == 1);

    // NVS 失败：set / commit / read-back 都必须返回 false，不能报成功。
    base_progress(&p);
    nvs_test_reset();
    g_fail_set = 1;
    assert(!gal_progress_save(&p, &g_t));
    nvs_test_reset();
    g_fail_commit = 1;
    assert(!gal_progress_save(&p, &g_t));
    nvs_test_reset();
    g_fail_readback = 1;
    assert(!gal_progress_save(&p, &g_t));
    nvs_test_reset();
    g_fail_open = 1;
    assert(!gal_progress_save(&p, &g_t));

    // 位翻转 / 截断 / 外包身份：整条拒绝，且不清 NVS 原始 blob。
    nvs_test_reset();
    base_progress(&p);
    assert(gal_progress_save(&p, &g_t));
    const size_t keep_len = g_len;
    uint8_t keep[sizeof(g_blob)];
    memcpy(keep, g_blob, sizeof(keep));
    g_blob[36] ^= 1u;   // flag[0] 最低位
    load_expect_invalid();
    assert(g_present && g_len == keep_len && memcmp(g_blob, keep, keep_len) != 0);
    memcpy(g_blob, keep, sizeof(keep));
    gal_progress_load(&out, &g_t, 2, 6766566, 0x72559AECu ^ 1u);
    assert(out.valid == 0 && out.clear_main == 0);
    gal_progress_load(&out, &g_t, 2, 6766566u + 1u, 0x72559AECu);
    assert(out.valid == 0 && out.clear_main == 0);
    gal_progress_load(&out, &g_t, 3, 6766566, 0x72559AECu);
    assert(out.valid == 0 && out.clear_main == 0);
    g_blob[0] ^= 1u;
    load_expect_invalid();
    memcpy(g_blob, keep, sizeof(keep));
    g_len = keep_len - 1u;
    load_expect_invalid();
    memcpy(g_blob, keep, sizeof(keep));
    g_len = keep_len;

    // 合法 CRC 但语义非法：NODE_END/不存在节点/index 越界/section 错/progression/valid/clear。
    base_progress(&p);
    assert(gal_progress_save(&p, &g_t));
    memcpy(keep, g_blob, sizeof(keep));
    const size_t nlen = g_len;
    struct { size_t off; uint8_t v; } cases[] = {
        {28, 0xFF}, {29, 0xFF},   // node = 0xFFFF (NODE_END)
        {28, 50},                 // node 不存在
        {32, 6},                  // index 6 > frame_count 5
        {26, 2},                  // section 与 node1(section1) 不符
        {25, GAL_PROG_CHAPTER},   // 章节试读不能作为 Continue
        {24, 2},                  // valid 非布尔
        {48, 2},                  // clear 非布尔
    };
    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        memcpy(g_blob, keep, sizeof(keep));
        g_len = nlen;
        g_blob[cases[i].off] = cases[i].v;
        reseal();
        load_expect_invalid();
    }
    memcpy(g_blob, keep, sizeof(keep));
    g_len = nlen;

    // 旧 v2：无 CRC/身份，只迁移 4 个永久资格字节；位置/旗标不采纳。
    memset(g_blob, 0, sizeof(g_blob));
    put16(g_blob, 2);
    g_blob[2] = 1;              // valid
    g_blob[3] = GAL_PROG_STORY;
    put16(g_blob + 4, 1);
    put32(g_blob + 8, 2);
    put32(g_blob + 12, 9);      // flag[0]（不可验证，必须丢弃）
    g_blob[24] = 1;
    g_blob[25] = 0;
    g_blob[26] = 1;
    g_blob[27] = 0;
    g_len = 28;
    g_present = 1;
    gal_progress_load(&out, &g_t, 2, 6766566, 0x72559AECu);
    assert(out.valid == 0);
    assert(out.flag[0] == 0);
    assert(out.clear_main == 1 && out.clear_extra == 1 && out.clear_teatime == 0 && out.clear_wik == 0);
    g_blob[26] = 2;             // 非法 boost 资格：整组不迁移
    gal_progress_load(&out, &g_t, 2, 6766566, 0x72559AECu);
    assert(out.valid == 0 && out.clear_main == 0 && out.clear_extra == 0);

    // 读失败 / 无记录：valid=false，不崩溃。
    nvs_test_reset();
    g_present = 1;
    g_len = 52;
    g_fail_get = 1;
    gal_progress_load(&out, &g_t, 2, 6766566, 0x72559AECu);
    assert(out.valid == 0 && out.clear_main == 0);
    nvs_test_reset();
    gal_progress_load(&out, &g_t, 2, 6766566, 0x72559AECu);
    assert(out.valid == 0);

    puts("gal_progress v3: PASS");
    return 0;
}
