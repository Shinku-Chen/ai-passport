// main/air/air_pack.c —— AIR 资源包校验与只读访问。
#include "air_pack.h"

#include <string.h>

static bool section_ok(const air_pack_t *pack, const air_pack_section_t *sec, uint32_t elem)
{
    if (sec->offset > pack->size || sec->size > pack->size - sec->offset) return false;
    if (elem && sec->size != sec->count * elem) return false;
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

    const air_pack_section_t *sections = (const air_pack_section_t *)(data + AIR_PACK_HEADER_SIZE);
    if (!section_ok(pack, &sections[AIR_SEC_META], sizeof(air_pack_meta_t))) {
        *err = "meta"; return false;
    }
    memcpy(&pack->meta, data + sections[AIR_SEC_META].offset, sizeof(pack->meta));
    const air_pack_meta_t *m = &pack->meta;

    if (m->flag_count > AIR_FLAG_MAX) { *err = "flag count"; return false; }
    if (m->chartab_count == 0 || m->chartab_count > 4095) { *err = "chartab"; return false; }
    if (m->text_codes == 0) { *err = "text"; return false; }
    if (sections[AIR_SEC_TEXT].size != (m->text_codes * 3u + 1u) / 2u) {
        *err = "text size"; return false;
    }
    if (!section_ok(pack, &sections[AIR_SEC_CHARTAB], 2)) { *err = "chartab size"; return false; }
    if (sections[AIR_SEC_CHARTAB].count != m->chartab_count) { *err = "chartab count"; return false; }
    if (!section_ok(pack, &sections[AIR_SEC_NODE], AIR_NODE_BYTES)) { *err = "node"; return false; }
    if (!section_ok(pack, &sections[AIR_SEC_FRAME], AIR_FRAME_BYTES)) { *err = "frame"; return false; }
    if (!section_ok(pack, &sections[AIR_SEC_PICTURE], AIR_PICTURE_BYTES)) { *err = "picture"; return false; }
    if (!section_ok(pack, &sections[AIR_SEC_EDGE], AIR_EDGE_BYTES)) { *err = "edge"; return false; }
    if (!section_ok(pack, &sections[AIR_SEC_COND], AIR_COND_BYTES)) { *err = "cond"; return false; }
    if (!section_ok(pack, &sections[AIR_SEC_CHOICE], AIR_CHOICE_BYTES)) { *err = "choice"; return false; }
    if (!section_ok(pack, &sections[AIR_SEC_SET], sizeof(air_set_t))) { *err = "set"; return false; }
    if (!section_ok(pack, &sections[AIR_SEC_FLAG], AIR_FLAG_BYTES)) { *err = "flag"; return false; }
    if (!section_ok(pack, &sections[AIR_SEC_CHAPTER], AIR_CHAPTER_BYTES)) { *err = "chapter"; return false; }
    if (!section_ok(pack, &sections[AIR_SEC_ROUTE], AIR_ROUTE_BYTES)) { *err = "route"; return false; }
    if (!section_ok(pack, &sections[AIR_SEC_ENDING], AIR_ENDING_BYTES)) { *err = "ending"; return false; }
    if (!section_ok(pack, &sections[AIR_SEC_GALLERY_GROUP], AIR_GALLERY_GROUP_BYTES)) {
        *err = "gallery group"; return false;
    }
    if (!section_ok(pack, &sections[AIR_SEC_GALLERY_ITEM], AIR_GALLERY_ITEM_BYTES)) {
        *err = "gallery item"; return false;
    }
    if (!section_ok(pack, &sections[AIR_SEC_IMAGE], AIR_IMAGE_BYTES)) { *err = "image"; return false; }
    if (!section_ok(pack, &sections[AIR_SEC_AUDIO], AIR_AUDIO_BYTES)) { *err = "audio"; return false; }
    if (sections[AIR_SEC_SPEAKER].size != sections[AIR_SEC_SPEAKER].count * 4u) {
        *err = "speaker"; return false;
    }
    if (sections[AIR_SEC_DATE].size != sections[AIR_SEC_DATE].count * 4u) {
        *err = "date"; return false;
    }
    if (sections[AIR_SEC_META].count != 1) { *err = "meta count"; return false; }

    if (m->initial_node >= m->node_count) { *err = "initial"; return false; }
    if (sections[AIR_SEC_NODE].count != m->node_count) { *err = "node count"; return false; }
    if (sections[AIR_SEC_FRAME].count != m->frame_count) { *err = "frame count"; return false; }
    if (sections[AIR_SEC_PICTURE].count != m->picture_count) { *err = "picture count"; return false; }
    if (sections[AIR_SEC_EDGE].count != m->edge_count) { *err = "edge count"; return false; }
    if (sections[AIR_SEC_COND].count != m->cond_count) { *err = "cond count"; return false; }
    if (sections[AIR_SEC_CHOICE].count != m->choice_count) { *err = "choice count"; return false; }
    if (sections[AIR_SEC_SET].count != m->set_count) { *err = "set count"; return false; }
    if (sections[AIR_SEC_FLAG].count != m->flag_count) { *err = "flag count"; return false; }
    if (sections[AIR_SEC_CHAPTER].count != m->chapter_count) { *err = "chapter count"; return false; }
    if (sections[AIR_SEC_ROUTE].count != m->route_count) { *err = "route count"; return false; }
    if (sections[AIR_SEC_ENDING].count != m->ending_count) { *err = "ending count"; return false; }
    if (sections[AIR_SEC_GALLERY_GROUP].count != m->gallery_group_count) {
        *err = "gallery group count"; return false;
    }
    if (sections[AIR_SEC_GALLERY_ITEM].count != m->gallery_item_count) {
        *err = "gallery item count"; return false;
    }
    if (sections[AIR_SEC_IMAGE].count != m->image_count) { *err = "image count"; return false; }
    if (sections[AIR_SEC_AUDIO].count != m->audio_count) { *err = "audio count"; return false; }
    if (sections[AIR_SEC_UI].size != sizeof(air_ui_images_t) || sections[AIR_SEC_UI].count != 1) {
        *err = "ui"; return false;
    }
    if (sections[AIR_SEC_OP].size != sizeof(air_op_t) || sections[AIR_SEC_OP].count != 1 ||
        sections[AIR_SEC_OPCUE].size != sections[AIR_SEC_OPCUE].count * 4u) {
        *err = "op"; return false;
    }
    const air_op_t *op_meta = (const air_op_t *)(data + sections[AIR_SEC_OP].offset);
    if (op_meta->count > 4096 || sections[AIR_SEC_OPCUE].count != op_meta->count) {
        *err = "op count"; return false;
    }
    if (!section_ok(pack, &sections[AIR_SEC_BLOB], 0)) { *err = "blob"; return false; }

    pack->chartab = data + sections[AIR_SEC_CHARTAB].offset;
    pack->text = data + sections[AIR_SEC_TEXT].offset;
    pack->nodes = data + sections[AIR_SEC_NODE].offset;
    pack->frames = data + sections[AIR_SEC_FRAME].offset;
    pack->pictures = data + sections[AIR_SEC_PICTURE].offset;
    pack->edges = data + sections[AIR_SEC_EDGE].offset;
    pack->conds = data + sections[AIR_SEC_COND].offset;
    pack->choices = data + sections[AIR_SEC_CHOICE].offset;
    pack->sets = data + sections[AIR_SEC_SET].offset;
    pack->flags = data + sections[AIR_SEC_FLAG].offset;
    pack->chapters = data + sections[AIR_SEC_CHAPTER].offset;
    pack->routes = data + sections[AIR_SEC_ROUTE].offset;
    pack->endings = data + sections[AIR_SEC_ENDING].offset;
    pack->gallery_groups = data + sections[AIR_SEC_GALLERY_GROUP].offset;
    pack->gallery_items = data + sections[AIR_SEC_GALLERY_ITEM].offset;
    pack->speakers = data + sections[AIR_SEC_SPEAKER].offset;
    pack->dates = data + sections[AIR_SEC_DATE].offset;
    pack->images = data + sections[AIR_SEC_IMAGE].offset;
    pack->imgdata = data + sections[AIR_SEC_BLOB].offset;
    pack->imgdata_size = sections[AIR_SEC_BLOB].size;
    pack->audio = data + sections[AIR_SEC_AUDIO].offset;
    pack->ui = data + sections[AIR_SEC_UI].offset;
    pack->op = data + sections[AIR_SEC_OP].offset;
    pack->op_cue = data + sections[AIR_SEC_OPCUE].offset;

    return true;
}

