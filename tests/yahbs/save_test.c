// tests/yahbs/save_test.c —— 版本化存档：CRC/包身份/指令/页锚点/NVS 故障。
#include "esp_err.h"
#include "yahbs_pack.h"
#include "yahbs_save.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint32_t g_fail;
#define CHECK(cond, ...) do { if (!(cond)) { \
    fprintf(stderr, "FAIL %s:%d: ", __FILE__, __LINE__); \
    fprintf(stderr, __VA_ARGS__); fprintf(stderr, "\n"); g_fail++; } } while (0)

static uint8_t g_pack[8 * 1024 * 1024];
void nvs_test_corrupt(const char *key, size_t off);


const char *esp_err_to_name(esp_err_t err) { (void)err; return "host"; }

int main(int argc, char **argv)
{
    if (argc < 2) { fprintf(stderr, "usage: %s pack\n", argv[0]); return 2; }
    FILE *f = fopen(argv[1], "rb");
    if (!f) { perror("pack"); return 2; }
    size_t n = fread(g_pack, 1, sizeof(g_pack), f);
    fclose(f);
    char err[160] = {0};
    CHECK(yahbs_pack_load(g_pack, (uint32_t)n, err, sizeof(err)), "pack: %s", err);
    CHECK(yahbs_save_init(), "nvs init");

    yahbs_save_t st;
    memset(&st, 0, sizeof(st));
    st.scene = 2;
    st.pc = 10;
    st.page = 1;
    st.page_off = 7;
    strcpy(st.night, "doubao");
    strcpy(st.skin, "gemini");
    st.bg = 3;
    st.fig[1] = 3;
    st.fig[0] = st.fig[2] = -1;
    st.bgm = -1;
    st.rain = true;
    st.font_px = 20;
    st.master = 50;
    st.elapsed_ms = 12345;
    st.unlock[0] = 0x0005;
    CHECK(yahbs_save_write(0, &st, err, sizeof(err)), "write: %s", err);

    yahbs_save_t rd;
    CHECK(yahbs_save_read(0, &rd, err, sizeof(err)), "read: %s", err);
    CHECK(rd.scene == st.scene && rd.pc == st.pc && rd.page == st.page &&
          rd.page_off == st.page_off && rd.bg == st.bg &&
          rd.fig[1] == st.fig[1] && rd.font_px == 20 && rd.master == 50 &&
          rd.rain && rd.unlock[0] == 5, "roundtrip fields");
    CHECK(strcmp(rd.night, "doubao") == 0 && strcmp(rd.skin, "gemini") == 0,
          "roundtrip vars");

    // CRC corruption
    nvs_test_corrupt("s0", 8);
    CHECK(!yahbs_save_read(0, &rd, err, sizeof(err)), "CRC corruption rejected");
    CHECK(strstr(err, "CRC") != NULL, "CRC message: %s", err);

    // Identity corruption (digest byte)
    CHECK(yahbs_save_write(0, &st, err, sizeof(err)), "rewrite");
    nvs_test_corrupt("s0", 12);
    CHECK(!yahbs_save_read(0, &rd, err, sizeof(err)), "pack identity rejected");

    // Invalid instruction position is rejected on read.
    yahbs_save_t bad = st;
    bad.pc = 99999;
    CHECK(yahbs_save_write(1, &bad, err, sizeof(err)), "write invalid pc");
    CHECK(!yahbs_save_read(1, &rd, err, sizeof(err)), "invalid pc rejected");
    CHECK(!yahbs_save_exists(1), "invalid slot not reported as present");

    CHECK(yahbs_save_erase(1), "erase");
    CHECK(!yahbs_save_exists(1), "erased");

    // Settings round-trip
    CHECK(yahbs_settings_store(20, 25), "store settings");
    uint8_t px = 0, vol = 0;
    CHECK(yahbs_settings_load(&px, &vol), "load settings");
    CHECK(px == 20 && vol == 25, "settings %u/%u", px, vol);

    // Unlock bitmap + CG index mapping
    yahbs_cg_t cg;
    CHECK(yahbs_pack_cg(0, &cg), "cg 0");
    uint16_t bits[YAHBS_CG_BYTES] = {0};
    CHECK(yahbs_unlock_mark(cg.asset, bits, err, sizeof(err)), "unlock mark: %s", err);
    CHECK((bits[0] & 1u) != 0, "unlock bit set");
    CHECK(yahbs_unlock_mark(cg.asset, bits, err, sizeof(err)), "unlock idempotent");
    CHECK(yahbs_unlock_save(bits), "unlock save");
    uint16_t loaded[YAHBS_CG_BYTES] = {0};
    CHECK(yahbs_unlock_load(loaded), "unlock load");
    CHECK(loaded[0] == bits[0], "unlock persisted");

    if (g_fail) {
        fprintf(stderr, "%u failure(s)\n", (unsigned)g_fail);
        return 1;
    }
    printf("OK\n");
    return 0;
}
