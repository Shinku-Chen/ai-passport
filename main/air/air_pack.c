// main/air/air_pack.c -- HMPK01 validation and read-only accessors.
#include "air_pack.h"

#include <string.h>

static bool section_ok(const air_pack_t *pack, const air_pack_section_t *sec, uint32_t elem)
{
    if (sec->offset > pack->size || sec->size > pack->size - sec->offset) return false;
    if (elem && (sec->count > 0xFFFFFFFFu / elem || sec->size != sec->count * elem)) return false;
    return true;
}

static uint16_t rd16(const uint8_t *p)
{
    return (uint16_t)(p[0] | ((uint16_t)p[1] << 8));
}

static uint32_t rd32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) |
           ((uint32_t)p[3] << 24);
}

static uint32_t code_at(const air_pack_t *pack, uint32_t index)
{
    if (!pack || !pack->text || index >= pack->meta.text_codes) return 0;
    const uint8_t *p = pack->text + (size_t)index * 3u / 2u;
    if ((index & 1u) == 0) return ((uint32_t)p[0] << 4) | (p[1] >> 4);
    return ((uint32_t)(p[0] & 0x0F) << 8) | p[1];
}

bool air_pack_open(air_pack_t *pack, const uint8_t *data, uint32_t size, const char **err)
{
    const char *ignored;
    if (!err) err = &ignored;
    *err = NULL;
    if (!pack || !data) { *err = "null"; return false; }
    if (size < AIR_PACK_HEADER_SIZE) { *err = "short header"; return false; }
    memset(pack, 0, sizeof(*pack));
    pack->blob = data;
    pack->size = size;

    const air_pack_header_t *h = (const air_pack_header_t *)data;
    if (memcmp(h->magic, AIR_PACK_MAGIC, AIR_PACK_MAGIC_LEN) != 0) { *err = "magic"; return false; }
    if (h->version != AIR_PACK_VERSION) { *err = "version"; return false; }
    if (h->total_size != size) { *err = "size"; return false; }
    if (h->section_count != AIR_SEC_COUNT) { *err = "section count"; return false; }
    const uint32_t table_bytes = (uint32_t)h->section_count * AIR_PACK_SECTION_SIZE;
    if (table_bytes > size - AIR_PACK_HEADER_SIZE) { *err = "table"; return false; }
    const air_pack_section_t *s = (const air_pack_section_t *)(data + AIR_PACK_HEADER_SIZE);

    if (!section_ok(pack, &s[AIR_SEC_META], sizeof(air_pack_meta_t)) ||
        s[AIR_SEC_META].count != 1 || s[AIR_SEC_META].size != sizeof(air_pack_meta_t)) {
        *err = "meta"; return false;
    }
    memcpy(&pack->meta, data + s[AIR_SEC_META].offset, sizeof(pack->meta));
    const air_pack_meta_t *m = &pack->meta;

    if (m->flag_count > AIR_FLAG_MAX) { *err = "flag count"; return false; }
    if (m->chartab_count == 0 || m->chartab_count > 4095) { *err = "chartab"; return false; }
    if (m->text_codes == 0) { *err = "text"; return false; }
    if (!section_ok(pack, &s[AIR_SEC_CHARTAB], 2) || s[AIR_SEC_CHARTAB].count != m->chartab_count) {
        *err = "chartab size"; return false;
    }
    if (s[AIR_SEC_TEXT].size != (m->text_codes * 3u + 1u) / 2u) { *err = "text size"; return false; }
    if (!section_ok(pack, &s[AIR_SEC_NODE], AIR_NODE_BYTES) || s[AIR_SEC_NODE].count != m->node_count) {
        *err = "node"; return false;
    }
    if (!section_ok(pack, &s[AIR_SEC_NODE_LABEL], AIR_NODE_LABEL_BYTES) ||
        s[AIR_SEC_NODE_LABEL].count != m->node_count) { *err = "node label"; return false; }
    if (!section_ok(pack, &s[AIR_SEC_FRAME], AIR_FRAME_BYTES) || s[AIR_SEC_FRAME].count != m->frame_count) {
        *err = "frame"; return false;
    }
    if (!section_ok(pack, &s[AIR_SEC_PICTURE], AIR_VISDELTA_BYTES) ||
        s[AIR_SEC_PICTURE].count != m->picture_count) { *err = "visdelta"; return false; }
    if (!section_ok(pack, &s[AIR_SEC_SPRITE], AIR_SPRITE_BYTES) || s[AIR_SEC_SPRITE].count != m->sprite_count) {
        *err = "sprite"; return false;
    }
    if (!section_ok(pack, &s[AIR_SEC_EDGE], AIR_EDGE_BYTES) || s[AIR_SEC_EDGE].count != m->edge_count) {
        *err = "edge"; return false;
    }
    if (!section_ok(pack, &s[AIR_SEC_COND], AIR_COND_BYTES) || s[AIR_SEC_COND].count != m->cond_count) {
        *err = "cond"; return false;
    }
    if (!section_ok(pack, &s[AIR_SEC_CHOICE], AIR_CHOICE_BYTES) || s[AIR_SEC_CHOICE].count != m->choice_count) {
        *err = "choice"; return false;
    }
    if (!section_ok(pack, &s[AIR_SEC_SET], AIR_SET_BYTES) || s[AIR_SEC_SET].count != m->set_count) {
        *err = "set"; return false;
    }
    if (!section_ok(pack, &s[AIR_SEC_FLAG], AIR_FLAG_BYTES) || s[AIR_SEC_FLAG].count != m->flag_count) {
        *err = "flag"; return false;
    }
    if (!section_ok(pack, &s[AIR_SEC_CHAPTER], AIR_CHAPTER_BYTES) ||
        s[AIR_SEC_CHAPTER].count != m->chapter_count) { *err = "chapter"; return false; }
    if (!section_ok(pack, &s[AIR_SEC_ROUTE], AIR_ROUTE_BYTES) || s[AIR_SEC_ROUTE].count != m->route_count) {
        *err = "route"; return false;
    }
    if (!section_ok(pack, &s[AIR_SEC_ENDING], AIR_ENDING_BYTES) || s[AIR_SEC_ENDING].count != m->ending_count) {
        *err = "ending"; return false;
    }
    if (!section_ok(pack, &s[AIR_SEC_GALLERY_TAB], AIR_GALLERY_TAB_BYTES) ||
        s[AIR_SEC_GALLERY_TAB].count != m->gallery_tab_count) { *err = "gallery tab"; return false; }
    if (!section_ok(pack, &s[AIR_SEC_GALLERY_GROUP], AIR_GALLERY_GROUP_BYTES) ||
        s[AIR_SEC_GALLERY_GROUP].count != m->gallery_group_count) { *err = "gallery group"; return false; }
    if (!section_ok(pack, &s[AIR_SEC_GALLERY_ITEM], AIR_GALLERY_ITEM_BYTES) ||
        s[AIR_SEC_GALLERY_ITEM].count != m->gallery_item_count) { *err = "gallery item"; return false; }
    if (!section_ok(pack, &s[AIR_SEC_MEMORY], AIR_MEMORY_BYTES) || s[AIR_SEC_MEMORY].count != m->memory_count) {
        *err = "memory"; return false;
    }
    if (!section_ok(pack, &s[AIR_SEC_SPEAKER], 4) || s[AIR_SEC_SPEAKER].count != m->speaker_count) {
        *err = "speaker"; return false;
    }
    if (!section_ok(pack, &s[AIR_SEC_IMAGE], AIR_IMAGE_BYTES) || s[AIR_SEC_IMAGE].count != m->image_count) {
        *err = "image"; return false;
    }
    if (s[AIR_SEC_BLOB].offset > size || s[AIR_SEC_BLOB].size > size - s[AIR_SEC_BLOB].offset) {
        *err = "blob"; return false;
    }
    if (!section_ok(pack, &s[AIR_SEC_AUDIO], AIR_AUDIO_BYTES) || s[AIR_SEC_AUDIO].count != m->audio_count) {
        *err = "audio"; return false;
    }
    if (!section_ok(pack, &s[AIR_SEC_UI], AIR_UI_BYTES) || s[AIR_SEC_UI].count != 1 || s[AIR_SEC_UI].size != AIR_UI_BYTES) {
        *err = "ui"; return false;
    }
    if (!section_ok(pack, &s[AIR_SEC_OP], AIR_OP_BYTES) || s[AIR_SEC_OP].count != 1 || s[AIR_SEC_OP].size != AIR_OP_BYTES) {
        *err = "op"; return false;
    }
    if (!section_ok(pack, &s[AIR_SEC_OPCUE], AIR_OPCUE_BYTES)) { *err = "op cue"; return false; }
    pack->op_cue_count = (uint16_t)s[AIR_SEC_OPCUE].count;

    pack->chartab = data + s[AIR_SEC_CHARTAB].offset;
    pack->text = data + s[AIR_SEC_TEXT].offset;
    pack->nodes = data + s[AIR_SEC_NODE].offset;
    pack->node_labels = data + s[AIR_SEC_NODE_LABEL].offset;
    pack->frames = data + s[AIR_SEC_FRAME].offset;
    pack->pictures = data + s[AIR_SEC_PICTURE].offset;
    pack->sprites = data + s[AIR_SEC_SPRITE].offset;
    pack->edges = data + s[AIR_SEC_EDGE].offset;
    pack->conds = data + s[AIR_SEC_COND].offset;
    pack->choices = data + s[AIR_SEC_CHOICE].offset;
    pack->sets = data + s[AIR_SEC_SET].offset;
    pack->flags = data + s[AIR_SEC_FLAG].offset;
    pack->chapters = data + s[AIR_SEC_CHAPTER].offset;
    pack->routes = data + s[AIR_SEC_ROUTE].offset;
    pack->endings = data + s[AIR_SEC_ENDING].offset;
    pack->gallery_tabs = data + s[AIR_SEC_GALLERY_TAB].offset;
    pack->gallery_groups = data + s[AIR_SEC_GALLERY_GROUP].offset;
    pack->gallery_items = data + s[AIR_SEC_GALLERY_ITEM].offset;
    pack->memories = data + s[AIR_SEC_MEMORY].offset;
    pack->speakers = data + s[AIR_SEC_SPEAKER].offset;
    pack->images = data + s[AIR_SEC_IMAGE].offset;
    pack->imgdata = data + s[AIR_SEC_BLOB].offset;
    pack->imgdata_size = s[AIR_SEC_BLOB].size;
    pack->audio = data + s[AIR_SEC_AUDIO].offset;
    pack->ui = data + s[AIR_SEC_UI].offset;
    pack->op = data + s[AIR_SEC_OP].offset;
    pack->op_cue = data + s[AIR_SEC_OPCUE].offset;

    const air_op_t *op = (const air_op_t *)pack->op;
    if (s[AIR_SEC_OPCUE].size < (uint32_t)op->count * AIR_OPCUE_BYTES) {
        *err = "op cue size"; return false;
    }
    if (op->count > 0 && (uint32_t)op->first_image + op->count > m->image_count) {
        *err = "op images"; return false;
    }
    for (uint32_t i = 0; i < pack->op_cue_count; ++i) {
        const air_op_cue_t *cue = (const air_op_cue_t *)(pack->op_cue + (size_t)i * AIR_OPCUE_BYTES);
        if (cue->local_index >= op->count) { *err = "op cue frame"; return false; }
    }
    if (m->initial_node >= m->node_count) { *err = "initial node"; return false; }
    if (m->art_w < 64 || m->art_h < 36 || m->art_w > 640 || m->art_h > 480) { *err = "art size"; return false; }
    for (uint32_t i = 0; i < m->image_count; ++i) {
        const air_image_t *im = (const air_image_t *)(pack->images + (size_t)i * AIR_IMAGE_BYTES);
        if (im->off > pack->imgdata_size || im->len > pack->imgdata_size - im->off) {
            *err = "image data"; return false;
        }
        if (im->mask_len &&
            (im->mask_off > pack->imgdata_size || im->mask_len > pack->imgdata_size - im->mask_off)) {
            *err = "image mask"; return false;
        }
    }
    return true;
}

