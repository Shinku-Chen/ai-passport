# 《青鸟 / AOI TORI》AI Passport 横屏离线阅读器。
# 内容包烧到独立的 assets 分区；应用只编译 reader，不编译 baseline demo。
idf_component_register(
    SRCS "main.c"
         "aoitori/aoitori_pack.c"
         "aoitori/miniz_tinfl.c"
         "aoitori/aoitori_text.c"
         "aoitori/aoitori_gfx.c"
         "aoitori/aoitori_ui.c"
         "aoitori/aoitori_store.c"
         "aoitori/aoitori_audio.c"
         "aoitori/aoitori_input.c"
         "aoitori/aoitori_app.c"
    INCLUDE_DIRS "." "aoitori"
                 "${CMAKE_CURRENT_LIST_DIR}/../managed_components/lvgl__lvgl"
    REQUIRES bsp lvgl opus esp_timer nvs_flash esp_hw_support esp_partition
)

target_sources(${COMPONENT_LIB} PRIVATE
    "${CMAKE_CURRENT_LIST_DIR}/../assets/fonts/gal_cjk_16.c"
    "${CMAKE_CURRENT_LIST_DIR}/../assets/fonts/gal_cjk_20.c"
)

set(AOITORI_PACK "${CMAKE_CURRENT_LIST_DIR}/../build-pack/aoitori.pack" CACHE FILEPATH
    "AOI TORI 内容包")
if(EXISTS "${AOITORI_PACK}")
    configure_file("${AOITORI_PACK}" "${CMAKE_BINARY_DIR}/aoitori-pack.bin" COPYONLY)
    esptool_py_flash_to_partition(flash "assets" "${CMAKE_BINARY_DIR}/aoitori-pack.bin")
else()
    message(WARNING "build-pack/aoitori.pack 不存在:先运行 tools/aoitori_pack.py")
endif()
