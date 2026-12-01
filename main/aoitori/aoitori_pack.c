// main/aoitori/aoitori_pack.c —— AOTPK001 映射/校验/解压。
#include "aoitori_pack.h"

#include "miniz_tinfl.h"

#include <stdio.h>
#include <string.h>

#ifdef AOI_PACK_HOST_THREADS
#include <pthread.h>
static pthread_mutex_t s_scratch_lock = PTHREAD_MUTEX_INITIALIZER;
#define SCRATCH_LOCK() pthread_mutex_lock(&s_scratch_lock)
#define SCRATCH_UNLOCK() pthread_mutex_unlock(&s_scratch_lock)
#elif defined(ESP_PLATFORM)
#include "freertos/FreeRTOS.h"
static portMUX_TYPE s_scratch_lock = portMUX_INITIALIZER_UNLOCKED;
#define SCRATCH_LOCK() portENTER_CRITICAL(&s_scratch_lock)
#define SCRATCH_UNLOCK() portEXIT_CRITICAL(&s_scratch_lock)
#else
#define SCRATCH_LOCK() ((void)0)
#define SCRATCH_UNLOCK() ((void)0)
#endif

#ifdef ESP_PLATFORM
#include "esp_log.h"
#include "esp_partition.h"
static const char *TAG = "aoipack";
#endif

static tinfl_decompressor s_inflate;

void *aoi_pack_scratch_acquire(const aoi_pack_t *pk, uint8_t owner, size_t bytes)
{
    if (!pk || !pk->valid || !bytes || bytes > sizeof(pk->cache) ||
        (owner != AOI_SCRATCH_READER && owner != AOI_SCRATCH_AUDIO)) return NULL;
    aoi_pack_t *p = (aoi_pack_t *)pk;
    SCRATCH_LOCK();
    const bool available = p->scratch_owner == 0;
    if (available) {
        p->scratch_owner = owner;
        if (owner == AOI_SCRATCH_AUDIO) p->text_cache_block = -1;
    }
    SCRATCH_UNLOCK();
    return available ? p->cache : NULL;
}

void aoi_pack_scratch_release(const aoi_pack_t *pk, uint8_t owner)
{
    if (!pk) return;
    aoi_pack_t *p = (aoi_pack_t *)pk;
    SCRATCH_LOCK();
    if (p->scratch_owner == owner) p->scratch_owner = 0;
    SCRATCH_UNLOCK();
}

static uint32_t rd32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) |
           ((uint32_t)p[3] << 24);
}
static uint16_t rd16(const uint8_t *p) { return (uint16_t)(p[0] | (p[1] << 8)); }
static int16_t rds16(const uint8_t *p) { return (int16_t)rd16(p); }

uint32_t aoi_crc32(const uint8_t *data, size_t len)
{
    static uint32_t table[256];
    static bool ready;
    if (!ready) {
        for (uint32_t i = 0; i < 256; ++i) {
            uint32_t c = i;
            for (int k = 0; k < 8; ++k) c = (c >> 1) ^ (0xEDB88320u & (0u - (c & 1u)));
            table[i] = c;
        }
        ready = true;
    }
    uint32_t crc = 0xFFFFFFFFu;
    for (size_t i = 0; i < len; ++i) crc = (crc >> 8) ^ table[(crc ^ data[i]) & 0xFFu];
    return ~crc;
}

static bool in_range(uint32_t off, uint32_t len, uint32_t total)
{
    return off <= total && len <= total - off;
}

static bool section_fixed(const aoi_section_t *s, uint32_t record)
{
    return record && s->size % record == 0 && s->size / record == s->count;
}

bool aoi_pack_probe(const uint8_t *base, uint32_t mapped, uint32_t *total,
                    char *err, size_t cap)
{
    if (err && cap) err[0] = 0;
    if (!base || mapped < AOI_HEADER_SIZE || memcmp(base, AOI_PACK_MAGIC, 8) != 0) {
        if (err) snprintf(err, cap, "内容包魔数无效");
        return false;
    }
    const uint16_t version = rd16(base + 8);
    const uint16_t header = rd16(base + 10);
    const uint32_t size = rd32(base + 12);
    const uint16_t sections = rd16(base + 16);
    if (version != AOI_PACK_VERSION || header != AOI_HEADER_SIZE ||
        sections != AOI_SECTION_COUNT || size < AOI_HEADER_SIZE ||
        size > mapped || size < AOI_HEADER_SIZE + AOI_SECTION_ENTRY * sections) {
        if (err) snprintf(err, cap, "内容包版本/长度无效");
        return false;
    }
    uint32_t seen = 0;
    for (uint16_t i = 0; i < sections; ++i) {
        const uint8_t *p = base + AOI_HEADER_SIZE + i * AOI_SECTION_ENTRY;
        const uint16_t type = rd16(p);
        const uint32_t off = rd32(p + 4);
        const uint32_t n = rd32(p + 8);
        if (type != i || type >= AOI_SECTION_COUNT || (seen & (1u << type)) ||
            off < AOI_HEADER_SIZE + AOI_SECTION_ENTRY * sections ||
            !in_range(off, n, size)) {
            if (err) snprintf(err, cap, "内容包目录越界");
            return false;
        }
        seen |= 1u << type;
    }
    if (seen != ((1u << AOI_SECTION_COUNT) - 1u)) {
        if (err) snprintf(err, cap, "内容包目录缺段");
        return false;
    }
    if (total) *total = size;
    return true;
}

