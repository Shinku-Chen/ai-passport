// tests/yahbs/stage_test.c —— 真实 pack/TJpgDec/条带合成 vs 独立 Pillow 参考。
#include "yahbs_image.h"
#include "yahbs_pack.h"
#include "yahbs_stage.h"

#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint32_t g_fail;
#define CHECK(cond, ...) do { if (!(cond)) { \
    fprintf(stderr, "FAIL %s:%d: ", __FILE__, __LINE__); \
    fprintf(stderr, __VA_ARGS__); fprintf(stderr, "\n"); g_fail++; } } while (0)

static uint32_t g_now_ms;
int64_t esp_timer_get_time(void) { return (int64_t)g_now_ms * 1000; }


bool bsp_display_visible_span(int32_t y, int32_t width, int32_t height,
                              int32_t radius, int32_t *x1, int32_t *x2)
{
    if (y < 0 || y >= height) return false;
    if (radius > width / 2) radius = width / 2;
    if (radius > height / 2) radius = height / 2;
    if (y >= radius && y < height - radius) {
        *x1 = 0; *x2 = width - 1; return true;
    }
    int32_t edge = y < radius ? radius - y : y - (height - 1 - radius);
    int32_t inset = 0;
    while ((inset + 1) * (inset + 1) + edge * edge <= radius * radius) inset++;
    *x1 = radius - inset; *x2 = width - radius + inset - 1;
    if (*x1 < 0) *x1 = 0;
    if (*x2 >= width) *x2 = width - 1;
    return *x1 <= *x2;
}

static uint8_t g_pack[8 * 1024 * 1024];
static uint16_t g_frame[320 * 180];

static uint32_t find_asset(const char *name)
{
    uint32_t id = 0;
    if (!yahbs_pack_find_asset(name, &id)) {
        fprintf(stderr, "asset not found: %s\n", name);
        exit(2);
    }
    return id;
}

typedef struct {
    const char *name;
    const char *bg;
    const char *figs[3];
    const char *from;
} scenario_t;

static void compare(const char *label, const uint16_t *got, const uint8_t *ref)
{
    double sum = 0;
    double mse = 0;
    int maxd = 0;
    int big = 0;
    for (int i = 0; i < 320 * 180; i++) {
        uint16_t a = got[i];
        uint16_t b = (uint16_t)(ref[i * 2] | (ref[i * 2 + 1] << 8));
        int ar = (a >> 11) & 0x1F, br = (b >> 11) & 0x1F;
        int ag = (a >> 5) & 0x3F, bg = (b >> 5) & 0x3F;
        int ab = a & 0x1F, bb = b & 0x1F;
        int dr = abs((ar << 3 | ar >> 2) - (br << 3 | br >> 2));
        int dg = abs((ag << 2 | ag >> 4) - (bg << 2 | bg >> 4));
        int db = abs((ab << 3 | ab >> 2) - (bb << 3 | bb >> 2));
        int d = dr > dg ? dr : dg;
        if (db > d) d = db;
        sum += d;
        mse += (double)dr * dr + (double)dg * dg + (double)db * db;
        if (d > maxd) maxd = d;
        if (d > 12) big++;
    }
    double mean = sum / (320.0 * 180.0);
    double psnr = mse <= 0 ? 99.0 : 10.0 * log10(255.0 * 255.0 / (mse / (3.0 * 320.0 * 180.0)));
    printf("%-8s psnr=%.2f max=%3d mean=%.2f big=%d\n", label, psnr, maxd, mean, big);
    CHECK(psnr >= 32.0, "%s PSNR %.2f (independent JPEG decoder)", label, psnr);
    CHECK(mean <= 6.0, "%s mean channel diff %.2f", label, mean);
    CHECK(big <= 320 * 180 / 20, "%s too many >12 diffs %d", label, big);
}

static void set_scene(const scenario_t *sc, uint32_t now, uint32_t dur)
{
    yahbs_stage_t st;
    memset(&st, 0, sizeof(st));
    st.bg = (int32_t)find_asset(sc->bg);
    for (int i = 0; i < 3; i++)
        st.fig[i] = sc->figs[i] ? (int32_t)find_asset(sc->figs[i]) : -1;
    st.logo = -1;
    st.rain = false;
    st.visible = true;
    char err[128] = {0};
    CHECK(yahbs_stage_begin(&st, dur, now, err, sizeof(err)), "%s begin: %s", sc->name, err);
}