#define ACCESSOR(name, type, member, count_field) \
    const type *name(const air_pack_t *pack, uint16_t index) \
    { \
        if (!pack || index >= pack->meta.count_field) return NULL; \
        return (const type *)(pack->member + (size_t)index * sizeof(type)); \
    }

ACCESSOR(air_node, air_node_t, nodes, node_count)
ACCESSOR(air_frame, air_frame_t, frames, frame_count)
ACCESSOR(air_visdelta, air_visdelta_t, pictures, picture_count)
ACCESSOR(air_sprite, air_sprite_t, sprites, sprite_count)
ACCESSOR(air_image, air_image_t, images, image_count)
ACCESSOR(air_edge, air_edge_t, edges, edge_count)
ACCESSOR(air_cond, air_cond_t, conds, cond_count)
ACCESSOR(air_choice, air_choice_t, choices, choice_count)
ACCESSOR(air_set, air_set_t, sets, set_count)
ACCESSOR(air_flag, air_flag_t, flags, flag_count)
ACCESSOR(air_chapter, air_chapter_t, chapters, chapter_count)
ACCESSOR(air_route, air_route_t, routes, route_count)
ACCESSOR(air_ending, air_ending_t, endings, ending_count)
ACCESSOR(air_gallery_tab, air_gallery_tab_t, gallery_tabs, gallery_tab_count)
ACCESSOR(air_gallery_group, air_gallery_group_t, gallery_groups, gallery_group_count)
ACCESSOR(air_gallery_item, air_gallery_item_t, gallery_items, gallery_item_count)
ACCESSOR(air_memory, air_memory_t, memories, memory_count)
ACCESSOR(air_audio, air_audio_t, audio, audio_count)