static bool check_section_crc(aoi_pack_t *pk, int type, char *err, size_t cap)
{
    const aoi_section_t *s = (const aoi_section_t *)(pk->base + AOI_HEADER_SIZE +
                                                     type * AOI_SECTION_ENTRY);
    if (aoi_crc32(pk->base + s->offset, s->size) != s->crc) {
        if (err) snprintf(err, cap, "内容包段 CRC 失败");
        return false;
    }
    return true;
}

bool aoi_pack_load(aoi_pack_t *pk, const uint8_t *base, uint32_t mapped,
                   char *err, size_t cap)
{
    if (err && cap) err[0] = 0;
    if (!pk) return false;
    uint32_t total = 0;
    if (!aoi_pack_probe(base, mapped, &total, err, cap)) return false;

    // Use the caller-owned pack object directly: aoi_pack_t is ~37 KB and
    // must never be a stack temporary on the 8 KB main task stack.
    aoi_pack_t *t = pk;
    memset(t, 0, sizeof(*t));
    t->base = base;
    t->mapped = mapped;
    t->total = total;
    t->text_cache_block = -1;
    t->text_status = AOI_TEXT_OK;

    for (uint16_t i = 0; i < AOI_SECTION_COUNT; ++i) {
        const uint8_t *p = base + AOI_HEADER_SIZE + i * AOI_SECTION_ENTRY;
        const uint16_t type = rd16(p);
        const uint32_t off = rd32(p + 4);
        const uint32_t size = rd32(p + 8);
        const uint32_t count = rd32(p + 12);
        t->sec[type] = base + off;
        t->sec_size[type] = size;
        t->sec_count[type] = count;
    }

    const aoi_section_t *meta_s = (const aoi_section_t *)(base + AOI_HEADER_SIZE +
                                                          AOI_SEC_META * AOI_SECTION_ENTRY);
    if (meta_s->size < sizeof(aoi_meta_t)) {
        if (err) snprintf(err, cap, "内容包元数据过短");
        return false;
    }
    const aoi_meta_t *m = (const aoi_meta_t *)t->sec[AOI_SEC_META];

    if (t->sec_count[AOI_SEC_FRAMES] != m->frame_count ||
        t->sec_count[AOI_SEC_CHUNKS] != m->chunk_count ||
        t->sec_count[AOI_SEC_NODES] != m->node_count ||
        t->sec_count[AOI_SEC_CHOICES] != m->choice_count ||
        t->sec_count[AOI_SEC_VISUAL_RUNS] != m->visual_run_count ||
        t->sec_count[AOI_SEC_VISUAL_OFFSETS] != m->visual_count ||
        t->sec_count[AOI_SEC_SPRITE_VISUALS] != m->sprite_visual_count ||
        t->sec_count[AOI_SEC_IMAGES] != m->image_count ||
        t->sec_count[AOI_SEC_OP_TABLE] != m->op_count ||
        t->sec_count[AOI_SEC_AUDIO] != m->audio_count ||
        t->sec_count[AOI_SEC_GALLERY_GROUPS] != m->gallery_group_count ||
        t->sec_count[AOI_SEC_GALLERY_ITEMS] != m->gallery_item_count ||
        t->sec_count[AOI_SEC_TEXT_INDEX] != m->text_block_count) {
        if (err) snprintf(err, cap, "内容包计数不一致");
        return false;
    }
    if (!section_fixed((const aoi_section_t *)(base + AOI_HEADER_SIZE + AOI_SEC_FRAMES * 24), 2) ||
        !section_fixed((const aoi_section_t *)(base + AOI_HEADER_SIZE + AOI_SEC_CHUNKS * 24), sizeof(aoi_chunk_t)) ||
        !section_fixed((const aoi_section_t *)(base + AOI_HEADER_SIZE + AOI_SEC_NODES * 24), sizeof(aoi_node_t)) ||
        !section_fixed((const aoi_section_t *)(base + AOI_HEADER_SIZE + AOI_SEC_CHOICES * 24), sizeof(aoi_choice_t)) ||
        !section_fixed((const aoi_section_t *)(base + AOI_HEADER_SIZE + AOI_SEC_VISUAL_RUNS * 24), sizeof(aoi_visual_run_t)) ||
        !section_fixed((const aoi_section_t *)(base + AOI_HEADER_SIZE + AOI_SEC_VISUAL_OFFSETS * 24), 4) ||
        !section_fixed((const aoi_section_t *)(base + AOI_HEADER_SIZE + AOI_SEC_SPRITE_VISUALS * 24), sizeof(aoi_sprite_visual_t)) ||
        !section_fixed((const aoi_section_t *)(base + AOI_HEADER_SIZE + AOI_SEC_IMAGES * 24), sizeof(aoi_image_t)) ||
        !section_fixed((const aoi_section_t *)(base + AOI_HEADER_SIZE + AOI_SEC_OP_TABLE * 24), sizeof(aoi_op_t)) ||
        !section_fixed((const aoi_section_t *)(base + AOI_HEADER_SIZE + AOI_SEC_AUDIO * 24), sizeof(aoi_audio_t)) ||
        !section_fixed((const aoi_section_t *)(base + AOI_HEADER_SIZE + AOI_SEC_GALLERY_GROUPS * 24), sizeof(aoi_gallery_t)) ||
        !section_fixed((const aoi_section_t *)(base + AOI_HEADER_SIZE + AOI_SEC_GALLERY_ITEMS * 24), 2) ||
        !section_fixed((const aoi_section_t *)(base + AOI_HEADER_SIZE + AOI_SEC_JPEG_PRE_TABLE * 24), 8) ||
        !section_fixed((const aoi_section_t *)(base + AOI_HEADER_SIZE + AOI_SEC_JPEG_SOF_TABLE * 24), 8) ||
        !section_fixed((const aoi_section_t *)(base + AOI_HEADER_SIZE + AOI_SEC_JPEG_DHT_TABLE * 24), 8) ||
        !section_fixed((const aoi_section_t *)(base + AOI_HEADER_SIZE + AOI_SEC_JPEG_SOS_TABLE * 24), 8) ||
        !section_fixed((const aoi_section_t *)(base + AOI_HEADER_SIZE + AOI_SEC_TEXT_INDEX * 24), sizeof(aoi_text_block_t))) {
        if (err) snprintf(err, cap, "内容包记录尺寸不一致");
        return false;
    }
    if (m->start_node >= m->node_count || m->true_node >= m->node_count ||
        m->art_w == 0 || m->art_w > AOI_ART_W || m->art_h == 0 || m->art_h > AOI_ART_H ||
        m->op_w == 0 || m->op_w > AOI_ART_W || m->op_h == 0 || m->op_h > AOI_ART_H ||
        m->line_16 == 0 || m->line_20 == 0) {
        if (err) snprintf(err, cap, "内容包元数据越界");
        return false;
    }

    t->meta = m;
    t->text_index = (const aoi_text_block_t *)t->sec[AOI_SEC_TEXT_INDEX];
    t->text_data = t->sec[AOI_SEC_TEXT_DATA];
    t->frames = (const uint16_t *)t->sec[AOI_SEC_FRAMES];
    t->chunks = (const aoi_chunk_t *)t->sec[AOI_SEC_CHUNKS];
    t->nodes = (const aoi_node_t *)t->sec[AOI_SEC_NODES];
    t->choices = (const aoi_choice_t *)t->sec[AOI_SEC_CHOICES];
    t->visual_runs = (const aoi_visual_run_t *)t->sec[AOI_SEC_VISUAL_RUNS];
    t->visual_offsets = (const uint32_t *)t->sec[AOI_SEC_VISUAL_OFFSETS];
    t->visual_data = t->sec[AOI_SEC_VISUAL_DATA];
    t->sprite_visuals = (const aoi_sprite_visual_t *)t->sec[AOI_SEC_SPRITE_VISUALS];
    t->images = (const aoi_image_t *)t->sec[AOI_SEC_IMAGES];
    t->image_data = t->sec[AOI_SEC_IMAGE_DATA];
    t->op_table = (const aoi_op_t *)t->sec[AOI_SEC_OP_TABLE];
    t->op_data = t->sec[AOI_SEC_OP_DATA];
    t->audio = (const aoi_audio_t *)t->sec[AOI_SEC_AUDIO];
    t->audio_index = t->sec[AOI_SEC_AUDIO_INDEX];
    t->audio_packets = t->sec[AOI_SEC_AUDIO_PACKETS];
    t->gallery_groups = (const aoi_gallery_t *)t->sec[AOI_SEC_GALLERY_GROUPS];
    t->gallery_items = (const uint16_t *)t->sec[AOI_SEC_GALLERY_ITEMS];

    // Metadata CRCs: large payload sections use their per-record CRC instead.
    const int checked[] = {
        AOI_SEC_META, AOI_SEC_STRS, AOI_SEC_TEXT_INDEX, AOI_SEC_FRAMES, AOI_SEC_CHUNKS,
        AOI_SEC_NODES, AOI_SEC_CHOICES, AOI_SEC_VISUAL_RUNS, AOI_SEC_VISUAL_OFFSETS,
        AOI_SEC_VISUAL_DATA, AOI_SEC_SPRITE_VISUALS, AOI_SEC_IMAGES,
        AOI_SEC_JPEG_PRE_TABLE, AOI_SEC_JPEG_PRE_DATA, AOI_SEC_JPEG_SOF_TABLE,
        AOI_SEC_JPEG_SOF_DATA, AOI_SEC_JPEG_DHT_TABLE, AOI_SEC_JPEG_DHT_DATA,
        AOI_SEC_JPEG_SOS_TABLE, AOI_SEC_JPEG_SOS_DATA, AOI_SEC_OP_TABLE,
        AOI_SEC_AUDIO, AOI_SEC_AUDIO_INDEX, AOI_SEC_AUDIO_PACKETS, AOI_SEC_GALLERY_GROUPS,
        AOI_SEC_GALLERY_ITEMS,
    };
    for (size_t i = 0; i < sizeof(checked) / sizeof(checked[0]); ++i) {
        if (!check_section_crc(t, checked[i], err, cap)) return false;
    }

    // Bounded per-record checks: offsets/lengths must fit before any use.
    for (uint32_t i = 0; i < m->image_count; ++i) {
        const aoi_image_t *im = &t->images[i];
        if (!in_range(im->entropy_off, im->entropy_len, t->sec_size[AOI_SEC_IMAGE_DATA]) ||
            (im->alpha_len && (!in_range(im->alpha_off, im->alpha_len,
                                         t->sec_size[AOI_SEC_IMAGE_DATA]) ||
                               im->alpha_raw == 0 || im->alpha_raw > AOI_ALPHA_MAX ||
                               im->alpha_raw != ((uint32_t)im->w * im->h + 1u) / 2u)) ||
            im->w == 0 || im->h == 0 || im->kind > AOI_IMAGE_FACE) {
            if (err) snprintf(err, cap, "内容包图片记录越界");
            return false;
        }
    }
    for (uint32_t i = 0; i < m->sprite_visual_count; ++i) {
        const aoi_sprite_visual_t *s = &t->sprite_visuals[i];
        if ((s->body != AOI_NONE16 && s->body >= m->image_count) ||
            (s->face != AOI_NONE16 && s->face >= m->image_count)) {
            if (err) snprintf(err, cap, "内容包立绘记录越界");
            return false;
        }
    }
    for (uint32_t i = 0; i < m->visual_count; ++i) {
        const uint32_t off = t->visual_offsets[i];
        if (off + 4 > t->sec_size[AOI_SEC_VISUAL_DATA]) {
            if (err) snprintf(err, cap, "内容包视觉记录越界");
            return false;
        }
        const uint8_t *r = t->visual_data + off;
        const uint16_t bg = rd16(r);
        const uint8_t count = r[2];
        if (bg >= m->image_count || count > 5 ||
            off + 4u + count * sizeof(aoi_visual_inst_t) > t->sec_size[AOI_SEC_VISUAL_DATA]) {
            if (err) snprintf(err, cap, "内容包视觉状态越界");
            return false;
        }
    }
    for (uint32_t i = 0; i < m->gallery_item_count; ++i) {
        if (t->gallery_items[i] >= m->image_count) {
            if (err) snprintf(err, cap, "内容包鉴赏记录越界");
            return false;
        }
    }
    for (uint32_t i = 0; i < m->op_count; ++i) {
        const aoi_op_t *o = &t->op_table[i];
        if (!in_range(o->entropy_off, o->entropy_len, t->sec_size[AOI_SEC_OP_DATA])) {
            if (err) snprintf(err, cap, "内容包 OP 记录越界");
            return false;
        }
    }
    for (uint32_t i = 0; i < m->audio_count; ++i) {
        const aoi_audio_t *a = &t->audio[i];
        if (a->rate != 48000 || a->channels != 1 || a->packets == 0 ||
            a->packets > t->sec_size[AOI_SEC_AUDIO_INDEX] / 2u ||
            !in_range(a->packet_index, a->packets * 2u, t->sec_size[AOI_SEC_AUDIO_INDEX])) {
            if (err) snprintf(err, cap, "内容包音频记录越界");
            return false;
        }
        uint64_t sum = 0;
        for (uint32_t k = 0; k < a->packets; ++k) {
            const uint16_t n = rd16(t->audio_index + a->packet_index + k * 2u);
            if (!n) {
                if (err) snprintf(err, cap, "内容包音频空包");
                return false;
            }
            sum += n;
        }
        if (sum > t->sec_size[AOI_SEC_AUDIO_PACKETS] ||
            !in_range(a->data_off, (uint32_t)sum, t->sec_size[AOI_SEC_AUDIO_PACKETS])) {
            if (err) snprintf(err, cap, "内容包音频包体越界");
            return false;
        }
    }

    // Content identity for save/progress transaction checks. This is a
    // 64-bit FNV-1a identity over the declared pack bytes, not a crypto hash.
    uint64_t pack_id = 1469598103934665603ULL;
    for (uint32_t i = 0; i < total; ++i) {
        pack_id ^= base[i];
        pack_id *= 1099511628211ULL;
    }
    t->pack_id = pack_id;
    t->valid = true;
#ifdef ESP_PLATFORM
    ESP_LOGI(TAG, "pack ok: %u B, %u frames, %u images, %u op, %u audio",
             (unsigned)total, (unsigned)m->frame_count, (unsigned)m->image_count,
             (unsigned)m->op_count, (unsigned)m->audio_count);
#endif
    return true;
}

