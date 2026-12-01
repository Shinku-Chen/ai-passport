cmake_minimum_required(VERSION 3.20)
project(ginka_host C)
set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

set(LVGL_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../../managed_components/lvgl__lvgl")
file(GLOB_RECURSE LVGL_SOURCES "${LVGL_DIR}/src/*.c")
set(GINKA_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../../main/ginka")

add_executable(ginka_host
    host_main.c
    ${GINKA_DIR}/ginka_app.c
    ${GINKA_DIR}/ginka_image.c
    ${GINKA_DIR}/ginka_pack.c
    ${GINKA_DIR}/ginka_story.c
    ${GINKA_DIR}/ginka_save.c
    ${GINKA_DIR}/ginka_text.c
    ${GINKA_DIR}/ginka_font_16.c
    ${GINKA_DIR}/ginka_font_20.c
    ${LVGL_SOURCES}
)
target_include_directories(ginka_host PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}"
    "${CMAKE_CURRENT_SOURCE_DIR}/stubs"
    "${GINKA_DIR}"
    "${LVGL_DIR}"
    "${LVGL_DIR}/src"
)
target_compile_definitions(ginka_host PRIVATE LV_CONF_INCLUDE_SIMPLE GINKA_HOST)
target_compile_options(ginka_host PRIVATE -O0 -g)


# GNU ld can count requests from the app and LVGL without modifying either.
if(CMAKE_C_COMPILER_ID STREQUAL "GNU" AND NOT APPLE)
    target_sources(ginka_host PRIVATE host_heap.c)
    target_compile_definitions(ginka_host PRIVATE GINKA_HOST_HEAP)
    target_link_options(ginka_host PRIVATE -Wl,--wrap=malloc,--wrap=realloc,--wrap=free)
endif()
