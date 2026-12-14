set(AIR_PACK_FILE "${CMAKE_CURRENT_LIST_DIR}/air_data/air_pack.bin")
set(AIR_FONT_FILE "${CMAKE_CURRENT_LIST_DIR}/../assets/fonts/air_cjk_16.c")
if(NOT EXISTS "${AIR_PACK_FILE}")
    message(FATAL_ERROR "Maitetsu resource pack is missing: ${AIR_PACK_FILE}. Run tools/maitetsu_pack.py with a local xuanyide01/maitetsu86-rw5 checkout; see README.md.")
endif()
if(NOT EXISTS "${AIR_FONT_FILE}")
    message(FATAL_ERROR "Maitetsu font subset is missing: ${AIR_FONT_FILE}. Run tools/maitetsu_font.py with the upstream font; see README.md.")
endif()

# Maitetsu Hachiroku route AI Passport application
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

if(NOT DEFINED MAITETSU_PART)
    set(MAITETSU_PART 1)
endif()
target_compile_definitions(${COMPONENT_LIB} PRIVATE MAITETSU_PART=${MAITETSU_PART})
message(STATUS "Maitetsu part ${MAITETSU_PART}")

target_sources(${COMPONENT_LIB} PRIVATE
    "${CMAKE_CURRENT_LIST_DIR}/../assets/fonts/air_cjk_16.c"
)
