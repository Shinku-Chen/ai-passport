// tests/test_kanon_store.c -- Kanon shared NVS stores: namespace "kanon",
// 30 manual slots + auto, SHA-less ESP CRC32, corruption bits, separation of
// settings / permanent progress / saves.
#include "air_store.h"
#include "esp_crc.h"
#include "nvs_stub.h"
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static int g_fail;
#define CHECK(cond, msg) do { if (!(cond)) { fprintf(stderr, "FAIL: %s\n", msg); g_fail++; } } while (0)

static air_save_t make_save(uint16_t node, uint16_t frame, const char *name)
{
    air_save_t s; memset(&s, 0, sizeof(s));
    s.pkg = 0; s.engine.node = node; s.engine.frame = frame; s.chapter = 3;
    snprintf(s.chapter_name, sizeof(s.chapter_name), "%s", name);
    snprintf(s.preview, sizeof(s.preview), "preview %s", name);
    return s;
}

int main(void)
{
    air_store_t st;
    CHECK(air_store_init(&st), "store init");
    CHECK(st.available, "store available");
    CHECK(knvs_namespace_seen("kanon"), "NVS namespace is kanon");
    CHECK(strcmp(air_store_pkg_prefix(), "k") == 0, "pkg prefix k");
    CHECK(st.settings.text_speed == 1 && st.settings.auto_speed == 1 && st.settings.volume == 70 &&
          st.settings.panel_opacity == 2 && st.settings.large_font == 0, "default settings");
    CHECK(st.progress.magic == 0x4B4E5052u && st.progress.version == 1, "default progress header");
    CHECK(st.progress.ending_mask == 0, "default no endings");
    for (unsigned i = 0; i < AIR_CG_WORDS; ++i) CHECK(st.progress.cg_viewed[i] == 0, "default cg_viewed 0");
    CHECK(knvs_item_count() == 0, "fresh store has no keys");

    // Settings persist separately.
    st.settings.text_speed = 3; st.settings.auto_speed = 2; st.settings.volume = 40;
    st.settings.panel_opacity = 4; st.settings.large_font = 1;
    CHECK(air_store_save_settings(&st), "save settings");
    CHECK(knvs_has_key("kanon", "cfg"), "settings key cfg");
    air_store_t st2;
    CHECK(air_store_init(&st2), "reinit 1");
    CHECK(st2.settings.text_speed == 3 && st2.settings.auto_speed == 2 && st2.settings.volume == 40 &&
          st2.settings.panel_opacity == 4 && st2.settings.large_font == 1, "settings persisted");
    CHECK(knvs_item_count() == 1, "only cfg key");

    // Progress persists separately: ending mask, cg viewed words, globals.
    st2.progress.ending_mask = 0x5A5u;
    st2.progress.cg_viewed[0] = 0x12345678u;
    st2.progress.cg_viewed[4] = 0x80000001u;
    st2.progress.cg_viewed[12] = 0xFFFFFFFFu;
    const int f_mai = 3, f_v12002 = 7;
    st2.progress.globals[f_mai] = 1; st2.progress.globals[f_v12002] = 1;
    CHECK(air_store_save_progress(&st2), "save progress");
    CHECK(knvs_has_key("kanon", "prog"), "progress key prog");
    CHECK(knvs_item_count() == 2, "cfg + prog");
    air_store_t st3;
    CHECK(air_store_init(&st3), "reinit 2");
    CHECK(st3.progress.ending_mask == 0x5A5u, "ending_mask persisted");
    CHECK(st3.progress.cg_viewed[0] == 0x12345678u && st3.progress.cg_viewed[4] == 0x80000001u &&
          st3.progress.cg_viewed[12] == 0xFFFFFFFFu, "cg_viewed 13 words persisted");
    CHECK(st3.progress.globals[f_mai] == 1 && st3.progress.globals[f_v12002] == 1, "globals persisted");
    CHECK(st3.progress.crc == esp_crc32_le(0, (const uint8_t *)&st3.progress, offsetof(air_progress_t, crc)), "progress crc valid");

    // 30 manual slots + auto. All keys fit NVS 15-char key limit and are distinct.
    for (int i = 0; i < AIR_SLOT_COUNT; ++i) {
        air_save_t s = make_save((uint16_t)(100 + i), (uint16_t)(i * 3), "slot");
        s.pkg = 99; // write_blob must normalize to 0
        CHECK(air_store_write_slot(&st3, i, &s), "write slot");
    }
    CHECK(air_store_write_slot(&st3, -1, &(air_save_t){0}) == false, "slot -1 rejected");
    CHECK(air_store_write_slot(&st3, AIR_SLOT_COUNT, &(air_save_t){0}) == false, "slot 30 rejected");
    air_save_t auto_s = make_save(777, 12, "auto");
    CHECK(air_store_write_auto(&st3, &auto_s), "write auto");
    CHECK(knvs_has_key("kanon", "k_auto"), "auto key k_auto");
    CHECK(knvs_key_count_prefix("kanon", "k") == AIR_SLOT_COUNT + 1, "k00..k29 + k_auto = 31 keys");
    for (int i = 0; i < AIR_SLOT_COUNT; ++i) {
        char key[16]; snprintf(key, sizeof(key), "k%02d", i);
        CHECK(knvs_has_key("kanon", key), "slot key kNN present");
        air_save_t r;
        CHECK(air_store_read_slot(&st3, i, &r), "read slot");
        CHECK(r.pkg == 0 && r.engine.node == (uint16_t)(100 + i) && r.engine.frame == (uint16_t)(i * 3), "slot content");
        CHECK(strcmp(r.chapter_name, "slot") == 0, "slot chapter_name");
        const uint32_t bit = 1u << i;
        CHECK((st3.corrupt_mask & bit) == 0, "slot corrupt bit clear");
    }
    {
        air_save_t r;
        CHECK(air_store_read_auto(&st3, &r) && r.engine.node == 777 && r.engine.frame == 12, "auto content");
        CHECK(air_store_slot_exists(&st3, 29) && air_store_auto_exists(&st3), "exists checks");
        CHECK(st3.corrupt_mask == 0, "no corrupt bits");
    }
    // Corrupt slot 7 -> CRC reject, bit 7 set, other slots intact.
    CHECK(knvs_corrupt_byte("kanon", "k07", 6), "corrupt slot 7 byte");
    {
        air_save_t r;
        CHECK(!air_store_read_slot(&st3, 7, &r), "corrupt slot rejected");
        CHECK(st3.corrupt_mask & (1u << 7), "corrupt bit 7 set");
        CHECK(air_store_slot_exists(&st3, 7), "corrupt slot key exists (overwrite prompt path)");
        CHECK(st3.corrupt_mask & (1u << 7), "exists check preserves corrupt bit 7");
        CHECK(air_store_read_slot(&st3, 8, &r), "neighbor slot still ok");
        CHECK(!(st3.corrupt_mask & (1u << 8)), "neighbor corrupt bit clear");
        air_save_t fixed = make_save(205, 2, "fixed");
        CHECK(air_store_write_slot(&st3, 7, &fixed), "rewrite corrupted slot");
        CHECK(!(st3.corrupt_mask & (1u << 7)), "corrupt bit cleared after rewrite");
        CHECK(air_store_read_slot(&st3, 7, &r) && r.engine.node == 205, "rewritten slot reads");
    }
    // Corrupt auto -> bit 30, not bit 8.
    CHECK(knvs_corrupt_byte("kanon", "k_auto", 9), "corrupt auto byte");
    {
        air_save_t r;
        CHECK(!air_store_read_auto(&st3, &r), "corrupt auto rejected");
        CHECK((st3.corrupt_mask & (1u << 30)) != 0, "auto corrupt bit 30 set");
        CHECK((st3.corrupt_mask & (1u << 8)) == 0, "slot 8 bit not used for auto");
        CHECK(st3.corrupt_mask == (1u << 30), "only auto corrupt bit set");
        CHECK(air_store_write_auto(&st3, &auto_s), "rewrite auto");
        CHECK((st3.corrupt_mask & (1u << 30)) == 0, "auto corrupt bit cleared");
    }
    // Progress corrupt -> reset defaults, settings/slots intact.
    CHECK(knvs_corrupt_byte("kanon", "prog", sizeof(uint32_t)), "corrupt progress blob");
    air_store_t st4;
    CHECK(air_store_init(&st4), "init after corrupt progress");
    CHECK(st4.progress.ending_mask == 0, "corrupt progress reset ending mask");
    CHECK(st4.progress.cg_viewed[0] == 0 && st4.progress.cg_viewed[12] == 0, "corrupt progress reset cg_viewed");
    CHECK(st4.settings.volume == 40 && st4.settings.large_font == 1, "settings survive progress reset");
    {
        air_save_t r;
        CHECK(air_store_read_slot(&st4, 0, &r) && r.engine.node == 100, "slot 0 survives progress reset");
        CHECK(air_store_read_auto(&st4, &r) && r.engine.node == 777, "auto survives progress reset");
    }
    // Clearing a slot only removes that save key.
    air_store_clear_slot(&st4, 0);
    CHECK(!knvs_has_key("kanon", "k00"), "clear slot removes key");
    CHECK(knvs_has_key("kanon", "k01"), "clear slot keeps neighbor");
    CHECK(knvs_has_key("kanon", "prog") && knvs_has_key("kanon", "cfg"), "clear slot keeps progress/settings");
    CHECK(knvs_item_count() == 32, "keys after clear: cfg + prog + 29 slots + auto = 32");
    // Save/progress separation: overwriting slot 1 does not touch progress.
    air_save_t s2 = make_save(999, 1, "other");
    CHECK(air_store_write_slot(&st4, 1, &s2), "write slot 1");
    air_store_t st5;
    CHECK(air_store_init(&st5), "reinit 3");
    CHECK(st5.settings.volume == 40, "progress/slot writes keep settings");
    {
        air_save_t r;
        CHECK(air_store_read_slot(&st5, 1, &r) && r.engine.node == 999, "slot 1 updated");
    }

    if (g_fail) { fprintf(stderr, "FAILURES: %d\n", g_fail); return 1; }
    printf("KANON_STORE_TESTS_OK\n");
    return 0;
}
