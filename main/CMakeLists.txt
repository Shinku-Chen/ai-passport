set(AIR_PACK_FILE "${CMAKE_CURRENT_LIST_DIR}/air_data/air_pack.bin")
set(AIR_FONT_16 "${CMAKE_CURRENT_LIST_DIR}/../assets/fonts/air_cjk_16.c")
set(AIR_FONT_20 "${CMAKE_CURRENT_LIST_DIR}/../assets/fonts/air_cjk_20.c")
if(NOT EXISTS "${AIR_PACK_FILE}")
    message(FATAL_ERROR "Kanon resource pack is missing: ${AIR_PACK_FILE}. Build it with tools/kanon_pack.py.")
endif()
if(NOT EXISTS "${AIR_FONT_16}" OR NOT EXISTS "${AIR_FONT_20}")
    message(FATAL_ERROR "Kanon font subsets are missing. Run tools/kanon_font.py.")
endif()

# Kanon AI Passport single-package application (B192).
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

target_sources(${COMPONENT_LIB} PRIVATE
    "${AIR_FONT_16}"
    "${AIR_FONT_20}"
)
