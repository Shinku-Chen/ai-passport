// Re:LieF application flow gate with the real app state machine, real pack,
// real NVS stub and deterministic gal_ui/image/media host stubs.
#include "relief_app.h"
#include "gal_ui_stub.h"
#include "bsp_button.h"
#include "nvs.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

bool relief_host_load(const char *script, const char *images);
static relief_app_t app;
static int failures, checks;

#define CHECK(cond, msg) do { ++checks; if (!(cond)) { ++failures; \
    fprintf(stderr, "FAIL %s:%d %s\n", __FILE__, __LINE__, msg); } } while (0)

static void key(uint8_t btn, uint8_t ev)
{
    relief_key_t k = { .btn = btn, .ev = ev };
    (void)relief_app_key(&app, &k);
}
static void press(uint8_t b) { key(b, BSP_BTN_PRESS); }
static void click(uint8_t b) { press(b); key(b, BSP_BTN_CLICK); key(b, BSP_BTN_RELEASE); }
static void long_press(uint8_t b) { press(b); key(b, BSP_BTN_LONG); }
static void release(uint8_t b) { key(b, BSP_BTN_RELEASE); }

static void title_to_row(int row)
{
    for (int i = 0; i < row; ++i) click(BSP_BTN_DOWN);
    click(BSP_BTN_OK);
}
static void menu_to_row(int row)
{
    for (int i = 0; i < row; ++i) click(BSP_BTN_DOWN);
    click(BSP_BTN_OK);
}

