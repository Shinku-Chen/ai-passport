#include "gal_sprite_test_helpers.h"
// Independent reproduction of the upstream clipped face-sheet viewport.
static void face_viewport_checks(void)
{
    static gal_pack_t pk;
    static const uint8_t body[] = {120,218,243,245,52,100,98,97,96,97,96,248,15,132,48,192,200,8,193,12,12,12,0,69,93,2,212};
    static const uint8_t face[] = {120,218,243,245,52,100,226,96,224,96,248,207,0,66,12,12,140,36,0,152,106,100,93,0,215,116,3,20};
    static const uint8_t port_table[] = {1,0,0,0,0,0,27,0,0,0,4,0,4,0};
    static const uint8_t face_table[] = {1,0,0,0,0,0,28,0,0,0,8,0,8,0};
    static const uint8_t sprite[] = {0,0,4,0,4,0,0,0,0,0,255,1,2,0,2,0,1,0,1,0,252,255,251,255,0,0};
    static const gal_art_t art = {0, 1};
    pk.has_media = true; pk.port_blob = body; pk.port_blob_len = sizeof(body);
    pk.face_blob = face; pk.face_blob_len = sizeof(face);
    pk.port_table = port_table; pk.port_count = 1;
    pk.face_table = face_table; pk.face_count = 1;
    pk.arts = &art; pk.art_count = 1; pk.spr_table = sprite; pk.sprite_count = 1;
    gal_media_release();
    gal_media_stage_t *stage = gal_media_stage(&pk, 0xffff, 0);
    CHECK(stage != NULL, "face-sheet viewport composes");
    if (stage) {
        const uint16_t *pixels = (const uint16_t *)stage->strips[0]->data;
        unsigned bad = 0;
        for (int y = 0; y < 4; y++) for (int x = 0; x < 4; x++) {
            const uint16_t expected = (x >= 1 && x <= 2 && y >= 1 && y <= 2) ? 0xf800 : 0x07e0;
            if (pixels[y * 225 + x] != expected) bad++;
        }
        printf("FACE_VIEWPORT bad_pixels=%u\n", bad);
        CHECK(bad == 0, "face fills the body head hole at viewport, not atlas-shifted destination");
    }
    gal_media_release(); gal_pack_release(&pk);
}

// Included by the production 32-bit app harness; optional dumps feed independent oracles.
static void indexed_format_negatives(void)
{
    static const uint8_t valid[] = {120,218,243,245,12,226,96,98,96,100,248,207,192,128,23,51,252,0,0,199,77,9,228};
    static const uint8_t predictor[] = {120,218,243,245,12,226,96,98,96,100,248,207,192,160,0,196,12,184,48,195,15,0,203,45,10,4};
    static const uint8_t count[] = {120,218,243,245,12,98,103,98,96,100,248,207,192,128,23,51,252,0,0,199,38,9,227};
    static const uint8_t trailing[] = {120,218,243,245,12,226,96,98,96,100,248,207,192,128,23,51,252,136,0,0,209,137,10,60};
    uint8_t table[14] = {1,0};
    table[10] = 2; table[12] = 1; // width/height in the 12-byte blob record
    gal_image_t img;
    table[6] = sizeof(valid);
    CHECK(gal_pack_image(&app.pack, valid, sizeof(valid), table, 1, 0, &img), "MIR valid validation");
    CHECK(gal_image_alpha(&img, img.pixels[0]) == 0 && gal_image_alpha(&img, img.pixels[1]) == 255, "MIR source endpoints exact");
    table[6] = sizeof(predictor);
    CHECK(!gal_pack_image(&app.pack, predictor, sizeof(predictor), table, 1, 0, &img), "MIR predictor validation");
    table[6] = sizeof(count);
    CHECK(!gal_pack_image(&app.pack, count, sizeof(count), table, 1, 0, &img), "MIR count validation");
    table[6] = sizeof(trailing);
    CHECK(!gal_pack_image(&app.pack, trailing, sizeof(trailing), table, 1, 0, &img), "MIR trailing validation");
    static const uint8_t columns[] = {120,218,243,245,12,19,96,102,96,98,96,248,207,192,32,248,142,147,65,233,174,16,131,241,25,105,6,151,221,42,12,161,171,116,25,210,102,154,49,148,119,216,51,116,148,123,48,204,76,11,100,88,21,26,197,176,219,37,153,225,140,113,14,195,93,165,82,134,119,130,117,64,173,237,12,31,191,20,137,50,127,3,0,65,1,24,143};
    table[6] = sizeof(columns); table[10] = 3; table[12] = 2;
    CHECK(gal_pack_image(&app.pack, columns, sizeof(columns), table, 1, 0, &img) && img.column_major,
          "MIV column-major validated");
    static const uint8_t expected_codes[6] = {0xf1,0x72,0x03,0xf4,0x15,0xf6};
    unsigned wrong_codes = 0;
    for (unsigned y=0;y<2;y++) for (unsigned x=0;x<3;x++)
        if (gal_image_code_at(&img,x,y)!=expected_codes[y*3+x]) wrong_codes++;
    CHECK(wrong_codes == 0, "MIV preserves independent 3x2 row-major code oracle");
    CHECK(gal_image_alpha(&img,gal_image_code_at(&img,0,0))==255 &&
          gal_image_alpha(&img,gal_image_code_at(&img,2,0))==0 &&
          gal_image_alpha(&img,gal_image_code_at(&img,1,1))==17,
          "MIV keeps opaque transparent and partial alpha");
}

