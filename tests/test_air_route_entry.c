#include "air_pack.h"
#include "air_engine.h"
#include "air_route.h"

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int check_id(const air_pack_t *pack, uint16_t node, const char *expect)
{
    air_engine_t e;
    air_engine_start(&e, pack, node, 0);
    const char *id = air_engine_node_id(pack, &e);
    if (!id || strcmp(id, expect) != 0) {
        fprintf(stderr, "node %u id %s != %s\n", (unsigned)node,
                id ? id : "(null)", expect);
        return 1;
    }
    return 0;
}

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
    assert(pack.meta.route_count == 4);
    assert(pack.meta.chapter_count == 26);

    const char *ids[4] = {
        "seen170_000000", "seen700_000000", "seen163_000000", "seen800_000000"
    };
    const char *chapters[4] = {
        "7月17日 · 相遇", "Summer · 翼人传说", "Air · 小空的苏醒", "初空之章 · 往昔的夏"
    };
    const uint8_t unlock[4] = {0, 1, 2, 4};

    for (uint16_t i = 0; i < 4; ++i) {
        const air_route_t *r = air_route(&pack, i);
        assert(r != NULL);
        assert(r->entry_node == i);
        assert(r->unlock_flag == unlock[i]);
        assert(air_route_unlocked(r, 0) == (i == 0));
        assert(air_route_unlocked(r, unlock[i]));

        air_engine_t e;
        air_engine_start(&e, &pack, r->entry_node, r->unlock_flag);
        air_engine_view_t v;
        assert(air_engine_view(&e, &pack, &v) == AIR_STEP_LINE);
        assert(v.frame == 0);
        assert(strcmp(air_engine_node_id(&pack, &e), ids[i]) == 0);
        char chapter[64];
        snprintf(chapter, sizeof(chapter), "%s", air_engine_chapter_title(&pack, &e));
        assert(strcmp(chapter, chapters[i]) == 0);
        printf("route %u: %s / %s / first frame\n", (unsigned)i, ids[i], chapter);
    }

    assert(check_id(&pack, 648, "seen444_018258") == 0);
    assert(check_id(&pack, 1088, "seen501_432708") == 0);

    int op_count = 0, op_node = -1, op_frame = -1;
    for (uint16_t i = 0; i < pack.meta.node_count; ++i) {
        const air_node_t *n = air_node(&pack, i);
        assert(n != NULL);
        for (uint16_t j = 0; j < n->frame_count; ++j) {
            const air_frame_t *fr = air_frame(&pack, (uint16_t)(n->frame_first + j));
            assert(fr != NULL);
            if (fr->flags & AIR_FRAME_OP) {
                op_count++;
                op_node = i;
                op_frame = j;
            }
        }
    }
    assert(op_count == 1);
    assert(op_node == 0);
    assert(op_frame == 107);
    assert(air_node(&pack, 0)->route == 0);
    puts("air route entry / node ids / OP: PASS");

    free(blob);
    return 0;
}