const char *aoi_pack_str(const aoi_pack_t *pk, uint32_t off)
{
    if (!pk || !pk->valid || off >= pk->sec_size[AOI_SEC_STRS]) return "";
    const uint8_t *p = pk->sec[AOI_SEC_STRS] + off;
    const uint8_t *end = pk->sec[AOI_SEC_STRS] + pk->sec_size[AOI_SEC_STRS];
    if (!memchr(p, 0, (size_t)(end - p))) return "";
    return (const char *)p;
}

const aoi_node_t *aoi_pack_node(const aoi_pack_t *pk, uint16_t index)
{
    return (pk && pk->valid && index < pk->meta->node_count) ? &pk->nodes[index] : NULL;
}
const aoi_chunk_t *aoi_pack_chunk(const aoi_pack_t *pk, uint16_t index)
{
    return (pk && pk->valid && index < pk->meta->chunk_count) ? &pk->chunks[index] : NULL;
}
const aoi_choice_t *aoi_pack_choice(const aoi_pack_t *pk, uint16_t index)
{
    return (pk && pk->valid && index < pk->meta->choice_count) ? &pk->choices[index] : NULL;
}
const aoi_image_t *aoi_pack_image(const aoi_pack_t *pk, uint16_t index)
{
    return (pk && pk->valid && index < pk->meta->image_count) ? &pk->images[index] : NULL;
}
const aoi_sprite_visual_t *aoi_pack_sprite_visual(const aoi_pack_t *pk, uint16_t index)
{
    return (pk && pk->valid && index < pk->meta->sprite_visual_count)
               ? &pk->sprite_visuals[index] : NULL;
}
const aoi_op_t *aoi_pack_op(const aoi_pack_t *pk, uint16_t index)
{
    return (pk && pk->valid && index < pk->meta->op_count) ? &pk->op_table[index] : NULL;
}
const aoi_audio_t *aoi_pack_audio(const aoi_pack_t *pk, uint16_t index)
{
    return (pk && pk->valid && index < pk->meta->audio_count) ? &pk->audio[index] : NULL;
}
const aoi_gallery_t *aoi_pack_gallery(const aoi_pack_t *pk, uint16_t index)
{
    return (pk && pk->valid && index < pk->meta->gallery_group_count)
               ? &pk->gallery_groups[index] : NULL;
}

