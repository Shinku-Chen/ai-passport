// main/gal/gal_media.c —— 舞台/CG 合成：160x90 画布 + 三条 160x30 分带。
//
// 为什么不是 320x180 整帧：无 PSRAM，禁止再开 115,200/153,600 B 连续缓冲。
// 这里只保留一块 160x90 RGB565 画布(28,800 B)，背景 JPEG 解到画布，立绘/表情用
// 调色板图合成进画布，再把画布切成三条 160x30(各 9,600 B，指向同一块内存)交给
// LVGL 以 pivot(0,0)+scale 512 整数放大 2 倍贴到 y=0/60/120。三条正好 180 行，
// 不缩放位置、不做整帧拷贝。
#include "gal_media.h"

#include "jpeg_decoder.h"

#include <string.h>

// 画布比可见区域多 1 列/1 行：LVGL 的 2x 变换在右/下边缘会少画 1 像素，
// 多出来的一列一行复制边缘像素，保证 0..319 / 0..179 全被覆盖。
#define DRAW_W 224
#define DRAW_H 126
#define CANVAS_W 225
#define CANVAS_H 127
#define STRIP_H 42

// 舞台画布与 OP 帧缓冲互斥（一个在阅读页，一个在 OP 页），共用同一块内存，
// 峰值 RAM 只按较大的画布(29,302 B)计，而不是两者相加(47,734 B)。
// 无 OP 视频：不再需要与 OP 帧 union，画布独占；峰值 225*127*2 = 57,150 B。
static uint16_t s_canvas[CANVAS_W * CANVAS_H];
static lv_image_dsc_t s_strips[3];
static lv_image_dsc_t s_view;
static uint16_t s_scale_cache;      // 上一次绘制的 (bg, art) 组合
static uint16_t s_bg_cache = 0xFFFF;
static uint16_t s_art_cache = 0xFFFF;
static bool s_valid;

static gal_media_stage_t s_stage;
static void canvas_changed(void)
{
    s_stage.generation++;
    if (!s_stage.generation) s_stage.generation++;
}


static inline uint16_t rgb565(uint8_t r, uint8_t g, uint8_t b)
{
    return (uint16_t)(((r & 0xF8u) << 8) | ((g & 0xFCu) << 3) | (b >> 3));
}

static inline void rgb565_split(uint16_t c, uint8_t *r, uint8_t *g, uint8_t *b)
{
    *r = (uint8_t)((c >> 11) & 0x1F) << 3;
    *g = (uint8_t)((c >> 5) & 0x3F) << 2;
    *b = (uint8_t)(c & 0x1F) << 3;
}

// 有符号裁剪：目标坐标可为负/越界，源坐标随之平移；完全在屏外直接返回。
static void blend_indexed(int dest_x, int dest_y, const gal_image_t *img,
                          int src_x, int src_y, int w, int h, uint8_t opacity)
{
    if (w <= 0 || h <= 0) return;
    if (dest_x < 0) { src_x -= dest_x; w += dest_x; dest_x = 0; }
    if (dest_y < 0) { src_y -= dest_y; h += dest_y; dest_y = 0; }
    if (src_x < 0) { dest_x -= src_x; w += src_x; src_x = 0; }
    if (src_y < 0) { dest_y -= src_y; h += src_y; src_y = 0; }
    if (src_x >= img->w || src_y >= img->h) return;
    if (src_x + w > img->w) w = img->w - src_x;
    if (src_y + h > img->h) h = img->h - src_y;
    if (dest_x >= DRAW_W || dest_y >= DRAW_H) return;
    if (dest_x + w > DRAW_W) w = DRAW_W - dest_x;
    if (dest_y + h > DRAW_H) h = DRAW_H - dest_y;
    if (w <= 0 || h <= 0) return;
    for (int y = 0; y < h; y++) {
        const size_t step = img->column_major ? img->h : 1u;
        const uint8_t *sp = img->pixels + (img->column_major
            ? (size_t)src_x * img->h + src_y + y
            : (size_t)(src_y + y) * img->w + src_x);
        uint16_t *dp = s_canvas + (size_t)(dest_y + y) * CANVAS_W + dest_x;
        for (int x = 0; x < w; x++) {
            const uint8_t code = sp[(size_t)x * step];
            const uint8_t idx = gal_image_index(img, code);
            if (idx >= img->palette_count) continue;
            const uint8_t *rgba = img->palette + (size_t)idx * 4u;
            uint32_t a = gal_image_alpha(img, code);
            if (opacity != 255) a = (a * opacity) / 255u;
            if (a == 0) continue;
            if (a == 255) {
                dp[x] = rgb565(rgba[0], rgba[1], rgba[2]);
            } else {
                uint8_t dr, dg, db;
                rgb565_split(dp[x], &dr, &dg, &db);
                const uint8_t r = (uint8_t)((rgba[0] * a + dr * (255 - a)) / 255);
                const uint8_t g = (uint8_t)((rgba[1] * a + dg * (255 - a)) / 255);
                const uint8_t b = (uint8_t)((rgba[2] * a + db * (255 - a)) / 255);
                dp[x] = rgb565(r, g, b);
            }
        }
    }
}