#define ACCESSOR(name, type, section, count_field) \
    const type *name(const air_pack_t *pack, uint16_t index) \
    { \
        if (!pack || index >= pack->meta.count_field) return NULL; \
        return (const type *)(pack->section + (size_t)index * sizeof(type)); \
    }

ACCESSOR(air_node, air_node_t, nodes, node_count)
ACCESSOR(air_frame, air_frame_t, frames, frame_count)
ACCESSOR(air_picture, air_picture_t, pictures, picture_count)
ACCESSOR(air_image, air_image_t, images, image_count)
ACCESSOR(air_edge, air_edge_t, edges, edge_count)
ACCESSOR(air_cond, air_cond_t, conds, cond_count)
ACCESSOR(air_choice, air_choice_t, choices, choice_count)
ACCESSOR(air_set, air_set_t, sets, set_count)
ACCESSOR(air_flag, air_flag_t, flags, flag_count)
ACCESSOR(air_chapter, air_chapter_t, chapters, chapter_count)
ACCESSOR(air_route, air_route_t, routes, route_count)
ACCESSOR(air_ending, air_ending_t, endings, ending_count)
ACCESSOR(air_gallery_group, air_gallery_group_t, gallery_groups, gallery_group_count)
ACCESSOR(air_gallery_item, air_gallery_item_t, gallery_items, gallery_item_count)
ACCESSOR(air_audio, air_audio_t, audio, audio_count)