int main(int argc, char **argv)
{
    if (argc != 3) { fprintf(stderr, "usage: %s script images\n", argv[0]); return 2; }
    nvs_stub_reset();
    if (!relief_host_load(argv[1], argv[2])) return 2;
    if (!relief_app_init(&app)) return 2;

    extern int relief_test_title_full_shows;
    CHECK(relief_test_title_full_shows > 0, "boot page requests title art");
    CHECK(host_page == GAL_PAGE_START, "boot page is start");
    click(BSP_BTN_OK);
    CHECK(host_page == GAL_PAGE_TITLE, "start -> title");
    CHECK(host_row_count[GAL_LIST_TITLE] == 6, "title has six menu rows");
    CHECK(!strcmp(host_rows[GAL_LIST_TITLE][0], "开始游戏"), "title row 0");
    CHECK(!strcmp(host_rows[GAL_LIST_TITLE][5], "关于"), "title row 5 is about");

    click(BSP_BTN_OK);
    CHECK(host_page == GAL_PAGE_GAME, "new game enters game");
    CHECK(!strcmp(host_text, "我现在是被告人。") || strstr(host_text, "我现在是被告人") != NULL,
          "first natural Chinese line");
    CHECK(host_typing, "first line types");
    char first[2048];
    snprintf(first, sizeof(first), "%s", host_text);
    click(BSP_BTN_OK);
    CHECK(strcmp(first, host_text) != 0, "short OK advances");

    // Walk to the source's first choice (1_2) and take 反对.
    int guard = 0;
    while (host_page != GAL_PAGE_CHOICE && guard++ < 4000) click(BSP_BTN_OK);
    CHECK(host_page == GAL_PAGE_CHOICE, "reached first source choice");
    CHECK(host_choice_count == 2, "choice has two options");
    CHECK(!strcmp(host_choice_labels[0], "赞成") && !strcmp(host_choice_labels[1], "反对"),
          "choice labels exact");
    CHECK(app.vm.state.node == 2, "choice is node 1_2");
    click(BSP_BTN_DOWN);
    click(BSP_BTN_OK);
    CHECK(app.vm.state.node == 4, "chose 反对 node 1_2_choice_2");
    guard = 0;
    while (host_page != GAL_PAGE_ENDING && guard++ < 1000) click(BSP_BTN_OK);
    CHECK(host_page == GAL_PAGE_ENDING, "near unit ends on an explicit scope page");
    CHECK(strstr(host_ending_title, "近端体验结束") != NULL, "scope end is not fake completion");
    CHECK(app.vm.view.scope_end, "scope end flag set");

    // New game, save a manual slot, then cold-reinitialize and load it.
    nvs_stub_reset();
    memset(&app, 0, sizeof(app));
    CHECK(relief_app_init(&app), "cold init 1");
    click(BSP_BTN_OK); click(BSP_BTN_OK);
    for (int i = 0; i < 80; ++i) click(BSP_BTN_OK);
    char saved_text[2048];
    snprintf(saved_text, sizeof(saved_text), "%s", host_text);
    const uint16_t saved_node = app.vm.state.node;
    const uint32_t saved_index = app.vm.state.index;
    long_press(BSP_BTN_OK);
    CHECK(host_page == GAL_PAGE_MENU, "long OK opens menu");
    menu_to_row(1);                 // 存档
    CHECK(host_page == GAL_PAGE_SAVE, "save page");
    click(BSP_BTN_OK);              // slot 0
    CHECK(app.slots[0].used && !app.slots[0].corrupt, "slot 0 saved and validated");
    long_press(BSP_BTN_OK);         // back to menu
    CHECK(host_page == GAL_PAGE_MENU, "save page back to menu");
    click(BSP_BTN_UP);              // menu cursor was on 存档; reset to row 0
    menu_to_row(1);                 // 存档 again
    click(BSP_BTN_DOWN);            // slot 1
    nvs_stub_fail_next_write(1);
    click(BSP_BTN_OK);
    CHECK(!app.slots[1].used, "failed save does not occupy the slot");
    long_press(BSP_BTN_OK);
    CHECK(host_page == GAL_PAGE_MENU, "failed save returns to menu");
    menu_to_row(5);                 // 返回标题
    CHECK(host_page == GAL_PAGE_TITLE, "menu -> title");

    memset(&app, 0, sizeof(app));
    CHECK(relief_app_init(&app), "cold init 2");
    click(BSP_BTN_OK);              // start -> title
    title_to_row(2);                // 读档
    CHECK(host_page == GAL_PAGE_LOAD, "load page after cold restart");
    click(BSP_BTN_OK);              // slot 0
    CHECK(host_page == GAL_PAGE_GAME, "cold load returns to game");
    CHECK(app.vm.state.node == saved_node && app.vm.state.index == saved_index,
          "cold load restores node/index");
    CHECK(strcmp(host_text, saved_text) == 0 || strstr(saved_text, host_text) != NULL,
          "cold load restores visible text");

    // Corrupt the on-disk slot and require rejection without touching live state.
    uint8_t blob[1024];
    size_t len = sizeof(blob);
    esp_err_t blob_err = nvs_get_blob(app.nvs, "s01", blob, &len);
    CHECK(blob_err == ESP_OK, "slot blob readable");
    blob[20] ^= 0x40;
    CHECK(nvs_stub_store("relief", "s01", blob, len) == ESP_OK, "slot corrupt write");
    const uint16_t live_node = app.vm.state.node;
    const uint32_t live_index = app.vm.state.index;
    long_press(BSP_BTN_OK);
    menu_to_row(2);                 // 读档
    CHECK(host_page == GAL_PAGE_LOAD, "load page for corrupt slot");
    click(BSP_BTN_OK);
    CHECK(host_page == GAL_PAGE_LOAD, "corrupt load stays on load page");
    CHECK(strstr(host_notice, "校验") != NULL || strstr(host_notice, "无法") != NULL,
          "corrupt save has visible rejection");
    CHECK(app.vm.state.node == live_node && app.vm.state.index == live_index,
          "corrupt load did not mutate live state");

    // Settings: default all-age, explicit R18 toggle, R18 gallery entry, back.
    nvs_stub_reset();
    memset(&app, 0, sizeof(app));
    CHECK(relief_app_init(&app), "cold init 3");
    click(BSP_BTN_OK);              // start -> title
    title_to_row(3);                // 设置
    CHECK(host_page == GAL_PAGE_SETTINGS, "settings page");
    CHECK(host_row_count[GAL_LIST_SETTINGS] == 8, "settings has eight rows");
    click(BSP_BTN_DOWN); click(BSP_BTN_OK);   // font 20px
    CHECK(host_font_large == 1, "20px font selected");
    for (int i = 0; i < 5; ++i) click(BSP_BTN_DOWN); // adult row 6
    CHECK(!strcmp(host_rows[GAL_LIST_SETTINGS][6], "成人剧情"), "adult row label");
    CHECK(!strcmp(host_values[GAL_LIST_SETTINGS][6], "全年龄"), "default is all-age");
    click(BSP_BTN_OK);
    CHECK(!strcmp(host_values[GAL_LIST_SETTINGS][6], "R18 完整"), "adult toggled to R18");
    long_press(BSP_BTN_OK);
    CHECK(host_page == GAL_PAGE_TITLE, "settings long OK -> title");
    for (int i = 0; i < 3; ++i) click(BSP_BTN_UP);
    title_to_row(4);                // ExtrA
    CHECK(host_page == GAL_PAGE_GALLERY, "ExtrA gallery hub");
    CHECK(host_row_count[GAL_LIST_GALLERY] == 6, "R18 gallery hub has six rows");
    CHECK(!strcmp(host_rows[GAL_LIST_GALLERY][0], "CG 鉴赏 R18"), "R18 row visible");
    menu_to_row(0);                 // R18 CG
    CHECK(host_page == GAL_PAGE_RECALL, "R18 CG group list opens");
    CHECK(host_row_count[GAL_LIST_RECALL] > 0, "R18 CG groups present");
    long_press(BSP_BTN_OK);         // back to gallery
    CHECK(host_page == GAL_PAGE_GALLERY, "R18 CG list long OK -> gallery");
    menu_to_row(2);                 // 章节目录
    CHECK(host_page == GAL_PAGE_CHAPTER, "chapter list");
    CHECK(host_row_count[GAL_LIST_CHAPTER] > 0, "chapter rows present");
    for (int i = 0; i < 7; ++i) click(BSP_BTN_DOWN);  // move past the packed chapter records
    int disabled = 0;
    for (int i = 0; i < host_row_count[GAL_LIST_CHAPTER]; ++i)
        if (!host_row_enabled[GAL_LIST_CHAPTER][i]) ++disabled;
    CHECK(disabled > 0, "unpacked chapters are visibly disabled GATE rows");
    long_press(BSP_BTN_OK);
    CHECK(host_page == GAL_PAGE_GALLERY, "chapter long OK -> gallery");
    long_press(BSP_BTN_OK);
    CHECK(host_page == GAL_PAGE_TITLE, "gallery long OK -> title");
    click(BSP_BTN_UP); click(BSP_BTN_OK); // title row 4 -> 3 settings
    CHECK(host_page == GAL_PAGE_SETTINGS, "settings again");
    for (int i = 0; i < 6; ++i) click(BSP_BTN_DOWN); // settings_sel resets on entry
    click(BSP_BTN_OK);              // adult row 6: toggle back to all-age
    CHECK(!strcmp(host_values[GAL_LIST_SETTINGS][6], "全年龄"), "adult toggled back to all-age");
    long_press(BSP_BTN_OK);
    CHECK(host_page == GAL_PAGE_TITLE, "settings long OK -> title 2");
    for (int i = 0; i < 4; ++i) click(BSP_BTN_UP);
    title_to_row(4);
    CHECK(host_page == GAL_PAGE_GALLERY, "all-age gallery hub");
    CHECK(host_row_count[GAL_LIST_GALLERY] == 4, "all-age gallery hides R18/recall rows");
    CHECK(strcmp(host_rows[GAL_LIST_GALLERY][0], "CG 鉴赏 R18") != 0, "no R18 row in all-age");

    // An explicit R18 choice must survive a cold restart (NVS persistence).
    gal_settings_t persisted;
    gal_settings_default(&persisted);
    persisted.adult_mode = 1;
    CHECK(gal_settings_store(&persisted), "persist explicit R18");
    memset(&app, 0, sizeof(app));
    CHECK(relief_app_init(&app), "cold init 4");
    CHECK(app.settings.adult_mode == 1, "explicit R18 survives cold init");

    release(BSP_BTN_OK); release(BSP_BTN_UP); release(BSP_BTN_DOWN);
    if (failures) { fprintf(stderr, "%d/%d checks failed\n", failures, checks); return 1; }
    printf("PASS relief app flow: %d checks\n", checks);
    return 0;
}