const air_ui_images_t *air_ui_images(const air_pack_t *pack)
{
    return pack && pack->ui ? (const air_ui_images_t *)pack->ui : NULL;
}

const air_op_t *air_op(const air_pack_t *pack)
{
    return pack && pack->op ? (const air_op_t *)pack->op : NULL;
}

static const air_op_cue_t *op_cue_at(const air_pack_t *pack, uint16_t index)
{
    if (!pack || !pack->op_cue || index >= pack->op_cue_count) return NULL;
    return (const air_op_cue_t *)(pack->op_cue + (size_t)index * AIR_OPCUE_BYTES);
}

uint32_t air_op_cue_ms(const air_pack_t *pack, uint16_t index)
{
    const air_op_cue_t *cue = op_cue_at(pack, index);
    return cue ? cue->at_ms : 0;
}

uint16_t air_op_frame_at(const air_pack_t *pack, uint32_t elapsed_ms)
{
    const air_op_t *op = air_op(pack);
    if (!op || op->count == 0 || pack->op_cue_count == 0) return 0;
    uint16_t lo = 0, hi = (uint16_t)(pack->op_cue_count - 1), ans = 0;
    while (lo <= hi) {
        const uint16_t mid = (uint16_t)((lo + hi) / 2u);
        if (air_op_cue_ms(pack, mid) <= elapsed_ms) { ans = mid; lo = (uint16_t)(mid + 1u); }
        else { if (mid == 0) break; hi = (uint16_t)(mid - 1u); }
    }
    const air_op_cue_t *cue = op_cue_at(pack, ans);
    return (cue && cue->local_index < op->count) ? cue->local_index : 0;
}

