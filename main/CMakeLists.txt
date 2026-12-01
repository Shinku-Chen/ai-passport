# 《魔法使之夜》移植:图虚拟机 + 内容包 + 横屏阅读界面。
# baseline 的 demo_*.c / ui_pixel.c 保留在仓库里(可切回硬件自检 demo),
# 但不参与本应用构建。
idf_component_register(
    SRCS "main.c"
         "gal/gal_text.c"
         "gal/gal_graph.c"
         "gal/gal_pack.c"
         "gal/gal_store.c"
         "gal/gal_media.c"
         "gal/gal_jpeg_probe.c"
         "gal/gal_ima.c"
         "gal/gal_ogg.c"
         "gal/gal_music.c"
         "gal/gal_metrics.c"
         "gal/gal_input.c"
         "gal/gal_settings.c"
         "gal/gal_save.c"
         "gal/gal_progress.c"
         "gal/gal_ui.c"
         "gal/gal_app.c"
    INCLUDE_DIRS "." "gal"
    REQUIRES bsp lvgl opus esp_timer nvs_flash esp_hw_support esp_partition
)

# 中文字体子集(assets/fonts 下由 tools/gal_font.py 生成;源字体不入库)。
target_sources(${COMPONENT_LIB} PRIVATE
    "${CMAKE_CURRENT_LIST_DIR}/../assets/fonts/gal_cjk_16.c"
    "${CMAKE_CURRENT_LIST_DIR}/../assets/fonts/gal_cjk_20.c"
)

# 内容包:mahoyo.pack 由 tools/mahoyo_pack.py 从固定上游生成,烧到 assets 分区。
# 缺包时不阻止编译(应用会显示"内容包缺失"错误页),但完整镜像的校验门会失败。
set(MAHOYO_PACK "${CMAKE_CURRENT_LIST_DIR}/../build-pack/mahoyo.pack")
if(EXISTS "${MAHOYO_PACK}")
    # 复制进 build 目录:archive/verify 只接受构建目录内的产物路径。
    configure_file("${MAHOYO_PACK}" "${CMAKE_BINARY_DIR}/mahoyo-pack.bin" COPYONLY)
    esptool_py_flash_to_partition(flash "assets" "${CMAKE_BINARY_DIR}/mahoyo-pack.bin")
else()
    message(WARNING "build-pack/mahoyo.pack 不存在:先运行 tools/mahoyo_pack.py")
endif()
