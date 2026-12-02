# Re:LieF reader release build. The game content pack is not part of this repository.
set(RELIEF_CONTENT_DIR "$ENV{RELIEF_CONTENT_DIR}" CACHE PATH
    "Path to the authorized Re:LieF content pack directory (relief_script.bin / relief_images.bin)")
option(RELIEF_OPUS_AUDIO "Decode source Ogg Opus with esp_audio_codec" OFF)
option(RELIEF_MEDIA_DISABLED "Remove all audio/OP media and decoder" ON)

if(NOT RELIEF_CONTENT_DIR)
    message(FATAL_ERROR "Set RELIEF_CONTENT_DIR to the authorized Re:LieF content pack directory. See README.md.")
endif()
get_filename_component(relief_content_dir "${RELIEF_CONTENT_DIR}" ABSOLUTE BASE_DIR "${PROJECT_DIR}")
if(NOT EXISTS "${relief_content_dir}/relief_script.bin" OR NOT EXISTS "${relief_content_dir}/relief_images.bin")
    message(FATAL_ERROR "Re:LieF content pack not found in ${relief_content_dir}")
endif()
file(SHA256 "${relief_content_dir}/relief_script.bin" relief_script_sha)
if(NOT relief_script_sha STREQUAL "69844b5fe479a2223920d901e89b327d0d456733198979fd6b69fce779f6b142")
    message(FATAL_ERROR "relief_script.bin does not match the r14 full pack")
endif()
file(SHA256 "${relief_content_dir}/relief_images.bin" relief_images_sha)
if(NOT relief_images_sha STREQUAL "ea10b4883a38f17639b0ecdacef5da32dbe60779b14a8a8934bfded0087e97c3")
    message(FATAL_ERROR "relief_images.bin does not match the r14 full pack")
endif()

set(RELIEF_SRCS "main.c"
    "gal/gal_text.c"
    "gal/gal_settings.c"
    "gal/gal_ui.c"
    "relief/relief_pack.c"
    "relief/relief_crc32.c"
    "relief/relief_vm.c"
    "relief/relief_image.c"
    "relief/relief_app.c"
    "relief/relief_input.c"
    "relief/tjpgd/tjpgd.c")
set(RELIEF_REQUIRES bsp lvgl esp_timer nvs_flash esp_hw_support esp_rom)
if(RELIEF_MEDIA_DISABLED)
    list(APPEND RELIEF_SRCS "relief/relief_media_none.c")
elseif(RELIEF_OPUS_AUDIO)
    list(APPEND RELIEF_SRCS "relief/relief_media_opus.c")
    list(APPEND RELIEF_REQUIRES esp_audio_codec)
else()
    list(APPEND RELIEF_SRCS "relief/relief_media.c")
endif()

idf_component_register(
    SRCS ${RELIEF_SRCS}
    INCLUDE_DIRS "." "gal" "relief" "relief/tjpgd"
    REQUIRES ${RELIEF_REQUIRES}
)

option(RELIEF_STACK_USAGE "Emit -fstack-usage for main" OFF)
if(RELIEF_STACK_USAGE)
    target_compile_options(${COMPONENT_LIB} PRIVATE -fstack-usage)
endif()

target_compile_definitions(${COMPONENT_LIB} PUBLIC RELIEF_READER=1)
if(RELIEF_OPUS_AUDIO AND NOT RELIEF_MEDIA_DISABLED)
    target_compile_definitions(${COMPONENT_LIB} PUBLIC RELIEF_OPUS_AUDIO=1)
endif()
if(RELIEF_MEDIA_DISABLED)
    target_compile_definitions(${COMPONENT_LIB} PUBLIC RELIEF_MEDIA_DISABLED=1)
endif()

target_sources(${COMPONENT_LIB} PRIVATE
    "${CMAKE_CURRENT_LIST_DIR}/../assets/fonts/relief_cjk_16.c"
)

target_add_binary_data(${COMPONENT_LIB} "${relief_content_dir}/relief_script.bin" BINARY)
target_add_binary_data(${COMPONENT_LIB} "${relief_content_dir}/relief_images.bin" BINARY)
