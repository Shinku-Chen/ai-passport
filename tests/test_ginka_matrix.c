#include "ginka_pack.h"
#include "ginka_story.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    char title[64];
    int count;
} ending_count_t;

typedef struct {
    const ginka_pack_t *pack;
    ending_count_t endings[64];
    int ending_count;
    int paths;
    int choices;
    int errors;
    int max_depth;
} matrix_t;

static void record(matrix_t *m, const ginka_state_t *state) {
    ginka_node_t node;
    const char *title = "?";
    if (ginka_pack_get_node(m->pack, state->last_text_node, &node)) title = node.title;
    for (int i = 0; i < m->ending_count; ++i) {
        if (strcmp(m->endings[i].title, title) == 0) { m->endings[i].count++; return; }
    }
    if (m->ending_count < 64) {
        snprintf(m->endings[m->ending_count].title, sizeof(m->endings[m->ending_count].title), "%s", title);
        m->endings[m->ending_count].count = 1;
        m->ending_count++;
    }
}

static void walk(matrix_t *m, ginka_state_t state, int depth) {
    if (depth > 32 || m->errors) return;
    ginka_location_t loc;
    for (int steps = 0; steps < 30000; ++steps) {
        ginka_story_result_t r = ginka_story_locate(m->pack, &state, &loc);
        if (r != GINKA_STORY_OK) { m->errors++; printf("locate error %s\n", loc.error ? loc.error : ginka_story_result_str(r)); return; }
        if (loc.type == GINKA_LOC_TEXT) {
            r = ginka_story_advance(m->pack, &state, &loc);
            if (r != GINKA_STORY_OK) { m->errors++; return; }
            continue;
        }
        if (loc.type == GINKA_LOC_END || loc.type == GINKA_LOC_CHAPTER_END) {
            m->paths++;
            record(m, &state);
            return;
        }
        if (loc.type == GINKA_LOC_CHOICE) {
            if (depth >= 32) { m->errors++; return; }
            for (uint32_t i = 0; i < loc.choice_count; ++i) {
                ginka_state_t branch = state;
                ginka_location_t branch_loc;
                if (ginka_story_choose(m->pack, &branch, i, &branch_loc) != GINKA_STORY_OK) { m->errors++; return; }
                m->choices++;
                walk(m, branch, depth + 1);
            }
            return;
        }
        m->errors++;
        return;
    }
    m->errors++;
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
    if (ginka_pack_open(&pack, data, (size_t)n) != GINKA_PACK_OK) { printf("FAIL pack\n"); return 1; }

    matrix_t m; memset(&m, 0, sizeof(m)); m.pack = &pack;
    uint8_t routes[] = {GINKA_ROUTE_START, GINKA_ROUTE_NEXT, GINKA_ROUTE_AFTER};
    uint32_t progresses[] = {0, GINKA_PROGRESS_START, GINKA_PROGRESS_START | GINKA_PROGRESS_NEXT};
    for (unsigned r = 0; r < sizeof(routes); ++r) {
        ginka_state_t state; ginka_story_reset(&state);
        if (ginka_story_enter_route(&state, &pack, progresses[r], routes[r]) != GINKA_STORY_OK) { printf("FAIL route %u\n", routes[r]); return 1; }
        walk(&m, state, 0);
    }
    // BadEnd chapter units are standalone; verify each reaches an end.
    const char *bad[] = {"scn901__start", "scn902__start", "scn903__start", "scn904__start"};
    for (int i = 0; i < 4; ++i) {
        int32_t node = ginka_pack_find_node(&pack, ginka_hash_id(bad[i]));
        if (node < 0) { m.errors++; continue; }
        ginka_state_t state; ginka_story_reset(&state);
        if (ginka_story_start_chapter(&state, &pack, 0, (uint32_t)node) != GINKA_STORY_OK) { m.errors++; continue; }
        walk(&m, state, 0);
    }
    int trial_ok = 0, trial_fail = 0;
    for (uint32_t i = 0; i < pack.chapter_count; ++i) {
        ginka_chapter_t ch; if (!ginka_pack_get_chapter(&pack, i, &ch)) { trial_fail++; continue; }
        int32_t node = ginka_pack_find_node(&pack, ch.node_hash);
        if (node < 0) { trial_fail++; continue; }
        ginka_state_t st; ginka_story_reset(&st);
        ginka_location_t loc;
        if (ginka_story_start_chapter(&st, &pack, 0, (uint32_t)node) != GINKA_STORY_OK || ginka_story_locate(&pack, &st, &loc) != GINKA_STORY_OK) { trial_fail++; continue; }
        trial_ok++;
    }
    printf("chapter_trials_ok=%d fail=%d\n", trial_ok, trial_fail);

    printf("paths=%d choice_visits=%d endings=%d errors=%d\n", m.paths, m.choices, m.ending_count, m.errors);
    for (int i = 0; i < m.ending_count; ++i) printf("ending: %s x%d\n", m.endings[i].title, m.endings[i].count);
    free(data);
    return m.errors ? 1 : 0;
}