uint16_t aoi_pack_visual_at(const aoi_pack_t *pk, uint32_t frame)
{
    if (!pk || !pk->valid || !pk->meta->visual_run_count || frame >= pk->meta->frame_count)
        return 0;
    uint32_t lo = 0, hi = pk->meta->visual_run_count;
    while (lo + 1 < hi) {
        const uint32_t mid = lo + (hi - lo) / 2;
        if (pk->visual_runs[mid].first_frame <= frame) lo = mid;
        else hi = mid;
    }
    return pk->visual_runs[lo].visual;
}

const uint8_t *aoi_pack_visual_record(const aoi_pack_t *pk, uint16_t visual,
                                      uint16_t *bg, uint8_t *count, uint16_t *bytes)
{
    if (!pk || !pk->valid || visual >= pk->meta->visual_count) return NULL;
    const uint32_t off = pk->visual_offsets[visual];
    if (off + 4 > pk->sec_size[AOI_SEC_VISUAL_DATA]) return NULL;
    const uint8_t *r = pk->visual_data + off;
    if (bg) *bg = rd16(r);
    if (count) *count = r[2];
    if (bytes) *bytes = (uint16_t)(4u + r[2] * sizeof(aoi_visual_inst_t));
    return r;
}

bool aoi_pack_visual_inst(const aoi_pack_t *pk, uint16_t visual, uint8_t index,
                          aoi_visual_inst_t *out)
{
    if (!out) return false;
    uint8_t count = 0;
    uint16_t bytes = 0;
    const uint8_t *r = aoi_pack_visual_record(pk, visual, NULL, &count, &bytes);
    if (!r || index >= count) return false;
    const uint8_t *p = r + 4 + index * sizeof(aoi_visual_inst_t);
    out->visual = rd16(p);
    out->x = rds16(p + 2);
    out->y = rds16(p + 4);
    out->w = rd16(p + 6);
    out->h = rd16(p + 8);
    return true;
}

