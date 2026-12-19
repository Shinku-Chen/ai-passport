set(AIR_PACK_FILE "${CMAKE_CURRENT_LIST_DIR}/air_data/air_pack.bin")
set(AIR_FONT_FILE "${CMAKE_CURRENT_LIST_DIR}/../assets/fonts/air_cjk_16.c")
if(NOT EXISTS "${AIR_PACK_FILE}")
    message(FATAL_ERROR "Hamidashi resource pack is missing: ${AIR_PACK_FILE}. Copy a final HMPK01 pack built by tools/hamidashi_pack.py.")
endif()
if(NOT EXISTS "${AIR_FONT_FILE}")
    message(FATAL_ERROR "Hamidashi font subset is missing: ${AIR_FONT_FILE}. Run tools/hamidashi_font.py with the upstream hamidashi-text.otf.")
endif()

# Hamidashi Creative AI Passport application (one package per firmware)
idf_component_register(
    SRCS "main.c"
         "air/air_pack.c"
         "air/air_engine.c"
         "air/air_text.c"
         "air/air_image.c"
         "air/air_ui.c"
         "air/air_op_dma.c"
         "air/air_store.c"
         "air/air_audio.c"
         "air/air_app.c"
         "vendor/tjpgd/tjpgd.c"
    INCLUDE_DIRS "." "air" "vendor/tjpgd"
    REQUIRES bsp lvgl esp_timer nvs_flash esp_hw_support
    EMBED_FILES "air_data/air_pack.bin"
)

if(NOT DEFINED HAMIDASHI_PKG)
    set(HAMIDASHI_PKG 0)
endif()
target_compile_definitions(${COMPONENT_LIB} PRIVATE HAMIDASHI_PKG=${HAMIDASHI_PKG})
message(STATUS "Hamidashi package ${HAMIDASHI_PKG}")

target_sources(${COMPONENT_LIB} PRIVATE
    "${CMAKE_CURRENT_LIST_DIR}/../assets/fonts/air_cjk_16.c"
)
