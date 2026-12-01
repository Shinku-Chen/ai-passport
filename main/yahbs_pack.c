// main/yahbs_pack.c —— 资源包装载与一次性结构校验。
#include "yahbs_pack.h"

#include <stdio.h>
#include <string.h>

#define HDR_SIZE 64u
#define SEC_HDR 16u
#define SEC_COUNT 10u
#define INSTR_SIZE 24u
#define ASSET_SIZE 64u

enum {
    SEC_STRINGS = 1, SEC_INSTR, SEC_SCENES, SEC_LABELS, SEC_CHOICES,
    SEC_ASSETS, SEC_MEDIA, SEC_META, SEC_CGS, SEC_VARS,
};

typedef struct {
    const uint8_t *ptr;
    uint32_t count;
    uint32_t size;
} section_t;

static yahbs_pack_t s_pack;
static section_t s_sec[SEC_COUNT + 1];

static uint16_t rd16(const uint8_t *p) { return (uint16_t)(p[0] | (p[1] << 8)); }
static uint32_t rd32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) |
           ((uint32_t)p[3] << 24);
}

static void set_err(char *err, size_t cap, const char *msg)
{
    if (err && cap) {
        size_t n = strlen(msg);
        if (n >= cap) n = cap - 1;
        memcpy(err, msg, n);
        err[n] = 0;
    }
}

uint32_t yahbs_crc32(uint32_t crc, const void *buf, size_t len)
{
    static uint32_t table[256];
    static bool ready;
    if (!ready) {
        for (uint32_t i = 0; i < 256; i++) {
            uint32_t c = i;
            for (int k = 0; k < 8; k++) c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
            table[i] = c;
        }
        ready = true;
    }
    const uint8_t *p = buf;
    crc = ~crc;
    for (size_t i = 0; i < len; i++) crc = table[(crc ^ p[i]) & 0xFF] ^ (crc >> 8);
    return ~crc;
}

bool yahbs_utf8_valid(const char *s, size_t len)
{
    const uint8_t *p = (const uint8_t *)s;
    size_t i = 0;
    while (i < len) {
        uint8_t c = p[i];
        uint32_t cp;
        size_t n;
        if (c < 0x80) { i++; continue; }
        if ((c & 0xE0) == 0xC0) { cp = c & 0x1F; n = 2; }
        else if ((c & 0xF0) == 0xE0) { cp = c & 0x0F; n = 3; }
        else if ((c & 0xF8) == 0xF0) { cp = c & 0x07; n = 4; }
        else return false;
        if (i + n > len) return false;
        for (size_t k = 1; k < n; k++) {
            if ((p[i + k] & 0xC0) != 0x80) return false;
            cp = (cp << 6) | (p[i + k] & 0x3F);
        }
        if ((n == 2 && cp < 0x80) || (n == 3 && cp < 0x800) ||
            (n == 4 && cp < 0x10000) || cp > 0x10FFFF ||
            (cp >= 0xD800 && cp <= 0xDFFF)) {
            return false;
        }
        i += n;
    }
    return true;
}

static const char *str_at(uint32_t off, uint32_t *len)
{
    if (off >= s_pack.strings_size) return NULL;
    const uint8_t *start = s_pack.strings + off;
    const uint8_t *end = memchr(start, 0, s_pack.strings_size - off);
    if (!end) return NULL;
    if (len) *len = (uint32_t)(end - start);
    return (const char *)start;
}

static bool instr_read(uint32_t idx, yahbs_instr_t *out)
{
    if (!s_pack.instrs || idx >= s_pack.instr_count) return false;
    const uint8_t *p = s_pack.instrs + idx * INSTR_SIZE;
    out->op = p[0];
    out->flags = p[1];
    out->line = rd16(p + 2);
    out->a = rd32(p + 4);
    out->b = rd32(p + 8);
    out->c = rd32(p + 12);
    out->d = rd32(p + 16);
    return true;
}