static bool utf16_to_utf8(const uint8_t *p, uint32_t bytes, char *out, size_t cap)
{
    size_t used = 0;
    for (uint32_t i = 0; i + 1 < bytes; i += 2) {
        uint32_t cp = rd16(p + i);
        if (cp >= 0xD800 && cp <= 0xDBFF) {
            if (i + 3 >= bytes) return false;
            const uint32_t lo = rd16(p + i + 2);
            if (lo < 0xDC00 || lo > 0xDFFF) return false;
            cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
            i += 2;
        } else if (cp >= 0xDC00 && cp <= 0xDFFF) {
            return false;
        }
        uint8_t tmp[4];
        size_t n;
        if (cp < 0x80) {
            tmp[0] = (uint8_t)cp; n = 1;
        } else if (cp < 0x800) {
            tmp[0] = (uint8_t)(0xC0 | (cp >> 6));
            tmp[1] = (uint8_t)(0x80 | (cp & 0x3F)); n = 2;
        } else if (cp < 0x10000) {
            tmp[0] = (uint8_t)(0xE0 | (cp >> 12));
            tmp[1] = (uint8_t)(0x80 | ((cp >> 6) & 0x3F));
            tmp[2] = (uint8_t)(0x80 | (cp & 0x3F)); n = 3;
        } else {
            tmp[0] = (uint8_t)(0xF0 | (cp >> 18));
            tmp[1] = (uint8_t)(0x80 | ((cp >> 12) & 0x3F));
            tmp[2] = (uint8_t)(0x80 | ((cp >> 6) & 0x3F));
            tmp[3] = (uint8_t)(0x80 | (cp & 0x3F)); n = 4;
        }
        if (used + n + 1 > cap) return false;
        memcpy(out + used, tmp, n);
        used += n;
    }
    out[used] = 0;
    return true;
}

