#!/usr/bin/env bash
# tools/host_raster.sh -- 32-bit host raster proof of the production UI.
#
# Builds the same LVGL version for a PE32/i386 host (pointer size 4, matching the
# ESP32-C3 ABI), links the production gal_ui/gal_media/gal_pack/gal_graph with the
# real TJpgDec decoder source (esp_jpeg component) and the shipped pack, renders
# into a real 320x240 RGB565 framebuffer, and checks the 3-strip 2x mapping,
# seams, real pack composition/removal/negative coordinates/union invalidation,
# Chinese text placement, and title/list pages.
#
# usage: tools/host_raster.sh <out-dir> [lvgl-src]
set -euo pipefail

repo_root="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)"
out_dir="${1:-${repo_root}/build/host-raster}"
lvgl_src="${2:-${repo_root}/managed_components/lvgl__lvgl}"
cc="${GAL_RASTER_CC:-${repo_root}/tools/zigcc32.sh}"
jpeg_dir="${repo_root}/managed_components/espressif__esp_jpeg"

if [[ ! -d "${lvgl_src}/src" ]]; then
    echo "ERROR: LVGL source not found at ${lvgl_src}" >&2
    exit 1
fi

mkdir -p "${out_dir}"
out_dir="$(cd "${out_dir}" && pwd)"
obj_dir="${out_dir}/lvgl-obj32"
app_obj="${out_dir}/app-obj32"
conf_dir="${out_dir}/conf"
mkdir -p "${obj_dir}" "${app_obj}" "${conf_dir}"

cat > "${conf_dir}/lv_conf.h" <<'CONF'
#ifndef LV_CONF_H
#define LV_CONF_H
#define LV_COLOR_DEPTH 16
#define LV_USE_OS LV_OS_NONE
#define LV_MEM_SIZE (64*1024)
#define LV_USE_LOG 0
#define LV_USE_FONT_COMPRESSED 1
#define LV_FONT_MONTSERRAT_14 1
#define LV_FONT_DEFAULT &lv_font_montserrat_14
#endif
CONF

config_key="$(sha256sum "${conf_dir}/lv_conf.h" | cut -c1-16)"
obj_dir="${out_dir}/lvgl-obj32-${config_key}"
mkdir -p "${obj_dir}"
if [[ ! -f "${out_dir}/lvgl-${config_key}.stamp" || ! -f "${out_dir}/liblvgl-host32.a" ]]; then
    echo "building LVGL for 32-bit host (first run) ..."
    compile_jobs=()
    while IFS= read -r f; do
        "${cc}" -c -O1 -w -DLV_CONF_INCLUDE_SIMPLE -I"${conf_dir}" -I"${lvgl_src}" \
            -I"${lvgl_src}/src" "$f" -o "${obj_dir}/$(basename "${f}" .c).o" &
        compile_jobs+=("$!")
        if (( ${#compile_jobs[@]} >= 6 )); then
            for compile_pid in "${compile_jobs[@]}"; do wait "$compile_pid"; done
            compile_jobs=()
        fi
    done < <(find "${lvgl_src}/src" -name '*.c')
    for compile_pid in "${compile_jobs[@]}"; do wait "$compile_pid"; done
    ( cd "${obj_dir}" && printf '%s\n' *.o > "${out_dir}/lvgl-obj32.list" \
        && ar rcs "${out_dir}/liblvgl-host32.a" @"${out_dir}/lvgl-obj32.list" )
    touch "${out_dir}/lvgl-${config_key}.stamp"
fi

# esp_jpeg（真 TJpgDec）：jpeg_decoder.c 用 managed 组件源码，tjpgd.c 用逐字节
# 相同的宿主副本（仅把 _WIN32 守卫改成 _MSC_VER，MinGW 也有 stdint.h）。
"${cc}" -c -O1 -w -include assert.h -include stdbool.h \
    -I"${repo_root}/tests/host_media/stubs" -I"${repo_root}/tests/host_media/vendor" \
    -I"${jpeg_dir}/include" "${jpeg_dir}/jpeg_decoder.c" -o "${out_dir}/jpeg_decoder.o"
"${cc}" -c -O1 -w -I"${repo_root}/tests/host_media/stubs" \
    -I"${repo_root}/tests/host_media/vendor" "${repo_root}/tests/host_media/vendor/tjpgd.c" \
    -o "${out_dir}/tjpgd.o"

compile_app() {
    local src="$1"
    "${cc}" -std=gnu17 -O1 -w -include stdbool.h \
        -I"${repo_root}/main" -I"${repo_root}/main/gal" \
        -I"${repo_root}/tests/host_media/stubs" -I"${repo_root}/tests/host_media/vendor" \
        -I"${repo_root}/tests/vendor" -I"${jpeg_dir}/include" \
        -I"${conf_dir}" -I"${lvgl_src}" -DLV_CONF_INCLUDE_SIMPLE \
        -c "$src" -o "${app_obj}/$(basename "${src}" .c).o"
}

for src in \
    "${repo_root}/tests/test_gal_ui_raster.c" \
    "${GAL_RASTER_UI_SOURCE:-${repo_root}/main/gal/gal_ui.c}" \
    "${repo_root}/main/gal/gal_media.c" \
    "${repo_root}/main/gal/gal_pack.c" \
    "${repo_root}/main/gal/gal_graph.c" \
    "${repo_root}/tests/host_media/gal_metrics_stub.c" \
    "${repo_root}/tests/host_media/jpeg_oracle.c" \
    "${repo_root}/tests/vendor/miniz_tinfl.c" \
    "${repo_root}/assets/fonts/gal_cjk_16.c" \
    "${repo_root}/assets/fonts/gal_cjk_20.c"; do
    compile_app "$src"
done

ar rcs "${out_dir}/libapp32.a" "${app_obj}"/*.o "${out_dir}/jpeg_decoder.o" "${out_dir}/tjpgd.o"
( cd "${out_dir}" && "${cc}" -o test_gal_ui_raster32.exe libapp32.a liblvgl-host32.a )

pack="${repo_root}/build-pack/mahoyo.pack"
cd "${out_dir}"
./test_gal_ui_raster32.exe "${out_dir}/raster-ui.ppm" "${pack}" | tee "${out_dir}/raster.log"
