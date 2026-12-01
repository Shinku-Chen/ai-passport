// tests/yahbs/rain_test.c -- exact fixed-seed trace + bounded raster smoke.
#include "yahbs_rain.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int g_fail;
#define CHECK(cond, ...) do { if (!(cond)) { \
    fprintf(stderr, "FAIL %s:%d: ", __FILE__, __LINE__); \
    fprintf(stderr, __VA_ARGS__); fprintf(stderr, "\n"); g_fail++; } } while (0)

int main(int argc, char **argv)
{
    if (argc < 2) {
        fprintf(stderr, "usage: %s rain_ref.txt\n", argv[0]);
        return 2;
    }
    FILE *f = fopen(argv[1], "r");
    if (!f) { perror(argv[1]); return 2; }
    char line[256];
    if (!fgets(line, sizeof(line), f)) return 2;   // header
    yahbs_rain_init();
    yahbs_rain_set_active(true, 0);
    CHECK(yahbs_rain_layer_count(YAHBS_RAIN_LAYER_FG) == 50, "fg count");
    CHECK(yahbs_rain_layer_count(YAHBS_RAIN_LAYER_BG) == 150, "bg count");

    unsigned last_t = 0;
    int rows = 0;
    while (fgets(line, sizeof(line), f)) {
        unsigned t, index, frame, alpha;
        char layer[8];
        int x, y, vy, scale;
        if (sscanf(line, "%u %7s %u %u %d %d %d %d %u",
                   &t, layer, &index, &frame, &x, &y, &vy, &scale, &alpha) != 9) {
            CHECK(0, "bad reference row: %s", line);
            break;
        }
        if (t != last_t) {
            yahbs_rain_tick(t);
            last_t = t;
            CHECK(yahbs_rain_step_count() == t / 16,
                  "step count %u at t=%u", yahbs_rain_step_count(), t);
        }
        uint8_t l = strcmp(layer, "fg") == 0 ? YAHBS_RAIN_LAYER_FG
                                             : YAHBS_RAIN_LAYER_BG;
        yahbs_rain_particle_t p;
        CHECK(yahbs_rain_particle_at(l, index, &p), "particle %s %u", layer, index);
        CHECK(p.frame == frame && p.x == x && p.y == y && p.vy == vy &&
              p.scale == scale && p.alpha == alpha,
              "t=%u %s %u: got f=%u x=%d y=%d vy=%d s=%d a=%u; "
              "want f=%u x=%d y=%d vy=%d s=%d a=%u",
              t, layer, index, p.frame, p.x, p.y, p.vy, p.scale, p.alpha,
              frame, x, y, vy, scale, alpha);
        rows++;
    }
    fclose(f);
    CHECK(rows == 800, "reference rows %d", rows);

    uint16_t band[320 * 180];
    for (int i = 0; i < 320 * 180; i++) band[i] = 0x0841;
    yahbs_rain_render_layer(band, 0, 180, YAHBS_RAIN_LAYER_BG);
    int bg_nonzero = 0;
    for (int i = 0; i < 320 * 180; i++) if (band[i] != 0x0841) bg_nonzero++;
    CHECK(bg_nonzero > 0, "background rain produced no pixels");
    for (int i = 0; i < 320 * 180; i++) band[i] = 0x0841;
    yahbs_rain_render_layer(band, 0, 180, YAHBS_RAIN_LAYER_FG);
    int fg_nonzero = 0;
    for (int i = 0; i < 320 * 180; i++) if (band[i] != 0x0841) fg_nonzero++;
    CHECK(fg_nonzero > 0, "foreground rain produced no pixels");
    for (int i = 0; i < 320 * 180; i++) band[i] = 0x0841;
    yahbs_rain_set_active(false, 6000);
    yahbs_rain_render_layer(band, 0, 180, YAHBS_RAIN_LAYER_FG);
    for (int i = 0; i < 320 * 180; i++)
        CHECK(band[i] == 0x0841, "inactive rain drew a pixel at %d", i);

    if (g_fail) {
        fprintf(stderr, "%d failure(s)\n", g_fail);
        return 1;
    }
    printf("OK: rain trace 50/150, 800 exact rows, bg=%d fg=%d\n",
           bg_nonzero, fg_nonzero);
    return 0;
}

