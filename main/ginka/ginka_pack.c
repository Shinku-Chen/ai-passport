#include "ginka_pack.h"

#include <string.h>

#define H_MAGIC 0u
#define H_VERSION 8u
#define H_HEADER_SIZE 10u
#define H_FLAGS 12u
#define H_PACK_ID 16u
#define H_NODE_COUNT 24u
#define H_FRAME_COUNT 28u
#define H_SPRITE_COUNT 32u
#define H_CHOICE_COUNT 36u
#define H_EFFECT_COUNT 40u
#define H_NEXT_COUNT 44u
#define H_ASSET_COUNT 48u
#define H_FILE_COUNT 52u
#define H_GALLERY_GROUP_COUNT 56u
#define H_GALLERY_VARIANT_COUNT 60u
#define H_CHAPTER_COUNT 64u
#define H_STRING_BYTES 68u
#define H_TEXT_BYTES 72u
#define H_TEXT_OFFSET 80u
#define H_STRING_OFFSET 88u
#define H_NODE_OFFSET 96u
#define H_FRAME_OFFSET 104u
#define H_SPRITE_OFFSET 112u
#define H_CHOICE_OFFSET 120u
#define H_EFFECT_OFFSET 128u
#define H_NEXT_OFFSET 136u
#define H_ASSET_OFFSET 144u
#define H_FILE_OFFSET 152u
#define H_GALLERY_OFFSET 160u
#define H_VARIANT_OFFSET 168u
#define H_CHAPTER_OFFSET 176u
#define H_DATA_OFFSET 184u
#define H_TOTAL_SIZE 192u
#define H_CRC 200u
#define H_DESIGN_W 208u
#define H_DESIGN_H 212u
#define H_VIEW_W 216u
#define H_VIEW_H 220u
#define H_SOURCE_FLAGS 224u
#define H_INITIAL_NODE 228u
#define H_START_NODE 232u
#define H_NEXT_NODE 236u
#define H_AFTER_NODE 240u
#define H_NEXT_REQUIRES 244u
#define H_AFTER_REQUIRES 248u

#define NODE_REC 80u
#define FRAME_REC 24u
#define SPRITE_REC 12u
#define CHOICE_REC 24u
#define EFFECT_REC 8u
#define NEXT_REC 16u
#define ASSET_REC 40u
#define FILE_REC 32u
#define GALLERY_GROUP_REC 16u
#define GALLERY_VARIANT_REC 24u
#define CHAPTER_REC 32u

#define N_ID 0u
#define N_TITLE_OFF 8u
#define N_TITLE_LEN 12u
#define N_SOURCE_OFF 16u
#define N_SOURCE_LINE 20u
#define N_ROUTE 24u
#define N_FLAGS 26u
#define N_FIRST_FRAME 28u
#define N_FRAME_COUNT 32u
#define N_FIRST_CHOICE 36u
#define N_CHOICE_COUNT 40u
#define N_FIRST_NEXT 44u
#define N_NEXT_COUNT 48u
#define N_COMPLETE 52u
#define N_CHAPTER 56u

#define F_TEXT_OFF 0u
#define F_TEXT_LEN 4u
#define F_SPEAKER_OFF 8u
#define F_SPEAKER_LEN 12u
#define F_BG 14u
#define F_SPRITE_FIRST 16u
#define F_SPRITE_COUNT 20u
#define F_FLAGS 22u

#define S_ASSET 0u
#define S_X 4u
#define S_Y 6u
#define S_OP 8u

#define C_TEXT_OFF 0u
#define C_TEXT_LEN 4u
#define C_TARGET 8u
#define C_FIRST_EFFECT 12u
#define C_EFFECT_COUNT 16u

#define E_KIND 0u
#define E_VALUE 4u

#define X_TARGET 0u
#define X_OP 4u
#define X_RHS 8u

#define A_ID 0u
#define A_FILE 8u
#define A_DESIGN_W 12u
#define A_DESIGN_H 14u
#define A_PATCH_FILE 16u
#define A_PATCH_X 20u
#define A_PATCH_Y 22u
#define A_PATCH_W 24u
#define A_PATCH_H 26u
#define A_ATLAS_W 28u
#define A_ATLAS_H 30u
#define A_ATLAS_LEFT 32u
#define A_ATLAS_TOP 34u
#define A_KIND 36u

#define FL_OFFSET 0u
#define FL_SIZE 8u
#define FL_CRC 12u
#define FL_WIDTH 16u
#define FL_HEIGHT 18u
#define FL_FORMAT 20u
#define FL_FLAGS 21u

#define G_NAME_OFF 0u
#define G_NAME_LEN 4u
#define G_FIRST_VARIANT 8u
#define G_VARIANT_COUNT 12u