const air_ui_images_t *air_ui_images(const air_pack_t *pack)
{
    return pack && pack->ui ? (const air_ui_images_t *)pack->ui : NULL;
}

const air_op_t *air_op(const air_pack_t *pack)
{
    return pack && pack->op ? (const air_op_t *)pack->op : NULL;
}

uint32_t air_op_cue_ms(const air_pack_t *pack, uint16_t index)
{
    const air_op_t *op = air_op(pack);
    if (!op || index >= op->count || !pack->op_cue) return 0;
    return rd32(pack->op_cue + (size_t)index * 4u);
}

uint16_t air_op_frame_at(const air_pack_t *pack, uint32_t elapsed_ms)
{
    const air_op_t *op = air_op(pack);
    if (!op || op->count == 0) return 0;
    uint16_t lo = 0, hi = (uint16_t)(op->count - 1), ans = 0;
    while (lo <= hi) {
        const uint16_t mid = (uint16_t)((lo + hi) / 2u);
        if (air_op_cue_ms(pack, mid) <= elapsed_ms) { ans = mid; lo = (uint16_t)(mid + 1u); }
        else { if (mid == 0) break; hi = (uint16_t)(mid - 1u); }
    }
    return ans;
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

static uint32_t text_ascii_copy(const air_pack_t *pack, uint32_t code, uint32_t count,
                                char *buf, size_t cap)
{
    if (!buf || cap == 0) return 0;
    uint32_t out = 0;
    uint32_t limit = count ? count : pack->meta.text_codes;
    for (uint32_t i = 0; i < limit && code + i < pack->meta.text_codes; ++i) {
        const uint32_t c = code_at(pack, code + i);
        if (c == 0) break;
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
    if (!pack || !pack->text || !buf || cap == 0) return 0;
    if (code >= pack->meta.text_codes) { buf[0] = 0; return 0; }
    return text_ascii_copy(pack, code, code_count, buf, cap);
}

uint32_t air_text_z(const air_pack_t *pack, uint32_t code, char *buf, size_t cap)
{
    return air_text_copy(pack, code, 0, buf, cap);
}