// main/yahbs_save.c —— NVS 记录：magic/version/长度/CRC/包摘要/指令与页锚点。
#include "yahbs_save.h"

#include "esp_log.h"
#include "nvs.h"
#include "yahbs_pack.h"
#include <stdio.h>
#include <string.h>

static const char *TAG = "yahbs_save";
static const char *NS = "yahbs";
static bool s_ready;

#define REC_MAGIC 0x56415359u  // "YSAV"
#define REC_VERSION 2u
#define PAYLOAD_MAX 160u

typedef struct {
    uint32_t magic;
    uint16_t version;
    uint16_t payload_len;
    uint32_t crc;
    uint8_t digest[16];
    uint32_t build_id;
    uint32_t elapsed_ms;
    uint8_t scene;
    uint8_t page;
    uint8_t rain;
    uint8_t font_px;
    uint8_t master;
    uint8_t pad[3];
    uint32_t pc;
    uint16_t page_off;
    uint16_t unlock[YAHBS_CG_BYTES];
    int32_t bg;
    int32_t fig[3];
    int32_t bgm;
    char night[YAHBS_VAR_BYTES];
    char skin[YAHBS_VAR_BYTES];
} rec_t;

static bool key_for(int slot, char *key, size_t cap)
{
    if (slot < 0 || slot >= YAHBS_SLOT_COUNT) return false;
    if (slot == YAHBS_AUTO_SLOT) snprintf(key, cap, "auto");
    else snprintf(key, cap, "s%d", slot);
    return true;
}

bool yahbs_save_init(void)
{
    nvs_handle_t h;
    esp_err_t e = nvs_open(NS, NVS_READWRITE, &h);
    if (e != ESP_OK) {
        ESP_LOGE(TAG, "nvs_open: %s", esp_err_to_name(e));
        return false;
    }
    nvs_close(h);
    s_ready = true;
    return true;
}

static bool validate_blob(const rec_t *r, char *err, size_t errlen)
{
    if (r->magic != REC_MAGIC || r->version != REC_VERSION ||
        r->payload_len != sizeof(rec_t)) {
        snprintf(err, errlen, "存档头/版本无效");
        return false;
    }
    uint32_t crc = yahbs_crc32(0, (const uint8_t *)r + 12, sizeof(rec_t) - 12);
    if (crc != r->crc) {
        snprintf(err, errlen, "存档 CRC 校验失败");
        return false;
    }
    if (memcmp(r->digest, yahbs_pack_digest(), 16) != 0 ||
        r->build_id != yahbs_pack_build_id()) {
        snprintf(err, errlen, "存档属于另一份资源包");
        return false;
    }
    yahbs_scene_t sc;
    if (r->scene >= yahbs_pack_scene_count() ||
        !yahbs_pack_scene(r->scene, &sc) || r->pc >= sc.count) {
        snprintf(err, errlen, "存档指令位置无效");
        return false;
    }
    if (r->page > 64) {
        snprintf(err, errlen, "存档页号无效");
        return false;
    }
    if (strnlen(r->night, YAHBS_VAR_BYTES) >= YAHBS_VAR_BYTES ||
        strnlen(r->skin, YAHBS_VAR_BYTES) >= YAHBS_VAR_BYTES) {
        snprintf(err, errlen, "存档变量长度无效");
        return false;
    }
    yahbs_asset_t a;
    if (r->bg >= 0 && !yahbs_pack_asset((uint32_t)r->bg, &a)) {
        snprintf(err, errlen, "存档背景资源无效");
        return false;
    }
    for (int i = 0; i < 3; i++) {
        if (r->fig[i] >= 0 && !yahbs_pack_asset((uint32_t)r->fig[i], &a)) {
            snprintf(err, errlen, "存档立绘资源无效");
            return false;
        }
    }
    if (r->bgm >= 0 && !yahbs_pack_asset((uint32_t)r->bgm, &a)) {
        snprintf(err, errlen, "存档 BGM 资源无效");
        return false;
    }
    return true;
}

bool yahbs_save_write(int slot, const yahbs_save_t *st, char *err, size_t errlen)
{
    if (!s_ready || !st) return false;
    char key[8];
    if (!key_for(slot, key, sizeof(key))) return false;
    rec_t r;
    memset(&r, 0, sizeof(r));
    r.magic = REC_MAGIC;
    r.version = REC_VERSION;
    r.payload_len = sizeof(rec_t);
    r.elapsed_ms = st->elapsed_ms;
    r.scene = st->scene;
    r.page = (uint8_t)st->page;
    r.rain = st->rain ? 1 : 0;
    r.font_px = st->font_px;
    r.master = st->master;
    r.pc = st->pc;
    r.page_off = st->page_off;
    memcpy(r.unlock, st->unlock, sizeof(r.unlock));
    r.bg = st->bg;
    for (int i = 0; i < 3; i++) r.fig[i] = st->fig[i];
    r.bgm = st->bgm;
    memcpy(r.night, st->night, sizeof(r.night));
    memcpy(r.skin, st->skin, sizeof(r.skin));
    const uint8_t *digest = yahbs_pack_digest();
    memcpy(r.digest, digest, 16);
    r.build_id = yahbs_pack_build_id();
    r.crc = yahbs_crc32(0, (const uint8_t *)&r + 12, sizeof(r) - 12);
    nvs_handle_t h;
    esp_err_t e = nvs_open(NS, NVS_READWRITE, &h);
    if (e != ESP_OK) {
        snprintf(err, errlen, "NVS 打开失败: %s", esp_err_to_name(e));
        return false;
    }
    e = nvs_set_blob(h, key, &r, sizeof(r));
    if (e == ESP_OK) e = nvs_commit(h);
    nvs_close(h);
    if (e != ESP_OK) {
        snprintf(err, errlen, "NVS 写入失败: %s", esp_err_to_name(e));
        return false;
    }
    return true;
}