#define V_ASSET 0u
#define V_LABEL_OFF 4u
#define V_LABEL_LEN 8u
#define V_FLAG_OFF 12u
#define V_FLAG_LEN 16u

#define CH_NODE_HASH 0u
#define CH_TITLE_OFF 8u
#define CH_TITLE_LEN 12u
#define CH_SCRIPT_OFF 16u
#define CH_SCRIPT_LEN 20u
#define CH_ROUTE 24u

static uint32_t s_crc_table[256];
static bool s_crc_ready;

uint16_t ginka_read_u16(const uint8_t *p)
{
    return (uint16_t)p[0] | (uint16_t)((uint16_t)p[1] << 8);
}

uint32_t ginka_read_u32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

uint64_t ginka_read_u64(const uint8_t *p)
{
    return (uint64_t)ginka_read_u32(p) | ((uint64_t)ginka_read_u32(p + 4) << 32);
}

static int16_t read_i16(const uint8_t *p)
{
    return (int16_t)ginka_read_u16(p);
}

uint64_t ginka_hash_id(const char *id)
{
    uint64_t hash = 1469598103934665603ull;
    while (id && *id) {
        hash ^= (uint8_t)*id++;
        hash *= 1099511628211ull;
    }
    return hash;
}

static void crc_init(void)
{
    if (s_crc_ready) return;
    for (uint32_t i = 0; i < 256; ++i) {
        uint32_t c = i;
        for (int k = 0; k < 8; ++k) c = (c & 1u) ? (0xEDB88320u ^ (c >> 1)) : (c >> 1);
        s_crc_table[i] = c;
    }
    s_crc_ready = true;
}

uint32_t ginka_crc32(const uint8_t *data, size_t size)
{
    crc_init();
    uint32_t crc = 0xFFFFFFFFu;
    for (size_t i = 0; i < size; ++i) crc = s_crc_table[(crc ^ data[i]) & 0xFFu] ^ (crc >> 8);
    return ~crc;
}

static uint32_t pack_crc32(const uint8_t *data, uint32_t size)
{
    crc_init();
    uint32_t crc = 0xFFFFFFFFu;
    for (uint32_t i = 0; i < size; ++i) {
        uint8_t b = (i >= H_CRC && i < H_CRC + 4u) ? 0u : data[i];
        crc = s_crc_table[(crc ^ b) & 0xFFu] ^ (crc >> 8);
    }
    return ~crc;
}

static bool range_ok(uint32_t offset, uint32_t count, uint32_t elem, uint32_t total)
{
    if (count == 0) return offset <= total;
    uint64_t end = (uint64_t)offset + (uint64_t)count * elem;
    return (offset & 3u) == 0u && end <= total;
}

static bool text_ok(const ginka_pack_t *pack, uint32_t off, uint32_t len, const uint8_t *base, uint32_t base_size, const char **out)
{
    if (off > base_size || len > base_size - off) return false;
    if ((uint64_t)off + len >= base_size) return false;
    if (base[off + len] != 0u) return false;
    if (base == pack->strings) {
        if ((uint64_t)off + len + 1u > base_size) return false;
    } else {
        if ((uint64_t)off + len + 1u > base_size) return false;
    }
    if (out) *out = (const char *)(base + off);
    return true;
}

const char *ginka_pack_result_str(ginka_pack_result_t result)
{
    switch (result) {
    case GINKA_PACK_OK: return "ok";
    case GINKA_PACK_ERR_ARGUMENT: return "argument";
    case GINKA_PACK_ERR_TOO_SMALL: return "pack too small";
    case GINKA_PACK_ERR_MAGIC: return "pack magic mismatch";
    case GINKA_PACK_ERR_VERSION: return "pack version mismatch";
    case GINKA_PACK_ERR_HEADER: return "pack header invalid";
    case GINKA_PACK_ERR_SIZE: return "pack size invalid";
    case GINKA_PACK_ERR_CRC: return "pack crc mismatch";
    case GINKA_PACK_ERR_COUNT: return "pack count invalid";
    case GINKA_PACK_ERR_OFFSET: return "pack table offset invalid";
    case GINKA_PACK_ERR_NODE: return "pack node invalid";
    case GINKA_PACK_ERR_FRAME: return "pack frame invalid";
    case GINKA_PACK_ERR_ASSET: return "pack asset invalid";
    case GINKA_PACK_ERR_FILE: return "pack file invalid";
    case GINKA_PACK_ERR_CHOICE: return "pack choice invalid";
    case GINKA_PACK_ERR_NEXT: return "pack next edge invalid";
    case GINKA_PACK_ERR_GALLERY: return "pack gallery invalid";
    case GINKA_PACK_ERR_CHAPTER: return "pack chapter invalid";
    case GINKA_PACK_ERR_STRING: return "pack string invalid";
    case GINKA_PACK_ERR_TEXT: return "pack text invalid";
    default: return "pack error";
    }
}