static void real_composite_dump(void)
{
    const char *path = getenv("MAHOYO_COMPOSITE_DUMP");
    if (!path) return;
    FILE *dump = fopen(path,"wb"); CHECK(dump != NULL,"composite dump opened");
    if (!dump) return;
    for (uint16_t art=0;art<app.pack.art_count;art++) {
        gal_media_release();
        const gal_media_stage_t *stage = gal_media_stage(&app.pack,0xffff,art);
        CHECK(stage != NULL,"every real art set composes");
        if (!stage) { fclose(dump); return; }
        const uint32_t crc=gal_crc32(stage->strips[0]->data,225u*127u*2u);
        fwrite(&crc,4,1,dump);
    }
    fclose(dump);
    path=getenv("MAHOYO_SPR_DUMP");
    if (path) {
        dump=fopen(path,"wb"); CHECK(dump!=NULL,"sprite dump opened");
        if (dump) {
            for (uint16_t i=0;i<app.pack.sprite_count;i++) {
                gal_sprite_t sp; CHECK(gal_pack_sprite(&app.pack,i,&sp),"sprite block decodes");
                uint8_t encoded[26]; test_sprite_encode(encoded,&sp); fwrite(encoded,26,1,dump);
            }
            fclose(dump);
        }
    }
    gal_media_release();
}

static void media_codec_checks(void)
{
    indexed_format_negatives();
    if (app.pack.spr_compressed) {
        uint8_t *table = (uint8_t *)app.pack.spr_table;
        const unsigned blocks = table[2] | ((unsigned)table[3] << 8);
        const unsigned head = 8 + blocks * 12;
        uint8_t *data = table + head;
        const uint8_t saved = data[0]; data[0] ^= 255;
        gal_sprite_t sp;
        CHECK(!gal_pack_sprite(&app.pack,0,&sp),"corrupt sprite zlib block rejected");
        gal_media_release();
        CHECK(!gal_media_stage(&app.pack,0xffff,0),"bad sprite never composes a partial stage");
        data[0] = saved;
        CHECK(gal_pack_sprite(&app.pack,0,&sp),"sprite block recovers after failure");
        gal_media_release();
    }
    const char *path = getenv("MAHOYO_CODEC_DUMP");
    FILE *dump = path ? fopen(path, "wb") : NULL;
    CHECK(!path || dump, "codec dump opened");
    unsigned images = 0, pixels = 0;
    for (int kind = 0; kind < 2; kind++) {
        const unsigned count = kind ? app.pack.face_count : app.pack.port_count;
        for (unsigned i = 0; i < count; i++) {
            gal_image_t image;
            const bool ok = gal_pack_image(&app.pack,
                kind ? app.pack.face_blob : app.pack.port_blob,
                kind ? app.pack.face_blob_len : app.pack.port_blob_len,
                kind ? app.pack.face_table : app.pack.port_table, count, i, &image);
            CHECK(ok, "indexed production decode");
            if (!ok) continue;
            const uint32_t head[5] = {(uint32_t)kind, i, image.w, image.h, image.alpha_index_bits};
            if (dump) fwrite(head, sizeof(head), 1, dump);
            for (size_t p = 0; p < (size_t)image.w * image.h; p++) {
                const uint8_t code = gal_image_code_at(&image, p % image.w, p / image.w);
                const uint8_t index = gal_image_index(&image, code);
                CHECK(index < image.palette_count, "decoded RGB index bounded");
                const uint8_t rgba[4] = {image.palette[index * 4], image.palette[index * 4 + 1],
                    image.palette[index * 4 + 2], gal_image_alpha(&image, code)};
                if (dump) fwrite(rgba, 4, 1, dump);
            }
            images++; pixels += (uint32_t)image.w * image.h;
        }
    }
    if (dump) fclose(dump);
    CHECK(images == 633, "all portraits and faces exercised");
    printf("ALPHA_PRODUCTION images=%u pixels=%u\n", images, pixels);
    path = getenv("MAHOYO_JPEG_DUMP");
    dump = path ? fopen(path, "wb") : NULL;
    CHECK(!path || dump, "JPEG dump opened");
    static uint16_t canvas[225 * 127];
    unsigned decoded = 0;
    for (int kind = 0; kind < 2; kind++) {
        const unsigned count = kind ? 2 : app.pack.bg_count;
        for (unsigned i = 0; i < count; i++) {
            uint32_t len;
            const uint8_t *jpeg = kind ? gal_pack_ui_jpeg(&app.pack, i, &len)
                                       : gal_pack_jpeg(&app.pack, i, &len);
            CHECK(jpeg != NULL, "JPEG references reconstruct with full CRC");
            if (!jpeg) continue;
            if (dump) { fwrite(&len, 4, 1, dump); fwrite(jpeg, len, 1, dump); }
            esp_jpeg_image_cfg_t cfg = {0};
            cfg.indata = (uint8_t *)jpeg; cfg.indata_size = len;
            cfg.outbuf = (uint8_t *)canvas; cfg.outbuf_size = sizeof(canvas);
            cfg.out_format = JPEG_IMAGE_FORMAT_RGB565; cfg.out_scale = JPEG_IMAGE_SCALE_0;
            esp_jpeg_image_output_t info = {0};
            CHECK(esp_jpeg_decode(&cfg, &info) == ESP_OK && info.width == 224 && info.height == 126,
                  "all JPEGs decode through production TJpgDec");
            decoded++;
        }
    }
    if (dump) fclose(dump);
    CHECK(decoded == 1621, "all background/CG/title JPEGs decoded");
    printf("JPEG_PRODUCTION images=%u\n", decoded);
    if (app.pack.meta.shared_jpeg) {
        uint32_t len;
        gal_blob_t rec = gal_pack_bg(&app.pack, 0);
        uint8_t *refs = (uint8_t *)app.pack.bg_blob + rec.off;
        const uint8_t saved_count = refs[0];
        refs[0] = 17;
        CHECK(!gal_pack_jpeg(&app.pack, 0, &len), "excess JPEG references rejected");
        refs[0] = saved_count;
        const uint8_t saved_id[2] = {refs[2], refs[3]};
        refs[2] = refs[3] = 255;
        CHECK(!gal_pack_jpeg(&app.pack, 0, &len), "out-of-range JPEG reference rejected");
        refs[2] = saved_id[0]; refs[3] = saved_id[1];
        uint8_t *table = (uint8_t *)app.pack.bg_table + 2;
        const uint8_t saved_off[4] = {table[0],table[1],table[2],table[3]};
        memset(table, 255, 4);
        CHECK(!gal_pack_jpeg(&app.pack, 0, &len), "out-of-range JPEG record rejected");
        memcpy(table, saved_off, 4);
        table[12] ^= 1;
        CHECK(!gal_pack_jpeg(&app.pack, 0, &len), "full reconstructed JPEG CRC mismatch rejected");
        table[12] ^= 1;
        CHECK(gal_pack_jpeg(&app.pack, 0, &len), "valid JPEG recovers after failures");
    }
}

