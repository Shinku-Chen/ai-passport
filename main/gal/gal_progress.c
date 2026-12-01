// main/gal/gal_progress.c —— 自动进度持久化（v3：显式序列化/CRC/包身份）。
#include "gal_progress.h"

#include "nvs.h"

#include <string.h>

#define NS "galprog"
#define KEY "pos"

#define OFF_MAGIC 0u
#define OFF_VERSION 4u
#define OFF_TOTAL 6u
#define OFF_CRC 8u
#define OFF_PACK_VERSION 12u
#define OFF_RESERVED 14u
#define OFF_PACK_SIZE 16u
#define OFF_BODY_CRC 20u
#define OFF_VALID 24u
#define OFF_PROGRESSION 25u
#define OFF_SECTION 26u
#define OFF_NODE 28u
#define OFF_INDEX 32u
#define OFF_FLAG 36u
#define OFF_CLEAR 48u

// v2 旧记录：version u16, valid u8, progression u8, node u16, pad u16,
// index u32, flag[3], clear[4] —— 只在迁移永久资格时读固定偏移。
#define V2_BYTES 28u
#define V2_OFF_VERSION 0u
#define V2_OFF_CLEAR 24u

static const uint8_t MAGIC[4] = {'M', 'H', 'P', 'G'};

static uint16_t rd16(const uint8_t *p)
{
    return (uint16_t)(p[0] | ((uint16_t)p[1] << 8));
}

static uint32_t rd32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) |
           ((uint32_t)p[3] << 24);
}

static void wr16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
}

static void wr32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16);
    p[3] = (uint8_t)(v >> 24);
}

// 位运算 CRC32（IEEE），只处理 48 字节，启动/保存开销可忽略，不建静态表。
static uint32_t crc32_buf(const uint8_t *data, size_t len)
{
    uint32_t crc = 0xFFFFFFFFu;
    for (size_t i = 0; i < len; i++) {
        crc ^= data[i];
        for (int b = 0; b < 8; b++) {
            crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1u)));
        }
    }
    return ~crc;
}

static bool pack_identity_ok(uint16_t pack_version, uint32_t pack_size, uint32_t body_crc32)
{
    return pack_version != 0 && pack_size != 0 && body_crc32 != 0;
}

static bool position_valid(const gal_progress_t *p, const gal_tables_t *t)
{
    if (!p || !t) return false;
    if (p->valid > 1) return false;
    if (p->progression > GAL_PROG_CHAPTER) return false;
    if (p->clear_main > 1 || p->clear_teatime > 1 || p->clear_extra > 1 || p->clear_wik > 1)
        return false;
    if (!p->valid) return true;
    if (p->progression != GAL_PROG_STORY) return false;
    if (p->node == 0xFFFFu) return false;
    gal_node_t n;
    if (!gal_node_at(t, p->node, &n)) return false;
    if (p->section != n.section) return false;
    if (p->index > n.frame_count) return false;
    return true;
}

void gal_progress_load(gal_progress_t *p, const gal_tables_t *t, uint16_t pack_version,
                       uint32_t pack_size, uint32_t body_crc32)
{
    if (!p) return;
    memset(p, 0, sizeof(*p));
    p->version = GAL_PROGRESS_VERSION;
    nvs_handle_t h;
    if (nvs_open(NS, NVS_READONLY, &h) != ESP_OK) return;
    uint8_t buf[GAL_PROGRESS_BLOB_BYTES];
    size_t len = sizeof(buf);
    const esp_err_t err = nvs_get_blob(h, KEY, buf, &len);
    nvs_close(h);
    if (err != ESP_OK) return;

    if (len == V2_BYTES) {
        // v2 无 CRC/包身份：只迁移 4 个永久资格字节，绝不采纳位置/旗标。
        if (rd16(buf + V2_OFF_VERSION) != 2) return;
        for (unsigned i = 0; i < 4; i++) {
            if (buf[V2_OFF_CLEAR + i] > 1) return;
        }
        p->clear_main = buf[V2_OFF_CLEAR + 0];
        p->clear_teatime = buf[V2_OFF_CLEAR + 1];
        p->clear_extra = buf[V2_OFF_CLEAR + 2];
        p->clear_wik = buf[V2_OFF_CLEAR + 3];
        return;
    }
    if (len != GAL_PROGRESS_BLOB_BYTES) return;
    if (memcmp(buf + OFF_MAGIC, MAGIC, 4) != 0) return;
    if (rd16(buf + OFF_VERSION) != GAL_PROGRESS_VERSION) return;
    if (rd16(buf + OFF_TOTAL) != GAL_PROGRESS_BLOB_BYTES) return;
    if (rd16(buf + OFF_RESERVED) != 0) return;
    const uint32_t crc = rd32(buf + OFF_CRC);
    if (crc != crc32_buf(buf + OFF_PACK_VERSION, GAL_PROGRESS_BLOB_BYTES - OFF_PACK_VERSION))
        return;
    if (!pack_identity_ok(pack_version, pack_size, body_crc32)) return;
    if (rd16(buf + OFF_PACK_VERSION) != pack_version) return;
    if (rd32(buf + OFF_PACK_SIZE) != pack_size) return;
    if (rd32(buf + OFF_BODY_CRC) != body_crc32) return;

    gal_progress_t tmp;
    memset(&tmp, 0, sizeof(tmp));
    tmp.version = GAL_PROGRESS_VERSION;
    tmp.pack_version = pack_version;
    tmp.pack_size = pack_size;
    tmp.body_crc32 = body_crc32;
    tmp.valid = buf[OFF_VALID];
    tmp.progression = buf[OFF_PROGRESSION];
    tmp.section = buf[OFF_SECTION];
    tmp.node = rd16(buf + OFF_NODE);
    tmp.index = rd32(buf + OFF_INDEX);
    for (int i = 0; i < GAL_VM_FLAGS; i++) tmp.flag[i] = (int32_t)rd32(buf + OFF_FLAG + (size_t)i * 4u);
    tmp.clear_main = buf[OFF_CLEAR + 0];
    tmp.clear_teatime = buf[OFF_CLEAR + 1];
    tmp.clear_extra = buf[OFF_CLEAR + 2];
    tmp.clear_wik = buf[OFF_CLEAR + 3];
    if (!position_valid(&tmp, t)) return;   // 合法 CRC 但语义坏：整条拒绝
    *p = tmp;
}

