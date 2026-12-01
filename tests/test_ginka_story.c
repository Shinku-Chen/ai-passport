#include "ginka_pack.h"
#include "ginka_story.h"
#include "ginka_save.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static unsigned char *load_file(const char *path, size_t *size) {
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    unsigned char *buf = malloc((size_t)n);
    if (!buf) { fclose(f); return NULL; }
    if (fread(buf, 1, (size_t)n, f) != (size_t)n) { free(buf); fclose(f); return NULL; }
    fclose(f);
    *size = (size_t)n;
    return buf;
}

static int fail(const char *msg) {
    printf("FAIL: %s\n", msg);
    return 1;
}

int main(int argc, char **argv) {
    if (argc != 2) return 2;
    size_t size = 0;
    unsigned char *data = load_file(argv[1], &size);
    if (!data) return 3;
    ginka_pack_t pack;
    if (ginka_pack_open(&pack, data, size) != GINKA_PACK_OK) return fail("pack open");

    ginka_state_t state;
    if (ginka_story_start(&state, &pack, 0, GINKA_ROUTE_START) != GINKA_STORY_OK) return fail("start");
    ginka_location_t loc;
    ginka_story_result_t lr = ginka_story_locate(&pack, &state, &loc);
    if (lr != GINKA_STORY_OK || loc.type != GINKA_LOC_TEXT) { printf("locate=%d %s type=%d err=%s\n", (int)lr, ginka_story_result_str(lr), (int)loc.type, loc.error ? loc.error : "-"); return fail("first locate"); }
    ginka_frame_t frame;
    if (!ginka_pack_get_frame(&pack, loc.frame, &frame)) return fail("first frame");
    if (strcmp(frame.speaker, "流星") != 0 || strstr(frame.text, "巴萨") == NULL) return fail("first text mismatch");

    int advances = 0;
    while (loc.type == GINKA_LOC_TEXT && advances < 2000) {
        if (ginka_story_advance(&pack, &state, &loc) != GINKA_STORY_OK) return fail("advance");
        advances++;
    }
    printf("advances=%d type=%d node=%u choices=%u\n", advances, (int)loc.type, loc.node, loc.choice_count);
    if (loc.type != GINKA_LOC_CHOICE || loc.choice_count != 2) return fail("first choice not reached");
    if (advances != 639) return fail("unexpected first-choice distance");
    ginka_choice_t c0, c1;
    if (!ginka_pack_get_choice(&pack, loc.choice_first, &c0) || !ginka_pack_get_choice(&pack, loc.choice_first + 1, &c1)) return fail("choice read");
    if (strcmp(c0.text, "只打扫必要的地方") != 0 || strcmp(c1.text, "狠下决心，认真打扫") != 0) return fail("choice text");

    ginka_checkpoint_t cp;
    if (ginka_story_checkpoint(&pack, &state, &cp) != GINKA_STORY_OK) return fail("checkpoint");
    unsigned char save[GINKA_SAVE_SIZE];
    if (ginka_save_serialize(&pack, &cp, c0.text, 1234, save) != GINKA_SAVE_OK) return fail("save serialize");
    ginka_checkpoint_t restored;
    char preview[GINKA_PREVIEW_SIZE];
    uint32_t saved_at = 0;
    if (ginka_save_deserialize(&pack, save, sizeof(save), &restored, preview, &saved_at) != GINKA_SAVE_OK) return fail("save deserialize");
    if (saved_at != 1234 || strcmp(preview, c0.text) != 0) return fail("save metadata");
    ginka_state_t cold;
    if (ginka_story_restore(&pack, &cold, &restored) != GINKA_STORY_OK) return fail("restore");
    ginka_location_t cold_loc;
    if (ginka_story_locate(&pack, &cold, &cold_loc) != GINKA_STORY_OK || cold_loc.type != GINKA_LOC_CHOICE || cold_loc.node != loc.node) return fail("cold locate");

    unsigned char bad[GINKA_SAVE_SIZE];
    memcpy(bad, save, sizeof(bad));
    bad[10] ^= 0x5A;
    if (ginka_save_deserialize(&pack, bad, sizeof(bad), &restored, preview, &saved_at) != GINKA_SAVE_ERR_CRC) return fail("corrupt crc accepted");
    if (ginka_save_deserialize(&pack, save, sizeof(save) - 1, &restored, preview, &saved_at) != GINKA_SAVE_ERR_SIZE) return fail("truncated accepted");

    if (ginka_story_choose(&pack, &state, 1, &loc) != GINKA_STORY_OK || loc.type != GINKA_LOC_TEXT) return fail("choose branch");
    if (ginka_story_locate(&pack, &state, &loc) != GINKA_STORY_OK) return fail("branch locate");
    printf("branch node=%u frame=%u\n", loc.node, loc.frame);

    free(data);
    printf("PASS\n");
    return 0;
}