static void font_codec_checks(void)
{
    extern const lv_font_t gal_cjk_16, gal_cjk_20;
    const char *path = getenv("MAHOYO_FONT_ORACLE");
    CHECK(path != NULL, "font oracle configured");
    FILE *f = path ? fopen(path, "rb") : NULL;
    CHECK(f != NULL, "font oracle opened");
    if (!f) return;
    int32_t head[7]; unsigned glyphs = 0, bad_pixels = 0;
    while (fread(head, sizeof(head), 1, f) == 1) {
        const lv_font_t *font = head[0] == 16 ? &gal_cjk_16 : &gal_cjk_20;
        lv_font_glyph_dsc_t g = {0};
        CHECK(lv_font_get_glyph_dsc(font, &g, head[1], 0), "LVGL glyph lookup");
        CHECK(g.box_w == head[3] && g.box_h == head[4] && g.ofs_x == head[5] && g.ofs_y == head[6],
              "LVGL glyph dimensions and offsets unchanged");
        lv_draw_buf_t *buf = NULL;
        if (g.box_w && g.box_h) {
            buf = lv_draw_buf_create(g.box_w, g.box_h, LV_COLOR_FORMAT_A8, 0);
            CHECK(buf != NULL && lv_font_get_glyph_bitmap(&g, buf) != NULL, "LVGL RLE decompression");
        }
        for (int y = 0; y < head[4]; y++) for (int x = 0; x < head[3]; x++) {
            const int want = fgetc(f);
            if (!buf || want == EOF || buf->data[y * buf->header.stride + x] != want) bad_pixels++;
        }
        if (buf) lv_draw_buf_destroy(buf);
        lv_font_glyph_release_draw_data(&g);
        glyphs++;
    }
    fclose(f);
    printf("FONT_LOSSLESS glyphs=%u bad_pixels=%u\n", glyphs, bad_pixels);
    CHECK(glyphs == 6868 && bad_pixels == 0, "every 16/20px glyph matches the independent nibble oracle");
}
