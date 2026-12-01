#include "ginka_pack.h"
#include "ginka_save.h"
#include "ginka_story.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAX_KEYS 64
#define MAX_VALUE 160

typedef struct {
    char key[16];
    unsigned char value[MAX_VALUE];
    size_t len;
} entry_t;

typedef struct {
    entry_t entries[MAX_KEYS];
    int count;
    const char *fail_write;
    const char *fail_read;
} fake_store_t;

static entry_t *find(fake_store_t *s, const char *key) {
    for (int i = 0; i < s->count; ++i) if (strcmp(s->entries[i].key, key) == 0) return &s->entries[i];
    return NULL;
}

static bool fake_read(void *ctx, const char *key, unsigned char *buf, size_t cap, size_t *len) {
    fake_store_t *s = ctx;
    if (s->fail_read && strcmp(s->fail_read, key) == 0) return false;
    entry_t *e = find(s, key);
    if (!e) { *len = 0; return true; }
    if (e->len > cap) return false;
    memcpy(buf, e->value, e->len);
    *len = e->len;
    return true;
}

static bool fake_write(void *ctx, const char *key, const unsigned char *buf, size_t len) {
    fake_store_t *s = ctx;
    if (s->fail_write && strcmp(s->fail_write, key) == 0) return false;
    if (len > MAX_VALUE) return false;
    entry_t *e = find(s, key);
    if (!e) {
        if (s->count >= MAX_KEYS) return false;
        e = &s->entries[s->count++];
        snprintf(e->key, sizeof(e->key), "%s", key);
    }
    memcpy(e->value, buf, len);
    e->len = len;
    return true;
}

static bool fake_erase(void *ctx, const char *key) {
    fake_store_t *s = ctx;
    for (int i = 0; i < s->count; ++i) {
        if (strcmp(s->entries[i].key, key) == 0) {
            s->entries[i] = s->entries[s->count - 1];
            s->count--;
            return true;
        }
    }
    return true;
}

static int fail(const char *msg) { printf("FAIL: %s\n", msg); return 1; }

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
    ginka_location_t loc;
    if (ginka_story_start(&state, &pack, 0, GINKA_ROUTE_START) != GINKA_STORY_OK) return fail("start");
    if (ginka_story_locate(&pack, &state, &loc) != GINKA_STORY_OK) return fail("locate");
    ginka_checkpoint_t cp;
    if (ginka_story_checkpoint(&pack, &state, &cp) != GINKA_STORY_OK) return fail("checkpoint");

    fake_store_t fake;
    memset(&fake, 0, sizeof(fake));
    ginka_store_t store;
    ginka_store_init(&store, &fake, fake_read, fake_write, fake_erase);
    ginka_save_result_t sr;
    if (!ginka_store_save_slot(&store, 0, &pack, &cp, "first", 100, &sr)) return fail("save slot");
    ginka_checkpoint_t got;
    char preview[GINKA_PREVIEW_SIZE];
    uint32_t saved_at = 0;
    bool occupied = false;
    if (!ginka_store_read_slot(&store, 0, &pack, &got, preview, &saved_at, &occupied, &sr) || !occupied) return fail("read slot");
    if (saved_at != 100 || strcmp(preview, "first") != 0) return fail("slot metadata");

    /* Corrupt the committed slot and require rejection. */
    entry_t *slot = find(&fake, "s00");
    if (!slot) return fail("slot missing");
    slot->value[20] ^= 0x5A;
    occupied = false;
    bool ok = ginka_store_read_slot(&store, 0, &pack, &got, preview, &saved_at, &occupied, &sr);
    if (!occupied || ok || sr != GINKA_SAVE_ERR_CRC) return fail("corrupt slot accepted");

    /* Restore a valid old slot, then fail the final write: old data must survive. */
    if (!ginka_store_save_slot(&store, 0, &pack, &cp, "old", 200, &sr)) return fail("resave old");
    fake.fail_write = "s00";
    bool saved = ginka_store_save_slot(&store, 0, &pack, &cp, "new", 300, &sr);
    if (saved) return fail("failed write reported success");
    fake.fail_write = NULL;
    occupied = false;
    if (!ginka_store_read_slot(&store, 0, &pack, &got, preview, &saved_at, &occupied, &sr) || !occupied) return fail("old slot lost");
    if (saved_at != 200 || strcmp(preview, "old") != 0) return fail("failed transaction changed slot");

    ginka_settings_t settings = {1, 2, 20, 1};
    if (!ginka_store_save_settings(&store, &settings)) return fail("save settings");
    ginka_settings_t loaded;
    if (!ginka_store_load_settings(&store, &loaded)) return fail("load settings");
    if (loaded.text_speed != 1 || loaded.auto_speed != 2 || loaded.font_size != 20 || loaded.auto_enabled != 1) return fail("settings mismatch");
    if (!ginka_store_save_progress(&store, GINKA_PROGRESS_START | GINKA_PROGRESS_NEXT)) return fail("save progress");
    uint32_t progress = 0;
    if (!ginka_store_load_progress(&store, &progress) || progress != (GINKA_PROGRESS_START | GINKA_PROGRESS_NEXT)) return fail("progress mismatch");

    printf("PASS\n");
    free(data);
    return 0;
}