bool gal_progress_save(const gal_progress_t *p, const gal_tables_t *t)
{
    if (!position_valid(p, t)) return false;
    if (!pack_identity_ok(p->pack_version, p->pack_size, p->body_crc32)) return false;
    uint8_t buf[GAL_PROGRESS_BLOB_BYTES];
    memset(buf, 0, sizeof(buf));
    memcpy(buf + OFF_MAGIC, MAGIC, 4);
    wr16(buf + OFF_VERSION, GAL_PROGRESS_VERSION);
    wr16(buf + OFF_TOTAL, GAL_PROGRESS_BLOB_BYTES);
    wr16(buf + OFF_PACK_VERSION, p->pack_version);
    wr16(buf + OFF_RESERVED, 0);
    wr32(buf + OFF_PACK_SIZE, p->pack_size);
    wr32(buf + OFF_BODY_CRC, p->body_crc32);
    buf[OFF_VALID] = p->valid ? 1u : 0u;
    buf[OFF_PROGRESSION] = p->progression;
    buf[OFF_SECTION] = p->section;
    wr16(buf + OFF_NODE, p->node);
    wr32(buf + OFF_INDEX, p->index);
    for (int i = 0; i < GAL_VM_FLAGS; i++) wr32(buf + OFF_FLAG + (size_t)i * 4u, (uint32_t)p->flag[i]);
    buf[OFF_CLEAR + 0] = p->clear_main ? 1u : 0u;
    buf[OFF_CLEAR + 1] = p->clear_teatime ? 1u : 0u;
    buf[OFF_CLEAR + 2] = p->clear_extra ? 1u : 0u;
    buf[OFF_CLEAR + 3] = p->clear_wik ? 1u : 0u;
    wr32(buf + OFF_CRC, crc32_buf(buf + OFF_PACK_VERSION, GAL_PROGRESS_BLOB_BYTES - OFF_PACK_VERSION));

    nvs_handle_t h;
    if (nvs_open(NS, NVS_READWRITE, &h) != ESP_OK) return false;
    esp_err_t err = nvs_set_blob(h, KEY, buf, sizeof(buf));
    if (err == ESP_OK) err = nvs_commit(h);
    uint8_t verify[GAL_PROGRESS_BLOB_BYTES];
    size_t verify_len = sizeof(verify);
    if (err == ESP_OK) {
        err = nvs_get_blob(h, KEY, verify, &verify_len);
        if (err == ESP_OK && (verify_len != sizeof(buf) || memcmp(verify, buf, sizeof(buf)) != 0))
            err = ESP_FAIL;
    }
    nvs_close(h);
    return err == ESP_OK;
}

void gal_progress_clear_position(gal_progress_t *p)
{
    if (!p) return;
    p->valid = 0;
    p->progression = 0;
    p->section = 0;
    p->node = 0;
    p->index = 0;
    memset(p->flag, 0, sizeof(p->flag));
}

bool gal_progress_configure(const gal_progress_t *p, gal_clear_t *clear)
{
    if (!p || !clear) return false;
    clear->clear_main = p->clear_main;
    clear->clear_teatime = p->clear_teatime;
    clear->clear_extra = p->clear_extra;
    clear->clear_wik = p->clear_wik;
    return true;
}
