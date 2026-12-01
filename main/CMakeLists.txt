set(GINKA_CONTENT_PACK "$ENV{GINKA_CONTENT_PACK}" CACHE FILEPATH
    "Path to the GINKA full 160x90 content pack")
if(NOT GINKA_CONTENT_PACK)
    message(FATAL_ERROR "Set GINKA_CONTENT_PACK to the complete GINKA content pack. See README.en_US.md.")
endif()
get_filename_component(ginka_content_pack "${GINKA_CONTENT_PACK}" ABSOLUTE BASE_DIR "${PROJECT_DIR}")
if(NOT EXISTS "${ginka_content_pack}")
    message(FATAL_ERROR "GINKA content pack not found: ${ginka_content_pack}")
endif()
file(SHA256 "${ginka_content_pack}" ginka_content_sha)
if(NOT ginka_content_sha STREQUAL "0e7afc2a931b9a3d19bdeb1c7cc07d6102e9fcbef029a3cbfee74a90785fed94")
    message(FATAL_ERROR "GINKA content pack does not match the full 160x90 release pack")
endif()

idf_component_register(
    SRCS "main.c"
         "ginka/ginka_pack.c"
         "ginka/ginka_story.c"
         "ginka/ginka_save.c"
         "ginka/ginka_text.c"
         "ginka/ginka_store_nvs.c"
         "ginka/ginka_app.c"
         "ginka/ginka_image.c"
         "ginka/ginka_font_16.c"
         "ginka/ginka_font_20.c"
         "ginka/ginka_content_pack.S"
    INCLUDE_DIRS "." "ginka"
    REQUIRES bsp lvgl nvs_flash esp_timer
)
target_compile_definitions(${COMPONENT_LIB} PRIVATE GINKA_INLINE_STAGE_ART)
set_source_files_properties(ginka/ginka_content_pack.S PROPERTIES
    COMPILE_DEFINITIONS "GINKA_PACK_PATH=\"${ginka_content_pack}\""
    OBJECT_DEPENDS "${ginka_content_pack}")
