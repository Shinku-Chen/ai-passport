#include "ginka_pack.h"
#include "ginka_story.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int fail(const char *msg) { printf("FAIL: %s\n", msg); return 1; }

static int pick(const ginka_pack_t *pack, const ginka_location_t *loc) {
    for (uint32_t i = 0; i < loc->choice_count; ++i) {
        ginka_choice_t c;
        if (!ginka_pack_get_choice(pack, loc->choice_first + i, &c)) continue;
        if (strcmp(c.text, "穿过鸟居") == 0 ||
            strcmp(c.text, "我会挣扎到最后一刻") == 0 ||
            strcmp(c.text, "果然还是想留在这里") == 0 ||
            strcmp(c.text, "不实现神明的愿望") == 0) return (int)i;
    }
    return 0;
}

static int run_route(const ginka_pack_t *pack, ginka_state_t *state, uint8_t route, uint32_t expected_bit) {
    if (ginka_story_enter_route(state, pack, state->progress, route) != GINKA_STORY_OK) return fail("enter route");
    int advances = 0, choices = 0;
    ginka_location_t loc;
    for (;;) {
        ginka_story_result_t r = ginka_story_locate(pack, state, &loc);
        if (r != GINKA_STORY_OK) { printf("locate error %s at node %u frame %u\n", loc.error ? loc.error : ginka_story_result_str(r), loc.node, loc.frame); return fail("locate"); }
        if (loc.type == GINKA_LOC_END) break;
        if (loc.type == GINKA_LOC_CHAPTER_END) return fail("unexpected chapter end");
        if (loc.type == GINKA_LOC_TEXT) {
            if (advances++ > 30000) return fail("advance limit");
            r = ginka_story_advance(pack, state, &loc);
            if (r != GINKA_STORY_OK) return fail("advance error");
        } else if (loc.type == GINKA_LOC_CHOICE) {
            int idx = pick(pack, &loc);
            if (choices++ > 32) return fail("choice limit");
            r = ginka_story_choose(pack, state, (uint32_t)idx, &loc);
            if (r != GINKA_STORY_OK) return fail("choose error");
        } else return fail("unexpected location");
    }
    printf("route=%u advances=%d choices=%d progress=%02x\n", route, advances, choices, state->progress);
    if ((state->progress & expected_bit) == 0) return fail("expected progress bit missing");
    return 0;
}

int main(int argc, char **argv) {
    if (argc != 2) return 2;
    FILE *f = fopen(argv[1], "rb");
    if (!f) return 3;
    fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
    unsigned char *data = malloc((size_t)n);
    if (!data) return 4;
    if (fread(data, 1, (size_t)n, f) != (size_t)n) return 5;
    fclose(f);
    ginka_pack_t pack;
    if (ginka_pack_open(&pack, data, (size_t)n) != GINKA_PACK_OK) return fail("pack");
    ginka_state_t state;
    ginka_story_reset(&state);
    if (run_route(&pack, &state, GINKA_ROUTE_START, GINKA_PROGRESS_START)) return 1;
    if (run_route(&pack, &state, GINKA_ROUTE_NEXT, GINKA_PROGRESS_NEXT)) return 1;
    if (run_route(&pack, &state, GINKA_ROUTE_AFTER, GINKA_PROGRESS_AFTER)) return 1;
    printf("PASS\n");
    free(data);
    return 0;
}