static bool asset_read(uint32_t idx, yahbs_asset_t *a)
{
    if (!s_pack.assets || idx >= s_pack.asset_count) return false;
    const uint8_t *p = s_pack.assets + idx * ASSET_SIZE;
    a->name_off = rd32(p);
    a->data_off = rd32(p + 4);
    a->data_len = rd32(p + 8);
    a->crc = rd32(p + 12);
    a->w = rd16(p + 16);
    a->h = rd16(p + 18);
    a->src_w = rd16(p + 20);
    a->src_h = rd16(p + 22);
    a->anchor_x = rd16(p + 24);
    a->anchor_y = rd16(p + 26);
    a->strip_h = rd16(p + 28);
    a->strip_count = rd16(p + 30);
    a->samples = rd32(p + 32);
    a->pre_skip = rd16(p + 36);
    a->kind = p[38];
    a->flags = p[39];
    a->rate = rd16(p + 40);
    a->bitrate = rd16(p + 42);
    return true;
}

static bool check_asset_geometry(const yahbs_asset_t *a, const char *name,
                                 char *err, size_t errlen)
{
    if (a->data_off > s_pack.media_size ||
        a->data_len > s_pack.media_size - a->data_off) {
        set_err(err, errlen, "asset media out of range");
        return false;
    }
    const uint8_t *d = s_pack.media + a->data_off;
    if (a->kind == YAHBS_KIND_BG || a->kind == YAHBS_KIND_FIGURE ||
        a->kind == YAHBS_KIND_CG || a->kind == YAHBS_KIND_TITLE) {
        if (a->data_len < 8 || (a->w != YAHBS_STAGE_W && a->w != YAHBS_FIG_W) ||
            a->h != YAHBS_STAGE_H || a->strip_h != YAHBS_STRIP_H ||
            a->strip_count == 0 || a->strip_count > 16) {
            set_err(err, errlen, "bad image geometry");
            return false;
        }
        if (d[0] != 0x53 || d[1] != 0x54 || d[2] != YAHBS_STRIP_H ||
            d[3] != a->strip_count || rd16(d + 4) != a->w ||
            rd16(d + 6) != a->h) {
            set_err(err, errlen, "bad strip header");
            return false;
        }
        if (a->data_len < 8u + 16u * a->strip_count) {
            set_err(err, errlen, "short strip table");
            return false;
        }
        uint32_t rows = 0;
        for (uint32_t i = 0; i < a->strip_count; i++) {
            const uint8_t *r = d + 8 + 16 * i;
            uint32_t coff = rd32(r);
            uint32_t clen = rd16(r + 4);
            uint32_t aoff = rd32(r + 6);
            uint32_t alen = rd16(r + 10);
            uint8_t nrows = r[12];
            if (nrows == 0 || nrows > YAHBS_STRIP_H) {
                set_err(err, errlen, "bad strip rows");
                return false;
            }
            if (coff > a->data_len || clen > a->data_len - coff ||
                clen < 4 || d[coff] != 0xFF || d[coff + 1] != 0xD8) {
                set_err(err, errlen, "strip colour bounds/JPEG");
                return false;
            }
            if (a->kind == YAHBS_KIND_FIGURE) {
                if (alen == 0 || aoff > a->data_len || alen > a->data_len - aoff ||
                    alen > (uint32_t)a->w * nrows * 2u + 1u) {
                    set_err(err, errlen, "figure alpha bounds");
                    return false;
                }
            } else if (aoff != 0 || alen != 0) {
                set_err(err, errlen, "alpha on opaque image");
                return false;
            }
            rows += nrows;
        }
        if (rows != a->h) {
            set_err(err, errlen, "strip rows do not cover image");
            return false;
        }
        (void)name;
    } else if (a->kind == YAHBS_KIND_BGM || a->kind == YAHBS_KIND_SE) {
        if (a->data_len < 64 || d[0] != 'O' || d[1] != 'g' || d[2] != 'g' ||
            d[3] != 'S' || a->rate != 24000 || a->samples == 0) {
            set_err(err, errlen, "bad audio asset");
            return false;
        }
    } else if (a->kind == YAHBS_KIND_THUMB) {
        if ((uint32_t)a->w * a->h * 2u != a->data_len) {
            set_err(err, errlen, "bad thumbnail bytes");
            return false;
        }
    } else {
        set_err(err, errlen, "unknown asset kind");
        return false;
    }
    return true;
}

