#!/usr/bin/env bash
# tools/host_app_op.sh -- 32-bit host harness for the production gallery OP entry.
#
# Builds the production gal_app state machine with NVS/RTOS/audio stubs and the
# real pack, then verifies: gallery entry, full-audio timing, natural return to
# the same row, skip, replay, no NVS writes, and a corrupted OP frame failing
# closed without advancing the VM.
#
# usage: tools/host_app_op.sh <out-dir> [lvgl-src]
set -euo pipefail

repo_root="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)"
out_dir="${1:-${repo_root}/build/host-app-op}"
lvgl_src="${2:-${repo_root}/managed_components/lvgl__lvgl}"
cc="${GAL_RASTER_CC:-${repo_root}/tools/zigcc32.sh}"
jpeg_dir="${repo_root}/managed_components/espressif__esp_jpeg"

mkdir -p "${out_dir}"
out_dir="$(cd "${out_dir}" && pwd)"
obj="${out_dir}/obj32"
mkdir -p "${obj}"

# LVGL 32-bit archive：复用 host_raster.sh 的缓存。
if [[ ! -f "${repo_root}/build/host-raster/liblvgl-host32.a" ]]; then
    "${repo_root}/tools/host_raster.sh" "${repo_root}/build/host-raster" >/dev/null
fi

# libopus 32-bit archive（缓存）。
opus_obj="${out_dir}/opus-obj32"
if [[ ! -f "${out_dir}/libopus32.a" ]]; then
    mkdir -p "${opus_obj}"
    src="${repo_root}/components/opus/src_tree"
    for f in "${src}"/celt/*.c "${src}"/silk/*.c "${src}"/silk/fixed/*.c "${src}"/src/*.c; do
        "${cc}" -c -O1 -w -DFIXED_POINT=1 -DDISABLE_FLOAT_API=1 -DVAR_ARRAYS=1 \
            -DOPUS_HAVE_RTCD=0 -DOPUS_BUILD=1 -DPACKAGE_VERSION='"1.5.2"' \
            -I"${src}" -I"${src}/include" -I"${src}/celt" -I"${src}/silk" -I"${src}/src" \
            "$f" -o "${opus_obj}/$(basename "${f}" .c).o"
    done
    ( cd "${opus_obj}" && ar rcs "${out_dir}/libopus32.a" *.o )
fi

INC="-I${repo_root}/main -I${repo_root}/main/gal -I${repo_root}/components/bsp/include \
     -I${jpeg_dir}/include -I${repo_root}/tests/gal_stubs -I${repo_root}/tests/music_stubs \
     -I${repo_root}/tests/host_media/stubs -I${repo_root}/tests/host_media/vendor \
     -I${repo_root}/tests/vendor -I${repo_root}/components/opus/src_tree/include \
     -I${repo_root}/build/host-raster/conf -I${lvgl_src} -DLV_CONF_INCLUDE_SIMPLE \
     -include stdbool.h -DHOST_NO_THREADS -DGAL_MUSIC_TEST_COMMANDS"

for src in "${repo_root}/tests/test_gal_app_op.c" "${repo_root}/main/gal/gal_app.c" \
           "${repo_root}/main/gal/gal_ui.c" "${repo_root}/main/gal/gal_media.c" \
           "${repo_root}/main/gal/gal_pack.c" "${repo_root}/main/gal/gal_graph.c" \
           "${repo_root}/main/gal/gal_music.c" "${repo_root}/main/gal/gal_settings.c" \
           "${repo_root}/main/gal/gal_save.c" "${repo_root}/main/gal/gal_progress.c" \
           "${repo_root}/main/gal/gal_text.c" "${repo_root}/main/gal/gal_input.c" "${repo_root}/tests/music_stubs/stubs.c" \
           "${repo_root}/tests/gal_stubs/nvs_stub.c" \
           "${repo_root}/tests/host_media/gal_metrics_stub.c" \
           "${repo_root}/tests/host_media/jpeg_oracle.c" \
           "${repo_root}/tests/vendor/miniz_tinfl.c"; do
    app_test_flags=()
    if [[ "$src" == "${repo_root}/main/gal/gal_ui.c" ]]; then
        app_test_flags=(-Dlv_image_set_src=gal_test_image_set_src)
    fi
    "${cc}" -std=gnu17 -O1 -w ${INC} "${app_test_flags[@]}" -c "$src" -o "${obj}/$(basename "${src}" .c).o"
done
"${cc}" -c -O1 -w -include assert.h -include stdbool.h \
    -I"${repo_root}/tests/host_media/stubs" -I"${repo_root}/tests/host_media/vendor" \
    -I"${jpeg_dir}/include" "${jpeg_dir}/jpeg_decoder.c" -o "${obj}/jpeg_decoder.o"
"${cc}" -c -O1 -w -I"${repo_root}/tests/host_media/stubs" \
    -I"${repo_root}/tests/host_media/vendor" "${repo_root}/tests/host_media/vendor/tjpgd.c" \
    -o "${obj}/tjpgd.o"
"${cc}" -c -O1 -w -I"${repo_root}/main" -I"${repo_root}/build/host-raster/conf" -I"${lvgl_src}" -DLV_CONF_INCLUDE_SIMPLE "${repo_root}/assets/fonts/gal_cjk_16.c" \
    -o "${obj}/gal_cjk_16.o"
"${cc}" -c -O1 -w -I"${repo_root}/main" -I"${repo_root}/build/host-raster/conf" -I"${lvgl_src}" -DLV_CONF_INCLUDE_SIMPLE "${repo_root}/assets/fonts/gal_cjk_20.c" \
    -o "${obj}/gal_cjk_20.o"

( cd "${obj}" && ar rcs "${out_dir}/libapp-op32.a" *.o )
( cd "${out_dir}" && cp "${repo_root}/build/host-raster/liblvgl-host32.a" . \
    && "${cc}" -o test_gal_app_op.exe libapp-op32.a liblvgl-host32.a libopus32.a )

python3 "${repo_root}/tools/gal_font.py" --out-dir "${repo_root}/assets/fonts" --oracle-output "${out_dir}/font-oracle.bin"
cd "${out_dir}"
MAHOYO_FONT_ORACLE="${out_dir}/font-oracle.bin" MAHOYO_PACK="${repo_root}/build-pack/mahoyo.pack" ./test_gal_app_op.exe | tee app-op.log
