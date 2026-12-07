// Host test: open the generated AIR pack, read the opening, and walk a route.
#include "air_pack.h"
#include "air_engine.h"

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(void)
{
    FILE *f = fopen("main/air_data/air_pack.bin", "rb");
    if (!f) { printf("missing pack\n"); return 1; }
    fseek(f, 0, SEEK_END);
    const long size = ftell(f);
    fseek(f, 0, SEEK_SET);
    uint8_t *blob = malloc((size_t)size);
    if (!blob || fread(blob, 1, (size_t)size, f) != (size_t)size) return 1;
    fclose(f);

    air_pack_t pack;
    const char *err = NULL;
    if (!air_pack_open(&pack, blob, (uint32_t)size, &err)) {
        printf("pack open failed: %s\n", err ? err : "?");
        return 1;
    }
    printf("pack nodes=%u frames=%u pictures=%u choices=%u flags=%u endings=%u images=%u\n",
           (unsigned)pack.meta.node_count, (unsigned)pack.meta.frame_count,
           (unsigned)pack.meta.picture_count, (unsigned)pack.meta.choice_count,
           (unsigned)pack.meta.flag_count, (unsigned)pack.meta.ending_count,
           (unsigned)pack.meta.image_count);
    assert(pack.meta.node_count == 1089);
    assert(pack.meta.frame_count == 49211);
    assert(pack.meta.ending_count == 15);
    assert(pack.meta.choice_count == 266);

    air_engine_t e;
    air_engine_start(&e, &pack, (uint16_t)pack.meta.initial_node, 0);
    air_engine_view_t v;
    assert(air_engine_view(&e, &pack, &v) == AIR_STEP_LINE);
    char text[1024], speaker[64], date[64], chapter[64];
    air_engine_text(&pack, &e, text, sizeof(text));
    int warmup = 0;
    while (text[0] == 0 && warmup++ < 20) {
        air_engine_advance(&e, &pack);
        assert(air_engine_view(&e, &pack, &v) == AIR_STEP_LINE);
        air_engine_text(&pack, &e, text, sizeof(text));
    }
    air_engine_speaker(&pack, &e, speaker, sizeof(speaker));
    air_engine_date(&pack, &e, date, sizeof(date));
    snprintf(chapter, sizeof(chapter), "%s", air_engine_chapter_title(&pack, &e));
    printf("opening frame=%u picture=%u speaker=%s chapter=%s date=%s\n",
           (unsigned)v.frame, (unsigned)v.picture, speaker, chapter, date);
    printf("opening text: %s\n", text);
    assert(text[0] != 0);

    const air_picture_t *pic = air_picture(&pack, v.picture);
    assert(pic != NULL);
    if (pic->bg) assert(air_image(&pack, (uint16_t)(pic->bg - 1)) != NULL);
    for (uint8_t i = 0; i < pic->sprite_count; ++i) {
        assert(air_image(&pack, pic->sprites[i].image) != NULL);
    }

    int steps = 0, choices = 0, endings = 0;
    while (steps++ < 300000) {
        const air_step_t step = air_engine_view(&e, &pack, &v);
        if (step == AIR_STEP_LINE) {
            air_engine_advance(&e, &pack);
        } else if (step == AIR_STEP_CHOICE) {
            assert(v.visible > 0);
            choices++;
            if (!air_engine_choose(&e, &pack, 0)) { printf("choice failed\n"); return 1; }
        } else if (step == AIR_STEP_END) {
            endings++;
            char title[96], body[160];
            const air_ending_t *end = air_ending(&pack, v.ending);
            assert(end != NULL);
            air_text_z(&pack, end->title_off, title, sizeof(title));
            air_text_z(&pack, end->body_off, body, sizeof(body));
            printf("ending %u: %s / %s (steps=%d choices=%d)\n", (unsigned)v.ending,
                   title, body, steps, choices);
            break;
        } else {
            printf("engine error at node %u frame %u\n", (unsigned)e.node, (unsigned)e.frame);
            return 1;
        }
    }
    assert(endings == 1);
    assert(choices > 0);
    free(blob);
    printf("AIR pack/engine host test: PASS\n");
    return 0;
}