static const aoi_text_block_t *text_block_of(const aoi_pack_t *pk, uint32_t frame,
                                             uint32_t *block_index)
{
    const uint32_t n = pk->meta->text_block_count;
    if (!n) return NULL;
    uint32_t lo = 0, hi = n - 1;
    while (lo < hi) {
        const uint32_t mid = lo + (hi - lo + 1) / 2;
        if (pk->text_index[mid].first_frame <= frame) lo = mid;
        else hi = mid - 1;
    }
    if (pk->text_index[lo].first_frame > frame) return NULL;
    if (block_index) *block_index = lo;
    return &pk->text_index[lo];
}

aoi_text_result_t aoi_pack_text_result(const aoi_pack_t *pk)
{
    return pk ? pk->text_status : AOI_TEXT_FAILED;
}

static bool unpack_text(const aoi_pack_t *pk, uint32_t frame, char *speaker, size_t speaker_cap,
                   char *body, size_t body_cap)
{
    if (speaker && speaker_cap) speaker[0] = 0;
    if (body && body_cap) body[0] = 0;
    if (!pk || !pk->valid || !speaker || !body || !speaker_cap || !body_cap ||
        frame >= pk->meta->frame_count) {
        if (pk) ((aoi_pack_t *)pk)->text_status = AOI_TEXT_FAILED;
        return false;
    }
    uint32_t block_index = 0;
    const aoi_text_block_t *b = text_block_of(pk, frame, &block_index);
    if (!b || b->raw_len > AOI_TEXT_BLOCK_MAX || b->raw_len < 4 ||
        !in_range(b->data_off, b->compressed_len, pk->sec_size[AOI_SEC_TEXT_DATA])) {
        ((aoi_pack_t *)pk)->text_status = AOI_TEXT_FAILED;
        return false;
    }
    aoi_pack_t *mut = (aoi_pack_t *)pk;
    if (mut->text_cache_block != (int)block_index) {
        size_t in_len = b->compressed_len;
        size_t out_len = AOI_TEXT_BLOCK_MAX;
        tinfl_init(&s_inflate);
        const tinfl_status st = tinfl_decompress(
            &s_inflate, pk->text_data + b->data_off, &in_len, mut->cache,
            mut->cache, &out_len,
            TINFL_FLAG_USING_NON_WRAPPING_OUTPUT_BUF);
        if (st != TINFL_STATUS_DONE || in_len != b->compressed_len ||
            out_len != b->raw_len || aoi_crc32(mut->cache, out_len) != b->raw_crc) {
            mut->text_cache_block = -1;
            mut->text_status = AOI_TEXT_FAILED;
            return false;
        }
        mut->text_cache_block = (int)block_index;
    }
    const uint32_t off = pk->frames[frame];
    if (off + 2 > b->raw_len) {
        mut->text_status = AOI_TEXT_FAILED;
        return false;
    }
    const uint8_t *raw = mut->cache;
    uint32_t p = off;
    while (p + 1 < b->raw_len && rd16(raw + p) != 0) p += 2;
    if (p + 1 >= b->raw_len) {
        mut->text_status = AOI_TEXT_FAILED;
        return false;
    }
    const uint32_t speaker_bytes = p - off;
    p += 2;
    const uint32_t body_start = p;
    while (p + 1 < b->raw_len && rd16(raw + p) != 0) p += 2;
    if (p + 1 >= b->raw_len) {
        mut->text_status = AOI_TEXT_FAILED;
        return false;
    }
    if (!utf16_to_utf8(raw + off, speaker_bytes, speaker, speaker_cap) ||
        !utf16_to_utf8(raw + body_start, p - body_start, body, body_cap)) {
        mut->text_status = AOI_TEXT_FAILED;
        return false;
    }
    mut->text_status = body[0] ? AOI_TEXT_OK : AOI_TEXT_EMPTY;
    return mut->text_status == AOI_TEXT_OK;
}