bool yahbs_pack_load(const uint8_t *base, uint32_t size, char *err, size_t errlen)
{
    memset(&s_pack, 0, sizeof(s_pack));
    memset(s_sec, 0, sizeof(s_sec));
    if (!base || size < HDR_SIZE + SEC_COUNT * SEC_HDR) {
        set_err(err, errlen, "pack too small");
        return false;
    }
    if (memcmp(base, "YHBS", 4) != 0 || rd16(base + 4) != 1 ||
        rd16(base + 6) != HDR_SIZE) {
        set_err(err, errlen, "pack magic/version");
        return false;
    }
    uint32_t total = rd32(base + 8);
    uint32_t nsec = rd32(base + 12);
    if (total != size || nsec != SEC_COUNT) {
        set_err(err, errlen, "pack size/section count");
        return false;
    }
    uint32_t payload_off = HDR_SIZE + nsec * SEC_HDR;
    uint32_t crc = rd32(base + 36);
    if (yahbs_crc32(0, base + payload_off, size - payload_off) != crc) {
        set_err(err, errlen, "pack payload CRC");
        return false;
    }
    s_pack.build_id = rd32(base + 32);
    memcpy(s_pack.digest, base + 48, 16);
    uint32_t strings_size = rd32(base + 28);
    uint32_t instr_count = rd32(base + 16);
    uint32_t scene_count = rd32(base + 20);
    uint32_t asset_count = rd32(base + 24);
    for (uint32_t i = 0; i < nsec; i++) {
        const uint8_t *p = base + HDR_SIZE + i * SEC_HDR;
        uint32_t kind = rd32(p);
        uint32_t off = rd32(p + 4);
        uint32_t count = rd32(p + 8);
        uint32_t sz = rd32(p + 12);
        if (kind < 1 || kind > SEC_COUNT || s_sec[kind].ptr) {
            set_err(err, errlen, "pack section directory");
            return false;
        }
        if (off < payload_off || off > size || sz > size - off) {
            set_err(err, errlen, "pack section bounds");
            return false;
        }
        s_sec[kind].ptr = base + off;
        s_sec[kind].count = count;
        s_sec[kind].size = sz;
    }
    if (!s_sec[SEC_STRINGS].ptr || !s_sec[SEC_INSTR].ptr ||
        !s_sec[SEC_SCENES].ptr || !s_sec[SEC_LABELS].ptr ||
        !s_sec[SEC_CHOICES].ptr || !s_sec[SEC_ASSETS].ptr ||
        !s_sec[SEC_MEDIA].ptr || !s_sec[SEC_META].ptr ||
        !s_sec[SEC_CGS].ptr || !s_sec[SEC_VARS].ptr) {
        set_err(err, errlen, "pack missing section");
        return false;
    }
    if (s_sec[SEC_STRINGS].size != strings_size ||
        s_sec[SEC_INSTR].count != instr_count ||
        s_sec[SEC_SCENES].count != scene_count ||
        s_sec[SEC_ASSETS].count != asset_count ||
        s_sec[SEC_INSTR].size != instr_count * INSTR_SIZE ||
        s_sec[SEC_SCENES].size != scene_count * 16u ||
        s_sec[SEC_LABELS].size != s_sec[SEC_LABELS].count * 12u ||
        s_sec[SEC_CHOICES].size != s_sec[SEC_CHOICES].count * 16u ||
        s_sec[SEC_ASSETS].size != asset_count * ASSET_SIZE ||
        s_sec[SEC_CGS].size != s_sec[SEC_CGS].count * 12u ||
        s_sec[SEC_VARS].size != s_sec[SEC_VARS].count * 4u) {
        set_err(err, errlen, "pack section sizes");
        return false;
    }
    s_pack.base = base;
    s_pack.size = size;
    s_pack.strings = s_sec[SEC_STRINGS].ptr;
    s_pack.strings_size = s_sec[SEC_STRINGS].size;
    s_pack.instrs = s_sec[SEC_INSTR].ptr;
    s_pack.instr_count = instr_count;
    s_pack.scenes = s_sec[SEC_SCENES].ptr;
    s_pack.scene_count = scene_count;
    s_pack.labels = s_sec[SEC_LABELS].ptr;
    s_pack.label_count = s_sec[SEC_LABELS].count;
    s_pack.choices = s_sec[SEC_CHOICES].ptr;
    s_pack.choice_count = s_sec[SEC_CHOICES].count;
    s_pack.assets = s_sec[SEC_ASSETS].ptr;
    s_pack.asset_count = asset_count;
    s_pack.media = s_sec[SEC_MEDIA].ptr;
    s_pack.media_size = s_sec[SEC_MEDIA].size;
    s_pack.cgs = s_sec[SEC_CGS].ptr;
    s_pack.cg_count = s_sec[SEC_CGS].count;
    s_pack.vars = s_sec[SEC_VARS].ptr;
    s_pack.var_count = s_sec[SEC_VARS].count;
    s_pack.meta = s_sec[SEC_META].ptr;
    s_pack.meta_count = s_sec[SEC_META].count;


    // Every string must be valid UTF-8, and the final string must be NUL
    // terminated inside the section.
    uint32_t off = 0;
    while (off < s_pack.strings_size) {
        uint32_t len = 0;
        const char *s = str_at(off, &len);
        if (!s || !yahbs_utf8_valid(s, len)) {
            set_err(err, errlen, "pack string UTF-8");
            return false;
        }
        off += len + 1;
    }
    if (s_pack.strings_size == 0 || s_pack.strings[s_pack.strings_size - 1] != 0) {
        set_err(err, errlen, "pack strings unterminated");
        return false;
    }

    // Scene ranges cover the instruction stream exactly once.
    uint32_t expected_first = 0;
    for (uint32_t i = 0; i < scene_count; i++) {
        yahbs_scene_t sc;
        if (!yahbs_pack_scene(i, &sc) || sc.first != expected_first ||
            sc.count == 0 || sc.first + sc.count > instr_count) {
            set_err(err, errlen, "pack scene range");
            return false;
        }
        expected_first += sc.count;
    }
    if (expected_first != instr_count) {
        set_err(err, errlen, "pack scene coverage");
        return false;
    }

    // Validate every instruction operand once.
    for (uint32_t i = 0; i < instr_count; i++) {
        yahbs_instr_t in;
        instr_read(i, &in);
        if (in.op > YAHBS_OP_PIXI) {
            char buf[64];
            snprintf(buf, sizeof(buf), "pack opcode %u at %u", (unsigned)in.op,
                     (unsigned)i);
            set_err(err, errlen, buf);
            return false;
        }
        if (!str_at(in.a, NULL) && (in.op == YAHBS_OP_SAY || in.op == YAHBS_OP_INTRO)) {
            set_err(err, errlen, "pack string offset");
            return false;
        }
        switch (in.op) {
        case YAHBS_OP_SAY: {
            uint32_t tlen = 0;
            if (!str_at(in.b, &tlen) || tlen != in.c) {
                set_err(err, errlen, "pack say text");
                return false;
            }
            break;
        }
        case YAHBS_OP_BG:
        case YAHBS_OP_UNLOCK: {
            yahbs_asset_t a;
            if (!asset_read(in.a, &a) ||
                (a.kind != YAHBS_KIND_BG && a.kind != YAHBS_KIND_CG &&
                 a.kind != YAHBS_KIND_TITLE)) {
                set_err(err, errlen, "pack bg asset");
                return false;
            }
            break;
        }
        case YAHBS_OP_FIG:
            if (in.a > 2) {
                set_err(err, errlen, "pack figure slot");
                return false;
            }
            if (in.b != 0xFFFFFFFFu) {
                yahbs_asset_t a;
                if (!asset_read(in.b, &a) || a.kind != YAHBS_KIND_FIGURE) {
                    set_err(err, errlen, "pack figure asset");
                    return false;
                }
            }
            break;
        case YAHBS_OP_BGM:
            if (in.a != 0xFFFFFFFFu) {
                yahbs_asset_t a;
                if (!asset_read(in.a, &a) || a.kind != YAHBS_KIND_BGM) {
                    set_err(err, errlen, "pack bgm asset");
                    return false;
                }
            }
            break;
        case YAHBS_OP_SE: {
            yahbs_asset_t a;
            if (!asset_read(in.a, &a) || a.kind != YAHBS_KIND_SE ||
                !str_at(in.b, NULL)) {
                set_err(err, errlen, "pack se asset");
                return false;
            }
            break;
        }
        case YAHBS_OP_STOPSE:
            if (!str_at(in.b, NULL)) {
                set_err(err, errlen, "pack stop id");
                return false;
            }
            break;
        case YAHBS_OP_SETVAR:
            if (in.a >= s_pack.var_count || !str_at(in.b, NULL) ||
                !str_at(rd32(s_pack.vars + in.a * 4u), NULL)) {
                set_err(err, errlen, "pack setvar");
                return false;
            }
            break;
        case YAHBS_OP_JUMP:
            if (in.b >= scene_count) {
                set_err(err, errlen, "pack jump scene");
                return false;
            }
            {
                yahbs_scene_t sc;
                yahbs_pack_scene(in.b, &sc);
                if (in.a >= sc.count) {
                    set_err(err, errlen, "pack jump pc");
                    return false;
                }
            }
            if ((in.flags & YAHBS_F_COND) &&
                (in.c >= s_pack.var_count || !str_at(in.d, NULL))) {
                set_err(err, errlen, "pack jump condition");
                return false;
            }
            break;
        case YAHBS_OP_CHOOSE:
            if (in.a + in.b > s_pack.choice_count || in.b == 0) {
                set_err(err, errlen, "pack choice range");
                return false;
            }
            break;
        case YAHBS_OP_SCENE:
            if (in.a >= scene_count) {
                set_err(err, errlen, "pack scene op");
                return false;
            }
            break;
        case YAHBS_OP_PIXI:
            if (in.a > 1) {
                set_err(err, errlen, "pack pixi mode");
                return false;
            }
            break;
        default:
            break;
        }
    }

    // Labels and choice targets.
    for (uint32_t i = 0; i < s_pack.label_count; i++) {
        yahbs_label_t l;
        yahbs_pack_label(i, &l);
        yahbs_scene_t sc;
        if (l.scene >= scene_count || !yahbs_pack_scene(l.scene, &sc) ||
            l.pc >= sc.count) {
            set_err(err, errlen, "pack label target");
            return false;
        }
    }
    for (uint32_t i = 0; i < s_pack.choice_count; i++) {
        yahbs_choice_t c;
        yahbs_pack_choice(i, &c);
        if (!str_at(c.text_off, NULL) || c.scene >= scene_count) {
            set_err(err, errlen, "pack choice");
            return false;
        }
        yahbs_scene_t sc;
        yahbs_pack_scene(c.scene, &sc);
        if (!(c.flags & YAHBS_CHOICE_GATE) && c.pc >= sc.count) {
            set_err(err, errlen, "pack choice pc");
            return false;
        }
    }

    // Assets: bounds and strip table.
    for (uint32_t i = 0; i < asset_count; i++) {
        yahbs_asset_t a;
        asset_read(i, &a);
        const char *name = str_at(a.name_off, NULL);
        if (!name || !check_asset_geometry(&a, name, err, errlen)) {
            return false;
        }
    }
    for (uint32_t i = 0; i < s_pack.cg_count; i++) {
        yahbs_cg_t cg;
        yahbs_pack_cg(i, &cg);
        yahbs_asset_t a;
        if (!asset_read(cg.asset, &a) || a.kind != YAHBS_KIND_CG ||
            !str_at(cg.name_off, NULL) || !str_at(cg.series_off, NULL)) {
            set_err(err, errlen, "pack cg table");
            return false;
        }
    }
    for (uint32_t i = 0; i < s_pack.var_count; i++) {
        if (!str_at(rd32(s_pack.vars + i * 4), NULL)) {
            set_err(err, errlen, "pack var name");
            return false;
        }
    }
    s_pack.loaded = true;

    return true;
}

