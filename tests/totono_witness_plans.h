// generated from Stage1 endings-paths.json (source graph witness choices)
#pragma once
typedef struct { const char *node; unsigned char choice; } tt_pick_t;
static const tt_pick_t PLAN_normal[] = {
    {"a0112", 1},
    {"a0113", 0},
    {"a1131", 0},
    {"a2191", 0},
    {"a3124", 0},
};
static const unsigned PLAN_normal_len = sizeof(PLAN_normal)/sizeof(PLAN_normal[0]);
static const tt_pick_t PLAN_bad[] = {
    {"a0112", 1},
    {"a0113", 0},
    {"a1131", 0},
    {"a2191", 0},
    {"a3124", 1},
    {"a5163", 1},
    {"a6181", 1},
};
static const unsigned PLAN_bad_len = sizeof(PLAN_bad)/sizeof(PLAN_bad[0]);
static const tt_pick_t PLAN_miyuki1[] = {
    {"a0112", 1},
    {"a0113", 0},
    {"a1131", 0},
    {"a2191", 0},
    {"a3124", 1},
    {"a5163", 0},
    {"a6181", 0},
    {"a7214b", 0},
};
static const unsigned PLAN_miyuki1_len = sizeof(PLAN_miyuki1)/sizeof(PLAN_miyuki1[0]);
static const tt_pick_t PLAN_cheat[] = {
    {"a0112", 0},
    {"a0113t", 1},
};
static const unsigned PLAN_cheat_len = sizeof(PLAN_cheat)/sizeof(PLAN_cheat[0]);
static const tt_pick_t PLAN_aoi2[] = {
    {"b0112", 1},
    {"a0113", 0},
    {"a1131", 0},
    {"a2191", 1},
    {"a3124", 1},
    {"c3162", 1},
    {"c3163", 1},
    {"c3164", 0},
    {"c3171", 0},
    {"c3181", 0},
    {"c4161", 0},
    {"c4202", 1},
    {"c4221", 0},
    {"c4222", 1},
    {"c4231", 1},
    {"c6112", 0},
    {"c7111", 0},
    {"c7121", 0},
    {"c7141", 0},
};
static const unsigned PLAN_aoi2_len = sizeof(PLAN_aoi2)/sizeof(PLAN_aoi2[0]);
static const tt_pick_t PLAN_miyuki_climax[] = {
    {"e1111a", 0},
    {"e2005", 13},
    {"e2241", 0},
    {"e2242a", 0},
    {"e2311", 1},
    {"e2313a", 1},
    {"e2317", 1},
    {"e2318b", 1},
    {"e2319a", 0},
    {"e2321", 0},
    {"e2322a", 1},
    {"a3124", 1},
    {"e2326", 1},
    {"e3412a", 1},
    {"e3413a", 1},
    {"e3414a", 2},
    {"e3422", 0},
    {"e3423a", 0},
    {"e3424a", 0},
    {"e3512", 0},
};
static const unsigned PLAN_miyuki_climax_len = sizeof(PLAN_miyuki_climax)/sizeof(PLAN_miyuki_climax[0]);
static const tt_pick_t PLAN_aoi_climax[] = {
    {"e1111a", 0},
    {"e2005", 13},
    {"e2241", 0},
    {"e2242a", 0},
    {"e2311", 1},
    {"e2313a", 1},
    {"e2317", 1},
    {"e2318b", 1},
    {"e2319a", 0},
    {"e2321", 0},
    {"e2322a", 1},
    {"a3124", 1},
    {"e2326", 1},
    {"e3412a", 1},
    {"e3413a", 1},
    {"e3414a", 2},
    {"e3422", 0},
    {"e3423a", 0},
    {"e3424a", 0},
    {"e3512", 1},
};
static const unsigned PLAN_aoi_climax_len = sizeof(PLAN_aoi_climax)/sizeof(PLAN_aoi_climax[0]);
static const tt_pick_t PLAN_miyuki_true_end[] = {
    {"b0112", 1},
};
static const unsigned PLAN_miyuki_true_end_len = sizeof(PLAN_miyuki_true_end)/sizeof(PLAN_miyuki_true_end[0]);
static const tt_pick_t PLAN_aoi_true_end[] = {
    {"b0112", 1},
};
static const unsigned PLAN_aoi_true_end_len = sizeof(PLAN_aoi_true_end)/sizeof(PLAN_aoi_true_end[0]);
static const tt_pick_t PLAN_partA[] = {
    {"b0112", 1},
    {"e0113", 0},
    {"e0115", 0},
    {"e1111a", 0},
    {"e1121", 0},
    {"e1111a", 0},
    {"e1131", 0},
    {"e1133", 1},
    {"e1165a", 0},
};
static const unsigned PLAN_partA_len = sizeof(PLAN_partA)/sizeof(PLAN_partA[0]);