bool aoi_pack_text(const aoi_pack_t *pk, uint32_t frame, char *speaker, size_t speaker_cap,
                   char *body, size_t body_cap)
{
    if (!aoi_pack_scratch_acquire(pk, AOI_SCRATCH_READER, AOI_TEXT_BLOCK_MAX)) {
        if (pk) ((aoi_pack_t *)pk)->text_status = AOI_TEXT_FAILED;
        return false;
    }
    const bool ok = unpack_text(pk, frame, speaker, speaker_cap, body, body_cap);
    aoi_pack_scratch_release(pk, AOI_SCRATCH_READER);
    return ok;
}

static bool pool_ref(const aoi_pack_t *pk, const aoi_image_t *img, uint16_t pre,
                     uint16_t sof, uint16_t dht, aoi_jpeg_ref_t *out)
{
    const uint16_t pre_count = pk->sec_count[AOI_SEC_JPEG_PRE_TABLE];
    const uint16_t sof_count = pk->sec_count[AOI_SEC_JPEG_SOF_TABLE];
    const uint16_t dht_count = pk->sec_count[AOI_SEC_JPEG_DHT_TABLE];
    const uint16_t sos_count = pk->sec_count[AOI_SEC_JPEG_SOS_TABLE];
    (void)img;
    if (pre >= pre_count || sof >= sof_count || dht >= dht_count || !sos_count) return false;
    const uint8_t *pt = pk->sec[AOI_SEC_JPEG_PRE_TABLE];
    const uint8_t *st = pk->sec[AOI_SEC_JPEG_SOF_TABLE];
    const uint8_t *dt = pk->sec[AOI_SEC_JPEG_DHT_TABLE];
    const uint8_t *xt = pk->sec[AOI_SEC_JPEG_SOS_TABLE];
    const uint8_t *pd = pk->sec[AOI_SEC_JPEG_PRE_DATA];
    const uint8_t *sd = pk->sec[AOI_SEC_JPEG_SOF_DATA];
    const uint8_t *dd = pk->sec[AOI_SEC_JPEG_DHT_DATA];
    const uint8_t *xd = pk->sec[AOI_SEC_JPEG_SOS_DATA];
    if ((uint32_t)pre * 8u + 8u > pk->sec_size[AOI_SEC_JPEG_PRE_TABLE] ||
        (uint32_t)sof * 8u + 8u > pk->sec_size[AOI_SEC_JPEG_SOF_TABLE] ||
        (uint32_t)dht * 8u + 8u > pk->sec_size[AOI_SEC_JPEG_DHT_TABLE] ||
        sos_count != 1u || pk->sec_size[AOI_SEC_JPEG_SOS_TABLE] < 8u) {
        return false;
    }
    const uint32_t pre_off = rd32(pt + pre * 8);
    const uint32_t pre_len = rd32(pt + pre * 8 + 4);
    const uint32_t sof_off = rd32(st + sof * 8);
    const uint32_t sof_len = rd32(st + sof * 8 + 4);
    const uint32_t dht_off = rd32(dt + dht * 8);
    const uint32_t dht_len = rd32(dt + dht * 8 + 4);
    const uint32_t sos_off = rd32(xt);
    const uint32_t sos_len = rd32(xt + 4);
    if (!in_range(pre_off, pre_len, pk->sec_size[AOI_SEC_JPEG_PRE_DATA]) ||
        !in_range(sof_off, sof_len, pk->sec_size[AOI_SEC_JPEG_SOF_DATA]) ||
        !in_range(dht_off, dht_len, pk->sec_size[AOI_SEC_JPEG_DHT_DATA]) ||
        !in_range(sos_off, sos_len, pk->sec_size[AOI_SEC_JPEG_SOS_DATA])) {
        return false;
    }
    out->pre_len = pre_len;
    out->pre = pd + pre_off;
    out->sof_len = sof_len;
    out->sof = sd + sof_off;
    out->dht_len = dht_len;
    out->dht = dd + dht_off;
    out->sos_len = sos_len;
    out->sos = xd + sos_off;
    return true;
}

bool aoi_pack_jpeg_ref(const aoi_pack_t *pk, const aoi_image_t *img, aoi_jpeg_ref_t *out)
{
    if (!pk || !pk->valid || !img || !out) return false;
    if (img->entropy_off > pk->sec_size[AOI_SEC_IMAGE_DATA] ||
        img->entropy_len > pk->sec_size[AOI_SEC_IMAGE_DATA] - img->entropy_off)
        return false;
    if (!pool_ref(pk, img, img->pre, img->sof, img->dht, out)) return false;
    out->entropy = pk->image_data + img->entropy_off;
    out->entropy_len = img->entropy_len;
    return true;
}

bool aoi_pack_op_jpeg_ref(const aoi_pack_t *pk, uint16_t frame, aoi_jpeg_ref_t *out)
{
    if (!pk || !pk->valid || !out || frame >= pk->meta->op_count) return false;
    const aoi_op_t *o = &pk->op_table[frame];
    if (o->entropy_off > pk->sec_size[AOI_SEC_OP_DATA] ||
        o->entropy_len > pk->sec_size[AOI_SEC_OP_DATA] - o->entropy_off)
        return false;
    if (!pool_ref(pk, NULL, o->pre, o->sof, o->dht, out)) return false;
    out->entropy = pk->op_data + o->entropy_off;
    out->entropy_len = o->entropy_len;
    return true;
}