// 把紧排的 160x90 RGB565 展开到 161 步长的 canvas，并复制最右列/最下行作 guard。
// decode_bg 与标题封面必须走同一条路径，否则 161 步长的 descriptor 会错位。
static void expand_to_canvas(void)
{
    for (int y = DRAW_H - 1; y >= 0; y--) {
        memmove(&s_canvas[(size_t)y * CANVAS_W], &s_canvas[(size_t)y * DRAW_W],
                DRAW_W * sizeof(uint16_t));
    }
    for (int y = 0; y < DRAW_H; y++) {
        s_canvas[(size_t)y * CANVAS_W + DRAW_W] = s_canvas[(size_t)y * CANVAS_W + DRAW_W - 1];
    }
    memcpy(&s_canvas[(size_t)DRAW_H * CANVAS_W], &s_canvas[(size_t)(DRAW_H - 1) * CANVAS_W],
           CANVAS_W * sizeof(uint16_t));
}

static void clear_canvas(void)
{
    memset(s_canvas, 0, sizeof(s_canvas));
}

static bool decode_bg(gal_pack_t *pk, uint16_t bg)
{
    // 0xFFFF = 源里就是空背景（story 文本 b=''）：合法的空舞台，不是坏资源。
    if (bg == 0xFFFF) {
        clear_canvas();
        return true;
    }
    uint32_t len;
    const uint8_t *data = gal_pack_jpeg(pk, bg, &len);
    if (!data) return false;
    esp_jpeg_image_cfg_t cfg = {0};
    cfg.indata = (uint8_t *)data;
    cfg.indata_size = len;
    cfg.outbuf = (uint8_t *)s_canvas;
    cfg.outbuf_size = sizeof(s_canvas);
    cfg.out_format = JPEG_IMAGE_FORMAT_RGB565;
    cfg.out_scale = JPEG_IMAGE_SCALE_0;
    esp_jpeg_image_output_t info = {0};
    if (esp_jpeg_decode(&cfg, &info) != ESP_OK) return false;
    if (info.width != DRAW_W || info.height != DRAW_H) return false;
    expand_to_canvas();
    return true;
}

// 返回 false 表示有立绘/表情资源解不出来：调用方必须报错并停止推进，
// 不能悄悄少画一个人当没事发生。
static bool draw_art(gal_pack_t *pk, uint16_t art)
{
    const gal_art_t *set = gal_pack_art(pk, art);
    if (!set) return false;
    for (uint16_t i = 0; i < set->sprite_count; i++) {
        gal_sprite_t sp;
        if (!gal_pack_sprite(pk, (uint16_t)(set->first_sprite + i), &sp)) return false;
        gal_image_t img;
        if (!gal_pack_image(pk, pk->port_blob, pk->port_blob_len, pk->port_table,
                            pk->port_count, sp.src, &img)) {
            return false;
        }
        blend_indexed(sp.left, sp.top, &img, 0, 0, img.w, img.h, sp.opacity);
        if (sp.patch && sp.face != 0xFFFF) {
            gal_image_t face;
            if (!gal_pack_image(pk, pk->face_blob, pk->face_blob_len, pk->face_table,
                                pk->face_count, sp.face, &face)) {
                return false;
            }
            // Source UI: the viewport is at patchLeft/Top; the atlas is shifted
            // *inside* it by imageLeft/Top. Negative atlas shifts select the face.
            blend_indexed(sp.patch_left, sp.patch_top, &face,
                          -sp.img_left, -sp.img_top, sp.patch_w, sp.patch_h, sp.opacity);
        }
    }
    return true;
}

static void setup_strips(void)
{
    // 每带 30 行、按 y=0/60/120 画 2x。LVGL 的双线性在带底会少画 1 行(第 59 行
    // 落在变换区域外)，所以前两带多带 1 行源数据(31 行)形成 2 行重叠；重叠处
    // 两带取的是同一段源像素，内容一致，只用于消除 1px 接缝。
    for (int i = 0; i < 3; i++) {
        const int rows = STRIP_H + 1;
        memset(&s_strips[i], 0, sizeof(s_strips[i]));
        s_strips[i].header.magic = LV_IMAGE_HEADER_MAGIC;
        s_strips[i].header.cf = LV_COLOR_FORMAT_RGB565;
        s_strips[i].header.w = CANVAS_W;
        s_strips[i].header.h = rows;
        s_strips[i].header.stride = CANVAS_W * 2;
        s_strips[i].data = (const uint8_t *)(s_canvas + (size_t)i * STRIP_H * CANVAS_W);
        s_strips[i].data_size = CANVAS_W * rows * 2;
    }
    s_stage.strips[0] = &s_strips[0];
    s_stage.strips[1] = &s_strips[1];
    s_stage.strips[2] = &s_strips[2];
    s_stage.count = 3;
    canvas_changed();
}