static bool cstr_ok(const ginka_pack_t *pack, uint32_t off, const char **out);

bool ginka_pack_get_node(const ginka_pack_t *pack, uint32_t index, ginka_node_t *out)
{
    if (!pack || !out || index >= pack->node_count) return false;
    const uint8_t *p = pack->nodes + (size_t)index * NODE_REC;
    const char *title = NULL, *source = NULL;
    if (!text_ok(pack, ginka_read_u32(p + N_TITLE_OFF), ginka_read_u32(p + N_TITLE_LEN), pack->strings, pack->strings_size, &title)) return false;
    if (!cstr_ok(pack, ginka_read_u32(p + N_SOURCE_OFF), &source)) return false;
    out->id_hash = ginka_read_u64(p + N_ID);
    out->title = title;
    out->source = source;
    out->route = ginka_read_u16(p + N_ROUTE);
    out->flags = ginka_read_u16(p + N_FLAGS);
    out->first_frame = ginka_read_u32(p + N_FIRST_FRAME);
    out->frame_count = ginka_read_u32(p + N_FRAME_COUNT);
    out->first_choice = ginka_read_u32(p + N_FIRST_CHOICE);
    out->choice_count = ginka_read_u32(p + N_CHOICE_COUNT);
    out->first_next = ginka_read_u32(p + N_FIRST_NEXT);
    out->next_count = ginka_read_u32(p + N_NEXT_COUNT);
    out->complete_mask = ginka_read_u32(p + N_COMPLETE);
    out->chapter_index = ginka_read_u32(p + N_CHAPTER);
    return true;
}

static bool cstr_ok(const ginka_pack_t *pack, uint32_t off, const char **out)
{
    if (!pack || off >= pack->strings_size) return false;
    uint32_t end = off;
    while (end < pack->strings_size && pack->strings[end] != 0u) ++end;
    if (end >= pack->strings_size) return false;
    if (out) *out = (const char *)(pack->strings + off);
    return true;
}

bool ginka_pack_get_frame(const ginka_pack_t *pack, uint32_t index, ginka_frame_t *out)
{
    if (!pack || !out || index >= pack->frame_count) return false;
    const uint8_t *p = pack->frames + (size_t)index * FRAME_REC;
    const char *text = NULL, *speaker = NULL;
    if (!text_ok(pack, ginka_read_u32(p + F_TEXT_OFF), ginka_read_u32(p + F_TEXT_LEN), pack->text, pack->text_size, &text)) return false;
    if (!text_ok(pack, ginka_read_u32(p + F_SPEAKER_OFF), ginka_read_u16(p + F_SPEAKER_LEN), pack->strings, pack->strings_size, &speaker)) return false;
    uint16_t bg = ginka_read_u16(p + F_BG);
    out->text = text;
    out->text_len = ginka_read_u32(p + F_TEXT_LEN);
    out->speaker = speaker;
    out->speaker_len = ginka_read_u16(p + F_SPEAKER_LEN);
    out->bg_asset = bg ? (uint32_t)(bg - 1u) : GINKA_PACK_NO_ASSET;
    out->sprite_first = ginka_read_u32(p + F_SPRITE_FIRST);
    out->sprite_count = ginka_read_u16(p + F_SPRITE_COUNT);
    out->flags = ginka_read_u16(p + F_FLAGS);
    return true;
}

bool ginka_pack_get_sprite(const ginka_pack_t *pack, uint32_t index, ginka_sprite_t *out)
{
    if (!pack || !out || index >= pack->sprite_count) return false;
    const uint8_t *p = pack->sprites + (size_t)index * SPRITE_REC;
    uint32_t asset = ginka_read_u32(p + S_ASSET);
    if (asset == 0u || asset > pack->asset_count) return false;
    out->asset = asset - 1u;
    out->x = read_i16(p + S_X);
    out->y = read_i16(p + S_Y);
    out->opacity = p[S_OP];
    return true;
}

bool ginka_pack_get_asset(const ginka_pack_t *pack, uint32_t index, ginka_asset_t *out)
{
    if (!pack || !out || index >= pack->asset_count) return false;
    const uint8_t *p = pack->assets + (size_t)index * ASSET_REC;
    uint32_t patch = ginka_read_u32(p + A_PATCH_FILE);
    out->id_hash = ginka_read_u64(p + A_ID);
    out->file_index = ginka_read_u32(p + A_FILE);
    out->design_w = ginka_read_u16(p + A_DESIGN_W);
    out->design_h = ginka_read_u16(p + A_DESIGN_H);
    out->patch_file = patch ? patch - 1u : GINKA_PACK_NO_ASSET;
    out->patch_x = ginka_read_u16(p + A_PATCH_X);
    out->patch_y = ginka_read_u16(p + A_PATCH_Y);
    out->patch_w = ginka_read_u16(p + A_PATCH_W);
    out->patch_h = ginka_read_u16(p + A_PATCH_H);
    out->atlas_w = ginka_read_u16(p + A_ATLAS_W);
    out->atlas_h = ginka_read_u16(p + A_ATLAS_H);
    out->atlas_left = ginka_read_u16(p + A_ATLAS_LEFT);
    out->atlas_top = ginka_read_u16(p + A_ATLAS_TOP);
    out->kind = p[A_KIND];
    return true;
}

