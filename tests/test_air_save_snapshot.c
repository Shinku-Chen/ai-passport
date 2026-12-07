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

    air_engine_t e;
    air_engine_start(&e, &pack, 0, 0);
    air_engine_view_t v;
    int steps = 0;
    while (air_engine_view(&e, &pack, &v) == AIR_STEP_LINE && steps++ < 5000) {
        air_engine_advance(&e, &pack);
    }
    assert(v.kind == AIR_STEP_CHOICE);
    assert(v.visible > 0);

    air_engine_t saved;
    air_engine_restore(&saved, &e);
    assert(strcmp(air_engine_node_id(&pack, &saved), air_engine_node_id(&pack, &e)) == 0);

    assert(air_engine_choose(&e, &pack, 0));
    air_engine_t loaded;
    air_engine_restore(&loaded, &saved);
    air_engine_view_t v2;
    assert(air_engine_view(&loaded, &pack, &v2) == AIR_STEP_CHOICE);
    assert(v2.visible == v.visible);
    assert(air_engine_choose(&loaded, &pack, 0));
    assert(loaded.node == e.node);
    assert(loaded.frame == e.frame);
    assert(loaded.clear == e.clear);
    assert(memcmp(loaded.flags, e.flags, sizeof(e.flags)) == 0);
    puts("air save snapshot: PASS");

    free(blob);
    return 0;
}
