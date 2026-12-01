#include "ginka_save.h"

#include "ginka_text.h"

#include <stdio.h>
#include <string.h>

#define S_MAGIC 0u
#define S_VERSION 4u
#define S_SIZE 6u
#define S_PACK_ID 8u
#define S_NODE 16u
#define S_CHAPTER 24u
#define S_LAST 32u
#define S_FRAME 40u
#define S_LAST_FRAME 44u
#define S_FLAG 48u
#define S_PROGRESS 52u
#define S_SAVED_AT 56u
#define S_PROGRESSION 60u
#define S_PREVIEW_LEN 61u
#define S_PREVIEW 64u
#define S_CRC 96u

#define CFG_MAGIC 0u
#define CFG_VERSION 4u
#define CFG_SIZE 6u
#define CFG_TEXT_SPEED 8u
#define CFG_AUTO_SPEED 9u
#define CFG_FONT_SIZE 10u
#define CFG_AUTO_ENABLED 11u
#define CFG_CRC 12u
#define CFG_BYTES 16u

#define PRG_MAGIC 0u
#define PRG_VERSION 4u
#define PRG_SIZE 6u
#define PRG_VALUE 8u
#define PRG_CRC 12u
#define PRG_BYTES 16u

static void put_u16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
}

static void put_u32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16);
    p[3] = (uint8_t)(v >> 24);
}

static void put_u64(uint8_t *p, uint64_t v)
{
    put_u32(p, (uint32_t)v);
    put_u32(p + 4, (uint32_t)(v >> 32));
}

static uint32_t get_u32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static uint64_t get_u64(const uint8_t *p)
{
    return (uint64_t)get_u32(p) | ((uint64_t)get_u32(p + 4) << 32);
}

static uint32_t get_crc(const uint8_t *p, uint32_t n)
{
    return ginka_crc32(p, n);
}

static uint32_t preview_utf8_len(const char *preview)
{
    if (!preview) return 0;
    size_t len = strlen(preview);
    if (len < GINKA_PREVIEW_SIZE) return (uint32_t)len;
    size_t cut = GINKA_PREVIEW_SIZE - 1u;
    while (cut > 0u && ((uint8_t)preview[cut] & 0xC0u) == 0x80u) --cut;
    return (uint32_t)cut;
}

const char *ginka_save_result_str(ginka_save_result_t result)
{
    switch (result) {
    case GINKA_SAVE_OK: return "ok";
    case GINKA_SAVE_ERR_ARGUMENT: return "argument";
    case GINKA_SAVE_ERR_SIZE: return "size";
    case GINKA_SAVE_ERR_MAGIC: return "magic";
    case GINKA_SAVE_ERR_VERSION: return "version";
    case GINKA_SAVE_ERR_CRC: return "crc";
    case GINKA_SAVE_ERR_PACK: return "pack";
    case GINKA_SAVE_ERR_NODE: return "node";
    case GINKA_SAVE_ERR_FRAME: return "frame";
    case GINKA_SAVE_ERR_PREVIEW: return "preview";
    default: return "save error";
    }
}

void ginka_save_preview(const char *text, char out[GINKA_PREVIEW_SIZE])
{
    if (!out) return;
    out[0] = 0;
    if (!text) return;
    uint32_t len = preview_utf8_len(text);
    uint32_t used = 0;
    for (uint32_t i = 0; i < len && used + 1u < GINKA_PREVIEW_SIZE; ) {
        uint32_t cp = 0;
        int bytes = ginka_text_utf8_decode(text + i, &cp);
        if (bytes <= 0) break;
        if (cp == '\n' || cp == '\r' || cp == '\t') cp = ' ';
        char enc[4];
        int n = ginka_text_utf8_encode(cp, enc);
        if (used + (uint32_t)n >= GINKA_PREVIEW_SIZE) break;
        memcpy(out + used, enc, (size_t)n);
        used += (uint32_t)n;
        i += (uint32_t)bytes;
    }
    out[used] = 0;
}