int main(int argc, char **argv)
{
    if (argc < 3) {
        fprintf(stderr, "usage: %s pack ref_dir\n", argv[0]);
        return 2;
    }
    FILE *f = fopen(argv[1], "rb");
    if (!f) { perror("pack"); return 2; }
    size_t n = fread(g_pack, 1, sizeof(g_pack), f);
    fclose(f);
    char err[160] = {0};
    CHECK(yahbs_pack_load(g_pack, (uint32_t)n, err, sizeof(err)), "pack: %s", err);
    yahbs_stage_init();

    int image_assets = 0, strips = 0, alpha_strips = 0;
    for (uint32_t i = 0; i < yahbs_pack_asset_count(); i++) {
        yahbs_asset_t a;
        if (!yahbs_pack_asset(i, &a)) continue;
        if (a.kind != YAHBS_KIND_BG && a.kind != YAHBS_KIND_FIGURE &&
            a.kind != YAHBS_KIND_CG && a.kind != YAHBS_KIND_TITLE) continue;
        yahbs_image_t img;
        CHECK(yahbs_image_open(&a, &img), "%s open", yahbs_pack_str(a.name_off, NULL));
        CHECK(yahbs_image_validate(&img), "%s validate", yahbs_pack_str(a.name_off, NULL));
        image_assets++;
        strips += a.strip_count;
        if (a.kind == YAHBS_KIND_FIGURE) alpha_strips += a.strip_count;
    }
    printf("image assets validated: %d (%d strips, %d alpha)\n",
           image_assets, strips, alpha_strips);
    CHECK(image_assets == 49, "image asset count %d", image_assets);
    CHECK(strips == 21 * 9 + 28 * 9, "strip count %d", strips);

    const scenario_t scenarios[] = {
        {"single", "room_night.webp", {NULL, "claude/normal.webp", NULL}, NULL},
        {"stack", "classroom.webp",
         {"doubao/normal.webp", "gemini/smile.webp", "gpt/normal.webp"}, NULL},
        {"fade", "room_night.webp", {NULL, "claude/smile.webp", NULL}, "room_day.webp"},
        {"cg", "cg_beach_claude.webp", {NULL, NULL, NULL}, NULL},
    };
    for (size_t i = 0; i < sizeof(scenarios) / sizeof(scenarios[0]); i++) {
        const scenario_t *sc = &scenarios[i];
        g_now_ms = 1000;
        if (!strcmp(sc->name, "fade")) {
            scenario_t base = {"base", sc->from, {NULL, NULL, NULL}, NULL};
            set_scene(&base, 1000, 0);
            set_scene(sc, 1000, 1000);
            g_now_ms = 1500;
        } else {
            set_scene(sc, g_now_ms, 0);
        }
        memset(g_frame, 0, sizeof(g_frame));
        bool ok = yahbs_stage_render(g_frame, 0, 0, 319, 179, 320, g_now_ms);
        CHECK(ok, "%s render", sc->name);
        char path[512];
        snprintf(path, sizeof(path), "%s/%s.bin", argv[2], sc->name);
        FILE *rf = fopen(path, "rb");
        CHECK(rf != NULL, "reference %s", path);
        if (!rf) continue;
        uint8_t ref[320 * 180 * 2];
        size_t rn = fread(ref, 1, sizeof(ref), rf);
        fclose(rf);
        CHECK(rn == sizeof(ref), "reference size");
        compare(sc->name, g_frame, ref);
        char gotpath[512];
        snprintf(gotpath, sizeof(gotpath), "%s/got_%s.bin", argv[2], sc->name);
        FILE *gf = fopen(gotpath, "wb");
        if (gf) { fwrite(g_frame, 2, 320 * 180, gf); fclose(gf); }

        // ROI must match the same rectangle of the full frame exactly.
        uint16_t roi[80 * 20];
        memset(roi, 0, sizeof(roi));
        CHECK(yahbs_stage_render(roi, 60, 55, 139, 74, 80, g_now_ms), "roi render");
        for (int y = 0; y < 20; y++) {
            for (int x = 0; x < 80; x++) {
                CHECK(roi[y * 80 + x] == g_frame[(55 + y) * 320 + 60 + x],
                      "%s ROI mismatch at %d,%d", sc->name, x, y);
            }
        }
        // Repeated generation is deterministic.
        static uint16_t again[320 * 180];
        memset(again, 0, sizeof(again));
        CHECK(yahbs_stage_render(again, 0, 0, 319, 179, 320, g_now_ms), "repeat");
        CHECK(memcmp(again, g_frame, sizeof(again)) == 0, "%s repeat differs", sc->name);
    }

    // Rain is a second, bounded composition layer.  The source texture is
    // subtle, so compare against the same scene with rain off rather than
    // requiring a large pixel count.
    {
        yahbs_stage_t clean;
        memset(&clean, 0, sizeof(clean));
        clean.bg = (int32_t)find_asset("street_rain.webp");
        clean.fig[0] = (int32_t)find_asset("claude/normal.webp");
        clean.fig[1] = clean.fig[2] = -1;
        clean.logo = -1;
        clean.rain = false;
        clean.visible = true;
        g_now_ms = 1000;
        char e[128] = {0};
        CHECK(yahbs_stage_apply(&clean, e, sizeof(e)), "rain clean: %s", e);
        uint16_t dry[320 * 180];
        memset(dry, 0, sizeof(dry));
        CHECK(yahbs_stage_render(dry, 0, 0, 319, 179, 320, g_now_ms), "dry render");

        yahbs_stage_t wet = clean;
        wet.rain = true;
        CHECK(yahbs_stage_apply(&wet, e, sizeof(e)), "rain wet: %s", e);
        uint16_t rainy[320 * 180];
        memset(rainy, 0, sizeof(rainy));
        CHECK(yahbs_stage_render(rainy, 0, 0, 319, 179, 320, g_now_ms), "rain render");
        int changed = 0;
        for (int i = 0; i < 320 * 180; i++) if (rainy[i] != dry[i]) changed++;
        CHECK(changed > 0, "rain changed no pixels");

        uint16_t again[320 * 180];
        memset(again, 0, sizeof(again));
        CHECK(yahbs_stage_render(again, 0, 0, 319, 179, 320, g_now_ms), "rain repeat");
        if (memcmp(again, rainy, sizeof(rainy)) != 0) {
            int d = 0, fi = -1;
            for (int i = 0; i < 320 * 180; i++)
                if (again[i] != rainy[i]) { if (fi < 0) fi = i; d++; }
            printf("rain repeat diff=%d first=%d %04x/%04x\n", d, fi,
                   rainy[fi], again[fi]);
        }
        CHECK(memcmp(again, rainy, sizeof(rainy)) == 0, "rain repeat differs");

        CHECK(yahbs_stage_apply(&clean, e, sizeof(e)), "rain clean 2: %s", e);
        uint16_t off[320 * 180];
        memset(off, 0, sizeof(off));
        CHECK(yahbs_stage_render(off, 0, 0, 319, 179, 320, g_now_ms), "rain off");
        if (memcmp(off, dry, sizeof(dry)) != 0) {
            int d = 0, fi = -1;
            for (int i = 0; i < 320 * 180; i++)
                if (off[i] != dry[i]) { if (fi < 0) fi = i; d++; }
            printf("rain off diff=%d first=%d %04x/%04x\n", d, fi,
                   dry[fi], off[fi]);
        }
        CHECK(memcmp(off, dry, sizeof(dry)) == 0, "rain-off frame differs");
        printf("rain layer changed pixels: %d\n", changed);
    }

    // Transactional failure: a candidate background with a broken strip must
    // not replace the live stage.
    {
        yahbs_stage_t before, after;
        yahbs_stage_get(&before);
        uint32_t id = find_asset("room_day.webp");
        yahbs_asset_t a;
        yahbs_pack_asset(id, &a);
        uint8_t *media = (uint8_t *)yahbs_pack_media(&a);
        uint16_t good_len = (uint16_t)(media[8 + 4] | (media[8 + 5] << 8));
        media[8 + 4] = 0;
        media[8 + 5] = 0;
        yahbs_stage_t cand = before;
        cand.bg = (int32_t)id;
        char e[96] = {0};
        bool ok = yahbs_stage_begin(&cand, 0, g_now_ms, e, sizeof(e));
        CHECK(!ok && e[0], "broken candidate rejected");
        yahbs_stage_get(&after);
        CHECK(after.bg == before.bg, "live stage unchanged after rejected candidate");
        media[8 + 4] = (uint8_t)(good_len & 0xFF);
        media[8 + 5] = (uint8_t)(good_len >> 8);
    }
    // A figure alpha failure must also be rejected before commit.
    {
        yahbs_stage_t before;
        yahbs_stage_get(&before);
        uint32_t id = find_asset("doubao/smile.webp");
        yahbs_asset_t a;
        yahbs_pack_asset(id, &a);
        uint8_t *media = (uint8_t *)yahbs_pack_media(&a);
        media[8 + 10] = 0;
        media[8 + 11] = 0;
        yahbs_stage_t cand = before;
        cand.fig[0] = (int32_t)id;
        char e[96] = {0};
        CHECK(!yahbs_stage_begin(&cand, 0, g_now_ms, e, sizeof(e)), "alpha failure rejected");
        yahbs_stage_t after;
        yahbs_stage_get(&after);
        CHECK(before.fig[0] == after.fig[0], "no figure committed");
    }

    if (g_fail) {
        fprintf(stderr, "%u failure(s)\n", (unsigned)g_fail);
        return 1;
    }
    printf("OK\n");
    return 0;
}