bool ginka_pack_get_file(const ginka_pack_t *pack, uint32_t index, ginka_file_t *out)
{
    if (!pack || !out || index >= pack->file_count) return false;
    const uint8_t *p = pack->files + (size_t)index * FILE_REC;
    uint64_t offset = ginka_read_u64(p + FL_OFFSET);
    uint32_t size = ginka_read_u32(p + FL_SIZE);
    if (offset > pack->total_size || size > pack->total_size - offset) return false;
    out->data = pack->data + offset;
    out->size = size;
    out->crc32 = ginka_read_u32(p + FL_CRC);
    out->width = ginka_read_u16(p + FL_WIDTH);
    out->height = ginka_read_u16(p + FL_HEIGHT);
    out->format = p[FL_FORMAT];
    out->flags = p[FL_FLAGS];
    return true;
}

bool ginka_pack_get_choice(const ginka_pack_t *pack, uint32_t index, ginka_choice_t *out)
{
    if (!pack || !out || index >= pack->choice_count) return false;
    const uint8_t *p = pack->choices + (size_t)index * CHOICE_REC;
    const char *text = NULL;
    if (!text_ok(pack, ginka_read_u32(p + C_TEXT_OFF), ginka_read_u32(p + C_TEXT_LEN), pack->text, pack->text_size, &text)) return false;
    out->text = text;
    out->text_len = ginka_read_u32(p + C_TEXT_LEN);
    out->target_node = ginka_read_u32(p + C_TARGET);
    out->first_effect = ginka_read_u32(p + C_FIRST_EFFECT);
    out->effect_count = ginka_read_u32(p + C_EFFECT_COUNT);
    return true;
}

bool ginka_pack_get_effect(const ginka_pack_t *pack, uint32_t index, ginka_effect_t *out)
{
    if (!pack || !out || index >= pack->effect_count) return false;
    const uint8_t *p = pack->effects + (size_t)index * EFFECT_REC;
    out->kind = p[E_KIND];
    out->value = (int32_t)ginka_read_u32(p + E_VALUE);
    return true;
}

bool ginka_pack_get_next(const ginka_pack_t *pack, uint32_t index, ginka_next_t *out)
{
    if (!pack || !out || index >= pack->next_count) return false;
    const uint8_t *p = pack->nexts + (size_t)index * NEXT_REC;
    out->target_node = ginka_read_u32(p + X_TARGET);
    out->op = p[X_OP];
    out->rhs = (int32_t)ginka_read_u32(p + X_RHS);
    return true;
}

bool ginka_pack_get_gallery_group(const ginka_pack_t *pack, uint32_t index, ginka_gallery_group_t *out)
{
    if (!pack || !out || index >= pack->gallery_group_count) return false;
    const uint8_t *p = pack->gallery_groups + (size_t)index * GALLERY_GROUP_REC;
    const char *name = NULL;
    if (!text_ok(pack, ginka_read_u32(p + G_NAME_OFF), ginka_read_u32(p + G_NAME_LEN), pack->strings, pack->strings_size, &name)) return false;
    out->name = name;
    out->first_variant = ginka_read_u32(p + G_FIRST_VARIANT);
    out->variant_count = ginka_read_u32(p + G_VARIANT_COUNT);
    return true;
}

bool ginka_pack_get_gallery_variant(const ginka_pack_t *pack, uint32_t index, ginka_gallery_variant_t *out)
{
    if (!pack || !out || index >= pack->gallery_variant_count) return false;
    const uint8_t *p = pack->gallery_variants + (size_t)index * GALLERY_VARIANT_REC;
    uint32_t asset = ginka_read_u32(p + V_ASSET);
    if (asset == 0u || asset > pack->asset_count) return false;
    const char *label = NULL, *flag = NULL;
    if (!text_ok(pack, ginka_read_u32(p + V_LABEL_OFF), ginka_read_u32(p + V_LABEL_LEN), pack->strings, pack->strings_size, &label)) return false;
    if (!text_ok(pack, ginka_read_u32(p + V_FLAG_OFF), ginka_read_u32(p + V_FLAG_LEN), pack->strings, pack->strings_size, &flag)) return false;
    out->asset = asset - 1u;
    out->label = label;
    out->flag = flag;
    return true;
}