ginka_save_result_t ginka_save_serialize(const ginka_pack_t *pack,
                                         const ginka_checkpoint_t *checkpoint,
                                         const char *preview, uint32_t saved_at,
                                         uint8_t out[GINKA_SAVE_SIZE])
{
    if (!pack || !checkpoint || !out) return GINKA_SAVE_ERR_ARGUMENT;
    memset(out, 0, GINKA_SAVE_SIZE);
    memcpy(out + S_MAGIC, "GKSV", 4);
    put_u16(out + S_VERSION, 1u);
    put_u16(out + S_SIZE, GINKA_SAVE_SIZE);
    put_u64(out + S_PACK_ID, pack->pack_id);
    put_u64(out + S_NODE, checkpoint->node_hash);
    put_u64(out + S_CHAPTER, checkpoint->chapter_node_hash);
    put_u64(out + S_LAST, checkpoint->last_text_node_hash);
    put_u32(out + S_FRAME, checkpoint->frame);
    put_u32(out + S_LAST_FRAME, checkpoint->last_text_frame);
    put_u32(out + S_FLAG, (uint32_t)checkpoint->flag);
    put_u32(out + S_PROGRESS, checkpoint->progress & GINKA_PROGRESS_ALL);
    put_u32(out + S_SAVED_AT, saved_at);
    out[S_PROGRESSION] = checkpoint->progression;
    char clean[GINKA_PREVIEW_SIZE];
    ginka_save_preview(preview, clean);
    uint32_t len = (uint32_t)strlen(clean);
    out[S_PREVIEW_LEN] = (uint8_t)len;
    memcpy(out + S_PREVIEW, clean, len);
    put_u32(out + S_CRC, get_crc(out, S_CRC));
    return GINKA_SAVE_OK;
}

ginka_save_result_t ginka_save_deserialize(const ginka_pack_t *pack,
                                           const uint8_t *data, size_t size,
                                           ginka_checkpoint_t *checkpoint,
                                           char preview[GINKA_PREVIEW_SIZE],
                                           uint32_t *saved_at)
{
    if (!pack || !data || !checkpoint || size != GINKA_SAVE_SIZE) return GINKA_SAVE_ERR_SIZE;
    if (memcmp(data + S_MAGIC, "GKSV", 4) != 0) return GINKA_SAVE_ERR_MAGIC;
    uint16_t version = (uint16_t)data[S_VERSION] | ((uint16_t)data[S_VERSION + 1] << 8);
    if (version != 1u) return GINKA_SAVE_ERR_VERSION;
    uint16_t stored_size = (uint16_t)data[S_SIZE] | ((uint16_t)data[S_SIZE + 1] << 8);
    if (stored_size != GINKA_SAVE_SIZE) return GINKA_SAVE_ERR_SIZE;
    if (get_u32(data + S_CRC) != get_crc(data, S_CRC)) return GINKA_SAVE_ERR_CRC;
    if (get_u64(data + S_PACK_ID) != pack->pack_id) return GINKA_SAVE_ERR_PACK;
    uint8_t progression = data[S_PROGRESSION];
    if (progression > GINKA_PROGRESSION_CHAPTER) return GINKA_SAVE_ERR_FRAME;
    uint8_t preview_len = data[S_PREVIEW_LEN];
    if (preview_len >= GINKA_PREVIEW_SIZE || data[S_PREVIEW + preview_len] != 0u) return GINKA_SAVE_ERR_PREVIEW;
    int32_t node = ginka_pack_find_node(pack, get_u64(data + S_NODE));
    int32_t chapter = ginka_pack_find_node(pack, get_u64(data + S_CHAPTER));
    int32_t last = ginka_pack_find_node(pack, get_u64(data + S_LAST));
    if (node < 0 || chapter < 0 || last < 0) return GINKA_SAVE_ERR_NODE;
    ginka_node_t node_meta, last_meta;
    if (!ginka_pack_get_node(pack, (uint32_t)node, &node_meta) ||
        !ginka_pack_get_node(pack, (uint32_t)last, &last_meta)) return GINKA_SAVE_ERR_NODE;
    uint32_t frame = get_u32(data + S_FRAME);
    uint32_t last_frame = get_u32(data + S_LAST_FRAME);
    if (frame > node_meta.frame_count || last_frame > last_meta.frame_count) return GINKA_SAVE_ERR_FRAME;
    uint32_t progress = get_u32(data + S_PROGRESS);
    if (progress & ~GINKA_PROGRESS_ALL) return GINKA_SAVE_ERR_FRAME;
    memset(checkpoint, 0, sizeof(*checkpoint));
    checkpoint->node_hash = get_u64(data + S_NODE);
    checkpoint->chapter_node_hash = get_u64(data + S_CHAPTER);
    checkpoint->last_text_node_hash = get_u64(data + S_LAST);
    checkpoint->frame = frame;
    checkpoint->flag = (int32_t)get_u32(data + S_FLAG);
    checkpoint->progress = progress;
    checkpoint->progression = progression;
    checkpoint->chapter_node = (uint32_t)chapter;
    checkpoint->last_text_node = (uint32_t)last;
    checkpoint->last_text_frame = last_frame;
    if (preview) {
        memcpy(preview, data + S_PREVIEW, preview_len);
        preview[preview_len] = 0;
    }
    if (saved_at) *saved_at = get_u32(data + S_SAVED_AT);
    return GINKA_SAVE_OK;
}