uint32_t air_node_label_off(const air_pack_t *pack, uint16_t node_index)
{
    if (!pack || !pack->node_labels || node_index >= pack->meta.node_count) return 0;
    return rd32(pack->node_labels + (size_t)node_index * AIR_NODE_LABEL_BYTES);
}

uint32_t air_utf8_encode(uint32_t cp, char *out, size_t cap)
{
    if (!out || cap == 0) return 0;
    if (cp < 0x80) {
        if (cap < 2) return 0;
        out[0] = (char)cp;
        return 1;
    }
    if (cp < 0x800) {
        if (cap < 3) return 0;
        out[0] = (char)(0xC0 | (cp >> 6));
        out[1] = (char)(0x80 | (cp & 0x3F));
        return 2;
    }
    if (cp < 0x10000) {
        if (cap < 4) return 0;
        out[0] = (char)(0xE0 | (cp >> 12));
        out[1] = (char)(0x80 | ((cp >> 6) & 0x3F));
        out[2] = (char)(0x80 | (cp & 0x3F));
        return 3;
    }
    return 0;
}

static uint32_t chartab_at(const air_pack_t *pack, uint32_t code)
{
    if (code == 0 || code > pack->meta.chartab_count) return 0;
    return rd16(pack->chartab + (size_t)(code - 1u) * 2u);
}