static bool unpack_alpha(const aoi_pack_t *pk, const aoi_image_t *img,
                    const uint8_t **raw, uint32_t *raw_len)
{
    if (raw) *raw = NULL;
    if (raw_len) *raw_len = 0;
    if (!pk || !pk->valid || !img || !raw || !raw_len || !img->alpha_len ||
        img->alpha_raw > AOI_ALPHA_MAX ||
        !in_range(img->alpha_off, img->alpha_len, pk->sec_size[AOI_SEC_IMAGE_DATA]))
        return false;
    if (aoi_crc32(pk->image_data + img->alpha_off, img->alpha_len) != img->alpha_crc)
        return false;
    aoi_pack_t *mut = (aoi_pack_t *)pk;
    size_t in_len = img->alpha_len;
    size_t out_len = AOI_ALPHA_MAX;
    tinfl_init(&s_inflate);
    const tinfl_status st = tinfl_decompress(
        &s_inflate, pk->image_data + img->alpha_off, &in_len, mut->cache,
        mut->cache, &out_len, TINFL_FLAG_USING_NON_WRAPPING_OUTPUT_BUF);
    if (st != TINFL_STATUS_DONE || in_len != img->alpha_len ||
        out_len != img->alpha_raw) return false;
    // The shared arena now holds alpha, not the text block.
    mut->text_cache_block = -1;
    *raw = mut->cache;
    *raw_len = (uint32_t)out_len;
    return true;
}

bool aoi_pack_alpha(const aoi_pack_t *pk, const aoi_image_t *img,
                    const uint8_t **raw, uint32_t *raw_len)
{
    if (raw) *raw = NULL;
    if (raw_len) *raw_len = 0;
    if (!aoi_pack_scratch_acquire(pk, AOI_SCRATCH_READER, AOI_ALPHA_MAX)) return false;
    const bool ok = unpack_alpha(pk, img, raw, raw_len);
    if (!ok) aoi_pack_scratch_release(pk, AOI_SCRATCH_READER);
    return ok;
}

bool aoi_pack_node_for_frame(const aoi_pack_t *pk, uint32_t frame, uint16_t *chunk,
                             uint16_t *node)
{
    if (!pk || !pk->valid || frame >= pk->meta->frame_count || !pk->meta->chunk_count)
        return false;
    uint32_t lo = 0, hi = pk->meta->chunk_count - 1;
    while (lo < hi) {
        const uint32_t mid = lo + (hi - lo + 1) / 2;
        if (pk->chunks[mid].first_frame <= frame) lo = mid;
        else hi = mid - 1;
    }
    if (pk->chunks[lo].first_frame > frame) return false;
    if (chunk) *chunk = (uint16_t)lo;
    if (node) *node = pk->chunks[lo].node;
    return true;
}

#ifdef ESP_PLATFORM
static const void *s_mapped;
static esp_partition_mmap_handle_t s_handle;
static uint32_t s_pack_len;

bool aoi_pack_mount(aoi_pack_t *pk, char *err, size_t cap)
{
    if (err && cap) err[0] = 0;
    const esp_partition_t *part = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, 0x40,
                                                           "assets");
    if (!part) {
        if (err) snprintf(err, cap, "内容包分区缺失");
        return false;
    }
    if (s_mapped) {
        esp_partition_munmap(s_handle);
        s_mapped = NULL;
        s_pack_len = 0;
    }
    esp_err_t e = esp_partition_mmap(part, 0, part->size, ESP_PARTITION_MMAP_DATA,
                                     &s_mapped, &s_handle);
    if (e != ESP_OK || !s_mapped) {
        if (err) snprintf(err, cap, "内容包映射失败");
        return false;
    }
    uint32_t total = 0;
    if (!aoi_pack_probe((const uint8_t *)s_mapped, part->size, &total, err, cap) ||
        !aoi_pack_load(pk, (const uint8_t *)s_mapped, total, err, cap)) {
        ESP_LOGE(TAG, "pack rejected: %s", err ? err : "?");
        esp_partition_munmap(s_handle);
        s_mapped = NULL;
        return false;
    }
    s_pack_len = total;
    return true;
}

void aoi_pack_unmount(aoi_pack_t *pk)
{
    s_inflate = (tinfl_decompressor){0};
    if (s_mapped) {
        esp_partition_munmap(s_handle);
        s_mapped = NULL;
        s_pack_len = 0;
    }
    if (pk) memset(pk, 0, sizeof(*pk));
}
#else
bool aoi_pack_mount(aoi_pack_t *pk, char *err, size_t cap)
{
    (void)pk;
    if (err) snprintf(err, cap, "host build has no flash partition");
    return false;
}
void aoi_pack_unmount(aoi_pack_t *pk) { if (pk) memset(pk, 0, sizeof(*pk)); }
#endif

void aoi_pack_release(aoi_pack_t *pk)
{
    if (pk) {
        pk->valid = false;
        pk->text_cache_block = -1;
    }
}