void ginka_store_init(ginka_store_t *store, void *ctx,
                      bool (*read)(void *, const char *, uint8_t *, size_t, size_t *),
                      bool (*write)(void *, const char *, const uint8_t *, size_t),
                      bool (*erase)(void *, const char *))
{
    if (!store) return;
    store->ctx = ctx;
    store->read = read;
    store->write = write;
    store->erase = erase;
}

static void slot_key(uint32_t slot, char out[6], char temp[6])
{
    snprintf(out, 6, "s%02u", (unsigned)slot);
    snprintf(temp, 6, "s%02ut", (unsigned)slot);
}

static bool write_verified(const ginka_store_t *store, const char *key, const char *temp_key,
                           const uint8_t *data, size_t len)
{
    if (!store || !store->write || !store->read || !store->erase) return false;
    uint8_t check[GINKA_SAVE_SIZE];
    size_t check_len = 0;
    if (!store->write(store->ctx, temp_key, data, len)) return false;
    if (!store->read(store->ctx, temp_key, check, sizeof(check), &check_len) || check_len != len ||
        memcmp(check, data, len) != 0) {
        store->erase(store->ctx, temp_key);
        return false;
    }
    if (!store->write(store->ctx, key, data, len)) {
        store->erase(store->ctx, temp_key);
        return false;
    }
    check_len = 0;
    if (!store->read(store->ctx, key, check, sizeof(check), &check_len) || check_len != len ||
        memcmp(check, data, len) != 0) {
        store->erase(store->ctx, temp_key);
        return false;
    }
    store->erase(store->ctx, temp_key);
    return true;
}

bool ginka_store_read_slot(const ginka_store_t *store, uint32_t slot, const ginka_pack_t *pack,
                           ginka_checkpoint_t *checkpoint, char preview[GINKA_PREVIEW_SIZE],
                           uint32_t *saved_at, bool *occupied, ginka_save_result_t *result)
{
    if (result) *result = GINKA_SAVE_OK;
    if (occupied) *occupied = false;
    if (!store || !store->read || slot >= GINKA_SLOT_COUNT || !pack || !checkpoint) return false;
    char key[6], temp[6];
    slot_key(slot, key, temp);
    uint8_t data[GINKA_SAVE_SIZE];
    size_t len = 0;
    if (!store->read(store->ctx, key, data, sizeof(data), &len)) return true;
    if (len == 0u) return true;
    if (occupied) *occupied = true;
    ginka_save_result_t r = ginka_save_deserialize(pack, data, len, checkpoint, preview, saved_at);
    if (result) *result = r;
    return r == GINKA_SAVE_OK;
}

bool ginka_store_save_slot(const ginka_store_t *store, uint32_t slot, const ginka_pack_t *pack,
                           const ginka_checkpoint_t *checkpoint, const char *preview,
                           uint32_t saved_at, ginka_save_result_t *result)
{
    if (result) *result = GINKA_SAVE_OK;
    if (!store || !store->write || !store->read || !store->erase || slot >= GINKA_SLOT_COUNT || !pack || !checkpoint) {
        if (result) *result = GINKA_SAVE_ERR_ARGUMENT;
        return false;
    }
    char key[6], temp[6];
    slot_key(slot, key, temp);
    uint8_t old[GINKA_SAVE_SIZE];
    size_t old_len = 0;
    bool had_old = store->read(store->ctx, key, old, sizeof(old), &old_len) && old_len == GINKA_SAVE_SIZE;
    uint8_t data[GINKA_SAVE_SIZE];
    ginka_save_result_t r = ginka_save_serialize(pack, checkpoint, preview, saved_at, data);
    if (r != GINKA_SAVE_OK) {
        if (result) *result = r;
        return false;
    }
    if (!store->write(store->ctx, temp, data, sizeof(data))) {
        if (result) *result = GINKA_SAVE_ERR_SIZE;
        return false;
    }
    uint8_t check[GINKA_SAVE_SIZE];
    size_t check_len = 0;
    if (!store->read(store->ctx, temp, check, sizeof(check), &check_len) || check_len != sizeof(data) ||
        memcmp(check, data, sizeof(data)) != 0) {
        store->erase(store->ctx, temp);
        if (result) *result = GINKA_SAVE_ERR_CRC;
        return false;
    }
    if (!store->write(store->ctx, key, data, sizeof(data))) {
        store->erase(store->ctx, temp);
        if (result) *result = GINKA_SAVE_ERR_SIZE;
        return false;
    }
    check_len = 0;
    if (!store->read(store->ctx, key, check, sizeof(check), &check_len) || check_len != sizeof(data) ||
        memcmp(check, data, sizeof(data)) != 0) {
        if (had_old) store->write(store->ctx, key, old, old_len);
        else store->erase(store->ctx, key);
        store->erase(store->ctx, temp);
        if (result) *result = GINKA_SAVE_ERR_CRC;
        return false;
    }
    store->erase(store->ctx, temp);
    return true;
}