bool yahbs_pack_ready(void) { return s_pack.loaded; }
uint32_t yahbs_pack_build_id(void) { return s_pack.build_id; }
const uint8_t *yahbs_pack_digest(void) { return s_pack.digest; }
uint32_t yahbs_pack_var_count(void) { return s_pack.var_count; }
uint32_t yahbs_pack_scene_count(void) { return s_pack.scene_count; }
uint32_t yahbs_pack_asset_count(void) { return s_pack.asset_count; }
uint32_t yahbs_pack_instr_count(void) { return s_pack.instr_count; }
uint32_t yahbs_pack_cg_count(void) { return s_pack.cg_count; }

const char *yahbs_pack_str(uint32_t off, uint32_t *len)
{
    return str_at(off, len);
}

bool yahbs_pack_text(uint32_t off, uint32_t len, char *dst, size_t cap)
{
    if (!dst || cap < 1 || off > s_pack.strings_size ||
        len > s_pack.strings_size - off) {
        return false;
    }
    const char *s = (const char *)s_pack.strings + off;
    if (len >= cap || memchr(s, 0, len) != NULL || !yahbs_utf8_valid(s, len)) {
        return false;
    }
    memcpy(dst, s, len);
    dst[len] = 0;
    return true;
}

bool yahbs_pack_scene(uint32_t id, yahbs_scene_t *out)
{
    if (!out || id >= s_pack.scene_count) return false;
    const uint8_t *p = s_pack.scenes + id * 16u;
    out->name_off = rd32(p);
    out->first = rd32(p + 4);
    out->count = rd32(p + 8);
    out->label_first = rd32(p + 12);
    return true;
}