bool yahbs_save_read(int slot, yahbs_save_t *st, char *err, size_t errlen)
{
    if (!s_ready || !st) return false;
    char key[8];
    if (!key_for(slot, key, sizeof(key))) return false;
    nvs_handle_t h;
    esp_err_t e = nvs_open(NS, NVS_READONLY, &h);
    if (e != ESP_OK) {
        snprintf(err, errlen, "NVS 打开失败");
        return false;
    }
    rec_t r;
    size_t len = sizeof(r);
    e = nvs_get_blob(h, key, &r, &len);
    nvs_close(h);
    if (e != ESP_OK || len != sizeof(r)) {
        snprintf(err, errlen, "无存档或长度不符");
        return false;
    }
    if (!validate_blob(&r, err, errlen)) return false;
    memset(st, 0, sizeof(*st));
    st->scene = r.scene;
    st->pc = r.pc;
    st->page = r.page;
    st->page_off = r.page_off;
    st->rain = r.rain != 0;
    st->font_px = r.font_px;
    st->master = r.master;
    st->elapsed_ms = r.elapsed_ms;
    memcpy(st->unlock, r.unlock, sizeof(st->unlock));
    st->bg = r.bg;
    for (int i = 0; i < 3; i++) st->fig[i] = r.fig[i];
    st->bgm = r.bgm;
    memcpy(st->night, r.night, sizeof(st->night));
    memcpy(st->skin, r.skin, sizeof(st->skin));
    return true;
}

bool yahbs_save_exists(int slot)
{
    char err[64];
    yahbs_save_t st;
    return yahbs_save_read(slot, &st, err, sizeof(err));
}

bool yahbs_save_erase(int slot)
{
    if (!s_ready) return false;
    char key[8];
    if (!key_for(slot, key, sizeof(key))) return false;
    nvs_handle_t h;
    esp_err_t e = nvs_open(NS, NVS_READWRITE, &h);
    if (e != ESP_OK) return false;
    e = nvs_erase_key(h, key);
    if (e == ESP_ERR_NVS_NOT_FOUND) e = ESP_OK;
    if (e == ESP_OK) e = nvs_commit(h);
    nvs_close(h);
    return e == ESP_OK;
}

bool yahbs_settings_load(uint8_t *font_px, uint8_t *master)
{
    if (!s_ready) return false;
    nvs_handle_t h;
    if (nvs_open(NS, NVS_READONLY, &h) != ESP_OK) return false;
    uint8_t v = 16;
    if (nvs_get_u8(h, "font", &v) != ESP_OK || (v != 16 && v != 20)) v = 16;
    if (font_px) *font_px = v;
    v = 70;
    if (nvs_get_u8(h, "vol", &v) != ESP_OK || v > 100) v = 70;
    if (master) *master = v;
    nvs_close(h);
    return true;
}

bool yahbs_settings_store(uint8_t font_px, uint8_t master)
{
    if (!s_ready || (font_px != 16 && font_px != 20)) return false;
    nvs_handle_t h;
    if (nvs_open(NS, NVS_READWRITE, &h) != ESP_OK) return false;
    esp_err_t e = nvs_set_u8(h, "font", font_px);
    if (e == ESP_OK) e = nvs_set_u8(h, "vol", master > 100 ? 100 : master);
    if (e == ESP_OK) e = nvs_commit(h);
    nvs_close(h);
    return e == ESP_OK;
}

bool yahbs_unlock_load(uint16_t *bits)
{
    if (!s_ready || !bits) return false;
    memset(bits, 0, YAHBS_CG_BYTES * sizeof(uint16_t));
    nvs_handle_t h;
    if (nvs_open(NS, NVS_READONLY, &h) != ESP_OK) return false;
    size_t len = YAHBS_CG_BYTES * sizeof(uint16_t);
    esp_err_t e = nvs_get_blob(h, "unlock", bits, &len);
    nvs_close(h);
    return e == ESP_OK && len == YAHBS_CG_BYTES * sizeof(uint16_t);
}

bool yahbs_unlock_save(const uint16_t *bits)
{
    if (!s_ready || !bits) return false;
    nvs_handle_t h;
    if (nvs_open(NS, NVS_READWRITE, &h) != ESP_OK) return false;
    esp_err_t e = nvs_set_blob(h, "unlock", bits,
                               YAHBS_CG_BYTES * sizeof(uint16_t));
    if (e == ESP_OK) e = nvs_commit(h);
    nvs_close(h);
    return e == ESP_OK;
}

int yahbs_unlock_index(uint32_t asset)
{
    for (uint32_t i = 0; i < yahbs_pack_cg_count(); i++) {
        yahbs_cg_t cg;
        if (!yahbs_pack_cg(i, &cg)) continue;
        if (cg.asset == asset) return (int)i;
    }
    return -1;
}

bool yahbs_unlock_mark(uint32_t asset, uint16_t *bits, char *err, size_t errlen)
{
    int idx = yahbs_unlock_index(asset);
    if (idx < 0) {
        snprintf(err, errlen, "unlockCg 资源不在鉴赏表");
        return false;
    }
    if (idx >= YAHBS_CG_BYTES * 16) {
        snprintf(err, errlen, "鉴赏位图容量不足");
        return false;
    }
    uint16_t next[YAHBS_CG_BYTES];
    memcpy(next, bits, sizeof(next));
    next[idx / 16] |= (uint16_t)(1u << (idx % 16));
    // Pure candidate update. The app persists this bitmap only after the audio
    // requests for the same VM transaction have been acknowledged.
    (void)err;
    (void)errlen;
    memcpy(bits, next, sizeof(next));
    return true;
}