gal_media_stage_t *gal_media_stage(gal_pack_t *pk, uint16_t bg, uint16_t art)
{
    if (!pk || !pk->has_media) return NULL;
    if (!s_valid) {
        setup_strips();
        s_valid = true;
    }
    // 背景变了要重解码；背景没变但立绘变了，也必须回到干净背景再合成，
    // 否则上一帧的人物会残留在画布上。
    if (bg != s_bg_cache || art != s_art_cache) {
        if (!decode_bg(pk, bg)) return NULL;
        s_bg_cache = 0xFFFE;  // Publish the cache only after a complete composite.
        if (art != 0xFFFF) {
            if (!draw_art(pk, art)) {
                s_art_cache = 0xFFFF;
                return NULL;
            }
        }
        for (int y = 0; y < DRAW_H; y++)
            s_canvas[y * CANVAS_W + DRAW_W] = s_canvas[y * CANVAS_W + DRAW_W - 1];
        memcpy(s_canvas + DRAW_H * CANVAS_W, s_canvas + (DRAW_H - 1) * CANVAS_W, CANVAS_W * 2);
        s_bg_cache = bg;
        s_art_cache = art;
        canvas_changed();
    }
    s_scale_cache = bg;
    return &s_stage;
}

gal_media_cg_t *gal_media_cg(gal_pack_t *pk, uint16_t image)
{
    // CG 查看用同一块 160x90 画布，按 2 倍显示；返回单张 + 三条分带供 UI 选择。
    static gal_media_cg_t out;
    if (!pk || !pk->has_media) return NULL;
    if (!s_valid) {
        setup_strips();
        s_valid = true;
    }
    if (!decode_bg(pk, image)) return NULL;
    s_bg_cache = image;
    s_art_cache = 0xFFFF;
    canvas_changed();
    memset(&s_view, 0, sizeof(s_view));
    s_view.header.magic = LV_IMAGE_HEADER_MAGIC;
    s_view.header.cf = LV_COLOR_FORMAT_RGB565;
    s_view.header.w = CANVAS_W;
    s_view.header.h = CANVAS_H;
    s_view.header.stride = CANVAS_W * 2;
    s_view.data = (const uint8_t *)s_canvas;
    s_view.data_size = sizeof(s_canvas);
    out.image = &s_view;
    out.stage = &s_stage;
    return &out;
}

gal_media_stage_t *gal_media_title_theme(gal_pack_t *pk, uint16_t index)
{
    if (!pk || !pk->ui_blob || pk->ui_blob_len < 8) return NULL;
    uint32_t len;
    const uint8_t *data = gal_pack_ui_jpeg(pk, index, &len);
    if (!data) return NULL;
    if (!s_valid) {
        setup_strips();
        s_valid = true;
    }
    esp_jpeg_image_cfg_t cfg = {0};
    cfg.indata = (uint8_t *)data;
    cfg.indata_size = len;
    cfg.outbuf = (uint8_t *)s_canvas;
    cfg.outbuf_size = sizeof(s_canvas);
    cfg.out_format = JPEG_IMAGE_FORMAT_RGB565;
    cfg.out_scale = JPEG_IMAGE_SCALE_0;
    esp_jpeg_image_output_t info = {0};
    if (esp_jpeg_decode(&cfg, &info) != ESP_OK) return NULL;
    if (info.width != DRAW_W || info.height != DRAW_H) return NULL;
    // 与背景同一路径：160x90 → 161x91（含 guard 列/行），否则 stride 322 会错位。
    expand_to_canvas();
    s_bg_cache = 0xFFFE;
    s_art_cache = 0xFFFF;
    canvas_changed();
    return &s_stage;
}

gal_media_stage_t *gal_media_title(gal_pack_t *pk)
{
    return gal_media_title_theme(pk, 0);
}

// 本移植不含 OP 视频：不保留任何 OP 帧缓冲/描述符，调用方按 0 帧处理。


uint16_t gal_media_op_frames(const gal_pack_t *pk)
{
    return pk ? pk->op_count : 0;
}

const lv_image_dsc_t *gal_media_op(gal_pack_t *pk, uint16_t frame)
{
    (void)pk;
    (void)frame;
    return NULL;
}

void gal_media_release(void)
{
    s_valid = false;
    s_bg_cache = 0xFFFE;
    s_art_cache = 0xFFFE;
    canvas_changed();
}