bool ginka_pack_get_chapter(const ginka_pack_t *pack, uint32_t index, ginka_chapter_t *out)
{
    if (!pack || !out || index >= pack->chapter_count) return false;
    const uint8_t *p = pack->chapters + (size_t)index * CHAPTER_REC;
    const char *title = NULL, *script = NULL;
    if (!text_ok(pack, ginka_read_u32(p + CH_TITLE_OFF), ginka_read_u32(p + CH_TITLE_LEN), pack->strings, pack->strings_size, &title)) return false;
    if (!text_ok(pack, ginka_read_u32(p + CH_SCRIPT_OFF), ginka_read_u32(p + CH_SCRIPT_LEN), pack->strings, pack->strings_size, &script)) return false;
    out->node_hash = ginka_read_u64(p + CH_NODE_HASH);
    out->title = title;
    out->script = script;
    out->route = p[CH_ROUTE];
    return true;
}

int32_t ginka_pack_find_node(const ginka_pack_t *pack, uint64_t id_hash)
{
    if (!pack) return -1;
    for (uint32_t i = 0; i < pack->node_count; ++i) {
        if (ginka_read_u64(pack->nodes + (size_t)i * NODE_REC + N_ID) == id_hash) return (int32_t)i;
    }
    return -1;
}

int32_t ginka_pack_find_asset(const ginka_pack_t *pack, uint64_t id_hash)
{
    if (!pack) return -1;
    uint32_t lo = 0, hi = pack->asset_count;
    while (lo < hi) {
        uint32_t mid = lo + (hi - lo) / 2u;
        uint64_t value = ginka_read_u64(pack->assets + (size_t)mid * ASSET_REC + A_ID);
        if (value == id_hash) return (int32_t)mid;
        if (value < id_hash) lo = mid + 1u;
        else hi = mid;
    }
    return -1;
}

int32_t ginka_pack_find_chapter_by_node(const ginka_pack_t *pack, uint64_t node_hash)
{
    if (!pack) return -1;
    for (uint32_t i = 0; i < pack->chapter_count; ++i) {
        if (ginka_read_u64(pack->chapters + (size_t)i * CHAPTER_REC + CH_NODE_HASH) == node_hash) return (int32_t)i;
    }
    return -1;
}


static bool cstr_ok(const ginka_pack_t *pack, uint32_t off, const char **out);