bool yahbs_pack_label(uint32_t id, yahbs_label_t *out)
{
    if (!out || id >= s_pack.label_count) return false;
    const uint8_t *p = s_pack.labels + id * 12u;
    out->name_off = rd32(p);
    out->scene = rd32(p + 4);
    out->pc = rd32(p + 8);
    return true;
}

bool yahbs_pack_choice(uint32_t id, yahbs_choice_t *out)
{
    if (!out || id >= s_pack.choice_count) return false;
    const uint8_t *p = s_pack.choices + id * 16u;
    out->text_off = rd32(p);
    out->scene = rd32(p + 4);
    out->pc = rd32(p + 8);
    out->flags = rd32(p + 12);
    return true;
}

bool yahbs_pack_asset(uint32_t id, yahbs_asset_t *out)
{
    return out && asset_read(id, out);
}

bool yahbs_pack_cg(uint32_t id, yahbs_cg_t *out)
{
    if (!out || id >= s_pack.cg_count) return false;
    const uint8_t *p = s_pack.cgs + id * 12u;
    out->asset = rd32(p);
    out->name_off = rd32(p + 4);
    out->series_off = rd32(p + 8);
    return true;
}

bool yahbs_pack_var(uint32_t id, const char **name)
{
    if (!name || id >= s_pack.var_count) return false;
    *name = str_at(rd32(s_pack.vars + id * 4), NULL);
    return *name != NULL;
}

bool yahbs_pack_meta(uint32_t id, const char **value)
{
    if (!value || id >= s_pack.meta_count) return false;
    *value = str_at(rd32(s_pack.meta + id * 4), NULL);
    return *value != NULL;
}

bool yahbs_pack_instr(uint32_t scene, uint32_t pc, yahbs_instr_t *out)
{
    yahbs_scene_t sc;
    if (!yahbs_pack_scene(scene, &sc) || pc >= sc.count) return false;
    return instr_read(sc.first + pc, out);
}

const uint8_t *yahbs_pack_media(const yahbs_asset_t *asset)
{
    if (!asset || asset->data_off > s_pack.media_size ||
        asset->data_len > s_pack.media_size - asset->data_off) {
        return NULL;
    }
    return s_pack.media + asset->data_off;
}

bool yahbs_pack_find_asset(const char *name, uint32_t *id)
{
    if (!name || !id) return false;
    for (uint32_t i = 0; i < s_pack.asset_count; i++) {
        yahbs_asset_t a;
        asset_read(i, &a);
        uint32_t len = 0;
        const char *s = str_at(a.name_off, &len);
        if (s && strlen(name) == len && memcmp(s, name, len) == 0) {
            *id = i;
            return true;
        }
    }
    return false;
}