static uint32_t text_copy_impl(const air_pack_t *pack, uint32_t code, uint32_t count,
                               bool zero_terminated, char *buf, size_t cap)
{
    if (!pack || !pack->text || !buf || cap == 0) return 0;
    if (code >= pack->meta.text_codes) { buf[0] = 0; return 0; }
    uint32_t out = 0;
    uint32_t limit = count ? count : pack->meta.text_codes;
    for (uint32_t i = 0; i < limit && code + i < pack->meta.text_codes; ++i) {
        const uint32_t c = code_at(pack, code + i);
        if (c == 0 && zero_terminated) break;
        if (c == 0) continue;
        const uint32_t cp = chartab_at(pack, c);
        if (cp == 0) continue;
        char tmp[4];
        const uint32_t n = air_utf8_encode(cp, tmp, sizeof(tmp));
        if (n == 0 || out + n >= cap) break;
        memcpy(buf + out, tmp, n);
        out += n;
    }
    buf[out] = 0;
    return out;
}

uint32_t air_text_copy(const air_pack_t *pack, uint32_t code, uint32_t code_count,
                       char *buf, size_t cap)
{
    return text_copy_impl(pack, code, code_count, code_count == 0, buf, cap);
}

uint32_t air_text_z(const air_pack_t *pack, uint32_t code, char *buf, size_t cap)
{
    return text_copy_impl(pack, code, 0, true, buf, cap);
}

uint32_t air_speaker_text(const air_pack_t *pack, uint16_t speaker, char *buf, size_t cap)
{
    if (!buf || cap == 0) return 0;
    buf[0] = 0;
    if (!pack || speaker == 0 || speaker >= pack->meta.speaker_count) return 0;
    const uint32_t off = rd32(pack->speakers + (size_t)speaker * 4u);
    return air_text_z(pack, off, buf, cap);
}

int16_t air_flag_find(const air_pack_t *pack, const char *name)
{
    if (!pack || !name) return -1;
    char buf[64];
    for (uint16_t i = 0; i < pack->meta.flag_count; ++i) {
        const air_flag_t *f = air_flag(pack, i);
        if (!f) continue;
        air_text_z(pack, f->name_off, buf, sizeof(buf));
        if (strcmp(buf, name) == 0) return (int16_t)i;
    }
    return -1;
}