ginka_pack_result_t ginka_pack_open(ginka_pack_t *pack, const uint8_t *data, size_t size)
{
    if (!pack || !data) return GINKA_PACK_ERR_ARGUMENT;
    memset(pack, 0, sizeof(*pack));
    if (size < GINKA_PACK_HEADER_SIZE) return GINKA_PACK_ERR_TOO_SMALL;
    if (memcmp(data + H_MAGIC, GINKA_PACK_MAGIC, 8) != 0) return GINKA_PACK_ERR_MAGIC;
    if (ginka_read_u16(data + H_VERSION) != GINKA_PACK_VERSION) return GINKA_PACK_ERR_VERSION;
    if (ginka_read_u16(data + H_HEADER_SIZE) != GINKA_PACK_HEADER_SIZE) return GINKA_PACK_ERR_HEADER;

    uint32_t total = ginka_read_u32(data + H_TOTAL_SIZE);
    if (total < GINKA_PACK_HEADER_SIZE || total > size) return GINKA_PACK_ERR_SIZE;
    if (pack_crc32(data, total) != ginka_read_u32(data + H_CRC)) return GINKA_PACK_ERR_CRC;

    pack->data = data;
    pack->size = size;
    pack->total_size = total;
    pack->pack_id = ginka_read_u64(data + H_PACK_ID);
    pack->node_count = ginka_read_u32(data + H_NODE_COUNT);
    pack->frame_count = ginka_read_u32(data + H_FRAME_COUNT);
    pack->sprite_count = ginka_read_u32(data + H_SPRITE_COUNT);
    pack->choice_count = ginka_read_u32(data + H_CHOICE_COUNT);
    pack->effect_count = ginka_read_u32(data + H_EFFECT_COUNT);
    pack->next_count = ginka_read_u32(data + H_NEXT_COUNT);
    pack->asset_count = ginka_read_u32(data + H_ASSET_COUNT);
    pack->file_count = ginka_read_u32(data + H_FILE_COUNT);
    pack->gallery_group_count = ginka_read_u32(data + H_GALLERY_GROUP_COUNT);
    pack->gallery_variant_count = ginka_read_u32(data + H_GALLERY_VARIANT_COUNT);
    pack->chapter_count = ginka_read_u32(data + H_CHAPTER_COUNT);
    pack->strings_size = ginka_read_u32(data + H_STRING_BYTES);
    pack->text_size = ginka_read_u32(data + H_TEXT_BYTES);

    if (pack->node_count == 0u || pack->node_count > 4096u ||
        pack->frame_count > 200000u || pack->sprite_count > 600000u ||
        pack->choice_count > 8192u || pack->effect_count > 65536u || pack->next_count > 8192u ||
        pack->asset_count > 32768u || pack->file_count > 32768u ||
        pack->gallery_group_count > 2048u || pack->gallery_variant_count > 8192u ||
        pack->chapter_count > 2048u) return GINKA_PACK_ERR_COUNT;

    uint64_t text_off = ginka_read_u64(data + H_TEXT_OFFSET);
    uint64_t string_off = ginka_read_u64(data + H_STRING_OFFSET);
    uint64_t node_off = ginka_read_u64(data + H_NODE_OFFSET);
    uint64_t frame_off = ginka_read_u64(data + H_FRAME_OFFSET);
    uint64_t sprite_off = ginka_read_u64(data + H_SPRITE_OFFSET);
    uint64_t choice_off = ginka_read_u64(data + H_CHOICE_OFFSET);
    uint64_t effect_off = ginka_read_u64(data + H_EFFECT_OFFSET);
    uint64_t next_off = ginka_read_u64(data + H_NEXT_OFFSET);
    uint64_t asset_off = ginka_read_u64(data + H_ASSET_OFFSET);
    uint64_t file_off = ginka_read_u64(data + H_FILE_OFFSET);
    uint64_t gallery_off = ginka_read_u64(data + H_GALLERY_OFFSET);
    uint64_t variant_off = ginka_read_u64(data + H_VARIANT_OFFSET);
    uint64_t chapter_off = ginka_read_u64(data + H_CHAPTER_OFFSET);
    uint64_t data_off = ginka_read_u64(data + H_DATA_OFFSET);

    if (text_off > total || pack->text_size > total - text_off ||
        string_off > total || pack->strings_size > total - string_off ||
        data_off > total) return GINKA_PACK_ERR_OFFSET;
    if (!range_ok((uint32_t)node_off, pack->node_count, NODE_REC, total) ||
        !range_ok((uint32_t)frame_off, pack->frame_count, FRAME_REC, total) ||
        !range_ok((uint32_t)sprite_off, pack->sprite_count, SPRITE_REC, total) ||
        !range_ok((uint32_t)choice_off, pack->choice_count, CHOICE_REC, total) ||
        !range_ok((uint32_t)effect_off, pack->effect_count, EFFECT_REC, total) ||
        !range_ok((uint32_t)next_off, pack->next_count, NEXT_REC, total) ||
        !range_ok((uint32_t)asset_off, pack->asset_count, ASSET_REC, total) ||
        !range_ok((uint32_t)file_off, pack->file_count, FILE_REC, total) ||
        !range_ok((uint32_t)gallery_off, pack->gallery_group_count, GALLERY_GROUP_REC, total) ||
        !range_ok((uint32_t)variant_off, pack->gallery_variant_count, GALLERY_VARIANT_REC, total) ||
        !range_ok((uint32_t)chapter_off, pack->chapter_count, CHAPTER_REC, total)) {
        return GINKA_PACK_ERR_OFFSET;
    }

    pack->text = data + text_off;
    pack->strings = data + string_off;
    pack->nodes = data + node_off;
    pack->frames = data + frame_off;
    pack->sprites = data + sprite_off;
    pack->choices = data + choice_off;
    pack->effects = data + effect_off;
    pack->nexts = data + next_off;
    pack->assets = data + asset_off;
    pack->files = data + file_off;
    pack->gallery_groups = data + gallery_off;
    pack->gallery_variants = data + variant_off;
    pack->chapters = data + chapter_off;

    pack->design_w = ginka_read_u32(data + H_DESIGN_W);
    pack->design_h = ginka_read_u32(data + H_DESIGN_H);
    pack->view_w = ginka_read_u32(data + H_VIEW_W);
    pack->view_h = ginka_read_u32(data + H_VIEW_H);
    pack->source_flags = ginka_read_u32(data + H_SOURCE_FLAGS);
    pack->initial_node = ginka_read_u32(data + H_INITIAL_NODE);
    pack->start_node = ginka_read_u32(data + H_START_NODE);
    pack->next_node = ginka_read_u32(data + H_NEXT_NODE);
    pack->after_node = ginka_read_u32(data + H_AFTER_NODE);
    pack->next_requires = ginka_read_u32(data + H_NEXT_REQUIRES);
    pack->after_requires = ginka_read_u32(data + H_AFTER_REQUIRES);
    if (pack->design_w == 0u || pack->design_h == 0u || pack->view_w == 0u || pack->view_h == 0u) return GINKA_PACK_ERR_HEADER;
    if (pack->initial_node >= pack->node_count || pack->start_node >= pack->node_count ||
        pack->next_node >= pack->node_count || pack->after_node >= pack->node_count) return GINKA_PACK_ERR_NODE;

    for (uint32_t i = 0; i < pack->node_count; ++i) {
        const uint8_t *p = pack->nodes + (size_t)i * NODE_REC;
        const char *tmp = NULL;
        if (!text_ok(pack, ginka_read_u32(p + N_TITLE_OFF), ginka_read_u32(p + N_TITLE_LEN), pack->strings, pack->strings_size, &tmp)) return GINKA_PACK_ERR_STRING;
        if (!cstr_ok(pack, ginka_read_u32(p + N_SOURCE_OFF), &tmp)) return GINKA_PACK_ERR_STRING;
        uint32_t first = ginka_read_u32(p + N_FIRST_FRAME);
        uint32_t count = ginka_read_u32(p + N_FRAME_COUNT);
        if (first > pack->frame_count || count > pack->frame_count - first) return GINKA_PACK_ERR_NODE;
        first = ginka_read_u32(p + N_FIRST_CHOICE);
        count = ginka_read_u32(p + N_CHOICE_COUNT);
        if (first > pack->choice_count || count > pack->choice_count - first) return GINKA_PACK_ERR_NODE;
        first = ginka_read_u32(p + N_FIRST_NEXT);
        count = ginka_read_u32(p + N_NEXT_COUNT);
        if (first > pack->next_count || count > pack->next_count - first) return GINKA_PACK_ERR_NODE;
        uint16_t route = ginka_read_u16(p + N_ROUTE);
        if (route > GINKA_ROUTE_SYSTEM) return GINKA_PACK_ERR_NODE;
        uint32_t complete = ginka_read_u32(p + N_COMPLETE);
        if (complete & ~GINKA_PROGRESS_ALL) return GINKA_PACK_ERR_NODE;
        uint32_t chapter = ginka_read_u32(p + N_CHAPTER);
        if (chapter != GINKA_PACK_NO_INDEX && chapter >= pack->chapter_count) return GINKA_PACK_ERR_NODE;
    }




    for (uint32_t i = 0; i < pack->frame_count; ++i) {
        const uint8_t *p = pack->frames + (size_t)i * FRAME_REC;
        const char *tmp = NULL;
        if (!text_ok(pack, ginka_read_u32(p + F_TEXT_OFF), ginka_read_u32(p + F_TEXT_LEN), pack->text, pack->text_size, &tmp)) return GINKA_PACK_ERR_TEXT;
        if (!text_ok(pack, ginka_read_u32(p + F_SPEAKER_OFF), ginka_read_u16(p + F_SPEAKER_LEN), pack->strings, pack->strings_size, &tmp)) return GINKA_PACK_ERR_STRING;
        uint16_t bg = ginka_read_u16(p + F_BG);
        if (bg != 0u && bg > pack->asset_count) return GINKA_PACK_ERR_ASSET;
        uint32_t sprite_first = ginka_read_u32(p + F_SPRITE_FIRST);
        uint16_t sprite_count = ginka_read_u16(p + F_SPRITE_COUNT);
        if (sprite_first > pack->sprite_count || sprite_count > pack->sprite_count - sprite_first) return GINKA_PACK_ERR_FRAME;
    }

    for (uint32_t i = 0; i < pack->sprite_count; ++i) {
        const uint8_t *p = pack->sprites + (size_t)i * SPRITE_REC;
        uint32_t asset = ginka_read_u32(p + S_ASSET);
        if (asset == 0u || asset > pack->asset_count) return GINKA_PACK_ERR_ASSET;
    }

    for (uint32_t i = 0; i < pack->choice_count; ++i) {
        const uint8_t *p = pack->choices + (size_t)i * CHOICE_REC;
        const char *tmp = NULL;
        if (!text_ok(pack, ginka_read_u32(p + C_TEXT_OFF), ginka_read_u32(p + C_TEXT_LEN), pack->text, pack->text_size, &tmp)) return GINKA_PACK_ERR_TEXT;
        if (ginka_read_u32(p + C_TARGET) >= pack->node_count) return GINKA_PACK_ERR_CHOICE;
        uint32_t first = ginka_read_u32(p + C_FIRST_EFFECT);
        uint32_t count = ginka_read_u32(p + C_EFFECT_COUNT);
        if (first > pack->effect_count || count > pack->effect_count - first) return GINKA_PACK_ERR_CHOICE;
    }

    for (uint32_t i = 0; i < pack->effect_count; ++i) {
        const uint8_t *p = pack->effects + (size_t)i * EFFECT_REC;
        if (p[E_KIND] > GINKA_EFFECT_ADD) return GINKA_PACK_ERR_CHOICE;
    }

    for (uint32_t i = 0; i < pack->next_count; ++i) {
        const uint8_t *p = pack->nexts + (size_t)i * NEXT_REC;
        if (ginka_read_u32(p + X_TARGET) >= pack->node_count) return GINKA_PACK_ERR_NEXT;
        if (p[X_OP] > GINKA_WHEN_LT) return GINKA_PACK_ERR_NEXT;
    }

    uint64_t previous = 0;
    for (uint32_t i = 0; i < pack->asset_count; ++i) {
        const uint8_t *p = pack->assets + (size_t)i * ASSET_REC;
        uint64_t id = ginka_read_u64(p + A_ID);
        if (i > 0 && id < previous) return GINKA_PACK_ERR_ASSET;
        previous = id;
        if (ginka_read_u32(p + A_FILE) >= pack->file_count) return GINKA_PACK_ERR_ASSET;
        uint32_t patch = ginka_read_u32(p + A_PATCH_FILE);
        if (patch != 0u && patch > pack->file_count) return GINKA_PACK_ERR_ASSET;
        if (p[A_KIND] > GINKA_ASSET_UI) return GINKA_PACK_ERR_ASSET;
    }

    for (uint32_t i = 0; i < pack->file_count; ++i) {
        const uint8_t *p = pack->files + (size_t)i * FILE_REC;
        uint64_t offset = ginka_read_u64(p + FL_OFFSET);
        uint32_t file_size = ginka_read_u32(p + FL_SIZE);
        if (offset > total || file_size > total - offset) return GINKA_PACK_ERR_FILE;
        if (p[FL_FORMAT] > GINKA_FILE_BGRA8888) return GINKA_PACK_ERR_FILE;
        if (p[FL_FORMAT] == GINKA_FILE_BGRA8888) {
            const uint32_t w = ginka_read_u16(p + FL_WIDTH);
            const uint32_t h = ginka_read_u16(p + FL_HEIGHT);
            if (w == 0 || h == 0 || w > UINT16_MAX / 4u ||
                h > total / (w * 4u) || file_size != w * h * 4u ||
                (uintptr_t)(data + offset) % 4u != 0) return GINKA_PACK_ERR_FILE;
        }
    }

    for (uint32_t i = 0; i < pack->gallery_group_count; ++i) {
        const uint8_t *p = pack->gallery_groups + (size_t)i * GALLERY_GROUP_REC;
        const char *tmp = NULL;
        if (!text_ok(pack, ginka_read_u32(p + G_NAME_OFF), ginka_read_u32(p + G_NAME_LEN), pack->strings, pack->strings_size, &tmp)) return GINKA_PACK_ERR_GALLERY;
        uint32_t first = ginka_read_u32(p + G_FIRST_VARIANT);
        uint32_t count = ginka_read_u32(p + G_VARIANT_COUNT);
        if (first > pack->gallery_variant_count || count > pack->gallery_variant_count - first) return GINKA_PACK_ERR_GALLERY;
    }

    for (uint32_t i = 0; i < pack->gallery_variant_count; ++i) {
        const uint8_t *p = pack->gallery_variants + (size_t)i * GALLERY_VARIANT_REC;
        uint32_t asset = ginka_read_u32(p + V_ASSET);
        if (asset == 0u || asset > pack->asset_count) return GINKA_PACK_ERR_GALLERY;
        const char *tmp = NULL;
        if (!text_ok(pack, ginka_read_u32(p + V_LABEL_OFF), ginka_read_u32(p + V_LABEL_LEN), pack->strings, pack->strings_size, &tmp)) return GINKA_PACK_ERR_GALLERY;
        if (!text_ok(pack, ginka_read_u32(p + V_FLAG_OFF), ginka_read_u32(p + V_FLAG_LEN), pack->strings, pack->strings_size, &tmp)) return GINKA_PACK_ERR_GALLERY;
    }

    for (uint32_t i = 0; i < pack->chapter_count; ++i) {
        const uint8_t *p = pack->chapters + (size_t)i * CHAPTER_REC;
        const char *tmp = NULL;
        if (!text_ok(pack, ginka_read_u32(p + CH_TITLE_OFF), ginka_read_u32(p + CH_TITLE_LEN), pack->strings, pack->strings_size, &tmp)) return GINKA_PACK_ERR_CHAPTER;
        if (!text_ok(pack, ginka_read_u32(p + CH_SCRIPT_OFF), ginka_read_u32(p + CH_SCRIPT_LEN), pack->strings, pack->strings_size, &tmp)) return GINKA_PACK_ERR_CHAPTER;
        if (p[CH_ROUTE] > GINKA_ROUTE_SYSTEM) return GINKA_PACK_ERR_CHAPTER;
    }

    return GINKA_PACK_OK;
}