bool ginka_store_delete_slot(const ginka_store_t *store, uint32_t slot)
{
    if (!store || !store->erase || slot >= GINKA_SLOT_COUNT) return false;
    char key[6], temp[6];
    slot_key(slot, key, temp);
    bool ok = store->erase(store->ctx, key);
    store->erase(store->ctx, temp);
    return ok;
}

bool ginka_store_any_slot(const ginka_store_t *store, const ginka_pack_t *pack, bool *any)
{
    if (any) *any = false;
    if (!store || !pack || !any) return false;
    for (uint32_t i = 0; i < GINKA_SLOT_COUNT; ++i) {
        ginka_checkpoint_t cp;
        char preview[GINKA_PREVIEW_SIZE];
        uint32_t saved_at = 0;
        bool occupied = false;
        ginka_save_result_t r = GINKA_SAVE_OK;
        bool ok = ginka_store_read_slot(store, i, pack, &cp, preview, &saved_at, &occupied, &r);
        if (occupied && ok) {
            *any = true;
            return true;
        }
    }
    return true;
}

bool ginka_store_load_settings(const ginka_store_t *store, ginka_settings_t *settings)
{
    if (!store || !store->read || !settings) return false;
    uint8_t data[CFG_BYTES];
    size_t len = 0;
    if (!store->read(store->ctx, "cfg", data, sizeof(data), &len) || len != CFG_BYTES) return false;
    if (memcmp(data + CFG_MAGIC, "GKSG", 4) != 0) return false;
    uint16_t cfg_version = (uint16_t)data[CFG_VERSION] | ((uint16_t)data[CFG_VERSION + 1] << 8);
    if (cfg_version != 1u) return false;
    if (get_u32(data + CFG_CRC) != get_crc(data, CFG_CRC)) return false;
    uint8_t text_speed = data[CFG_TEXT_SPEED];
    uint8_t auto_speed = data[CFG_AUTO_SPEED];
    uint8_t font_size = data[CFG_FONT_SIZE];
    uint8_t auto_enabled = data[CFG_AUTO_ENABLED];
    if (text_speed > 1u || auto_speed > 2u || (font_size != 16u && font_size != 20u) || auto_enabled > 1u) return false;
    settings->text_speed = text_speed;
    settings->auto_speed = auto_speed;
    settings->font_size = font_size;
    settings->auto_enabled = auto_enabled;
    return true;
}

bool ginka_store_save_settings(const ginka_store_t *store, const ginka_settings_t *settings)
{
    if (!store || !settings) return false;
    uint8_t data[CFG_BYTES];
    memset(data, 0, sizeof(data));
    memcpy(data + CFG_MAGIC, "GKSG", 4);
    put_u16(data + CFG_VERSION, 1u);
    put_u16(data + CFG_SIZE, CFG_BYTES);
    data[CFG_TEXT_SPEED] = settings->text_speed;
    data[CFG_AUTO_SPEED] = settings->auto_speed;
    data[CFG_FONT_SIZE] = settings->font_size;
    data[CFG_AUTO_ENABLED] = settings->auto_enabled;
    put_u32(data + CFG_CRC, get_crc(data, CFG_CRC));
    return write_verified(store, "cfg", "cfgt", data, sizeof(data));
}

bool ginka_store_load_progress(const ginka_store_t *store, uint32_t *progress)
{
    if (!store || !store->read || !progress) return false;
    uint8_t data[PRG_BYTES];
    size_t len = 0;
    if (!store->read(store->ctx, "prg", data, sizeof(data), &len) || len != PRG_BYTES) return false;
    if (memcmp(data + PRG_MAGIC, "GKPG", 4) != 0) return false;
    if (data[PRG_VERSION] != 1u || data[PRG_VERSION + 1] != 0u) return false;
    if (get_u32(data + PRG_CRC) != get_crc(data, PRG_CRC)) return false;
    uint32_t value = get_u32(data + PRG_VALUE);
    if (value & ~GINKA_PROGRESS_ALL) return false;
    *progress = value;
    return true;
}

bool ginka_store_save_progress(const ginka_store_t *store, uint32_t progress)
{
    if (!store) return false;
    uint8_t data[PRG_BYTES];
    memset(data, 0, sizeof(data));
    memcpy(data + PRG_MAGIC, "GKPG", 4);
    put_u16(data + PRG_VERSION, 1u);
    put_u16(data + PRG_SIZE, PRG_BYTES);
    put_u32(data + PRG_VALUE, progress & GINKA_PROGRESS_ALL);
    put_u32(data + PRG_CRC, get_crc(data, PRG_CRC));
    return write_verified(store, "prg", "prgt", data, sizeof(data));
}
