# main/CMakeLists.txt —— 《Your account has been suspended》离线阅读器。
set(YAHBS_PACK_FILE "${CMAKE_CURRENT_LIST_DIR}/../assets/yahbs/yahbs.pack" CACHE FILEPATH
    "YAHBS 资源包（tools/yahbs/build_pack.py 生成）")
if(NOT EXISTS "${YAHBS_PACK_FILE}")
    message(FATAL_ERROR "找不到 ${YAHBS_PACK_FILE}，先运行 tools/yahbs/build_pack.py")
endif()

idf_component_register(
    SRCS "main.c"
         "yahbs_app.c"
         "yahbs_pack.c"
         "yahbs_text.c"
         "yahbs_font.c"
         "yahbs_image.c"
         "yahbs_stage.c"
         "yahbs_rain.c"
         "yahbs_rain_frames.c"
         "yahbs_input.c"
         "yahbs_audio.c"
         "yahbs_save.c"
         "yahbs_vm.c"
    INCLUDE_DIRS "."
    REQUIRES bsp lvgl esp_timer nvs_flash esp_hw_support esp_jpeg opus esp_rom
    EMBED_FILES "${YAHBS_PACK_FILE}"
)

target_sources(${COMPONENT_LIB} PRIVATE
    "${CMAKE_CURRENT_LIST_DIR}/../assets/fonts/yahbs_cjk_13.c"
    "${CMAKE_CURRENT_LIST_DIR}/../assets/fonts/yahbs_cjk_16.c"
    "${CMAKE_CURRENT_LIST_DIR}/../assets/fonts/yahbs_cjk_20.c"
)
target_compile_definitions(${COMPONENT_LIB} PUBLIC LV_LVGL_H_INCLUDE_SIMPLE=1)
