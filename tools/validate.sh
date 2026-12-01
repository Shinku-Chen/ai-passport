#!/usr/bin/env bash
set -euo pipefail

mode="${1:---all}"
repo_root="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)"

usage() {
    echo "Usage: $0 [--all|--static|--firmware]" >&2
}

run_static_checks() {
    local actionlint_bin
    local test_dir
    local dead_strip_flag

    # Apple ld does not accept --gc-sections; -dead_strip is the equivalent.
    dead_strip_flag="-Wl,--gc-sections"
    if [[ "$(uname -s)" == "Darwin" ]]; then
        dead_strip_flag="-Wl,-dead_strip"
    fi

    python3 tools/check_repo.py

    actionlint_bin="${ACTIONLINT_BIN:-}"
    if [[ -z "${actionlint_bin}" ]]; then
        actionlint_bin="$(command -v actionlint || true)"
    fi
    if [[ -z "${actionlint_bin}" || ! -x "${actionlint_bin}" ]]; then
        actionlint_bin="$(./tools/install-actionlint.sh)"
    fi
    "${actionlint_bin}" -color .github/workflows/*.yml

    test_dir="$(mktemp -d /tmp/ai-passport-host-tests.XXXXXX)"
    "${CC:-cc}" -std=c11 -Wall -Wextra -Werror -Imain \
        tests/test_ui_pixel_math.c main/ui_pixel_math.c \
        -o "${test_dir}/test_ui_pixel_math"
    "${test_dir}/test_ui_pixel_math"
    "${CC:-cc}" -std=c11 -Wall -Wextra -Werror -Imain \
        tests/test_demo_navigation.c main/demo_navigation.c \
        -o "${test_dir}/test_demo_navigation"
    "${test_dir}/test_demo_navigation"
    "${CC:-cc}" -std=c11 -Wall -Wextra -Werror -Imain \
        tests/test_key_guard.c -o "${test_dir}/test_key_guard"
    "${test_dir}/test_key_guard"
    "${CC:-cc}" -std=c11 -Wall -Wextra -Werror -Icomponents/bsp/src \
        tests/test_bsp_display_rounding.c components/bsp/src/bsp_display_rounding.c \
        -o "${test_dir}/test_bsp_display_rounding"
    "${test_dir}/test_bsp_display_rounding"
    "${CC:-cc}" -std=c11 -Wall -Wextra -Werror -Icomponents/bsp/src \
        tests/test_bsp_es8311_sleep_check.c components/bsp/src/bsp_es8311_sleep_check.c \
        -o "${test_dir}/test_bsp_es8311_sleep_check"
    "${test_dir}/test_bsp_es8311_sleep_check"
    "${CC:-cc}" -std=c11 -Wall -Wextra -Werror \
        -Itests/battery_stubs -Itests/bsp_stubs -Icomponents/bsp/include \
        tests/test_bsp_battery.c -o "${test_dir}/test_bsp_battery"
    "${test_dir}/test_bsp_battery"
    "${CC:-cc}" -std=c11 -Wall -Wextra -Werror \
        -Itests/bsp_stubs -Icomponents/bsp/include \
        tests/test_bsp_button.c -o "${test_dir}/test_bsp_button"
    "${test_dir}/test_bsp_button"
    "${CC:-cc}" -std=c11 -Wall -Wextra -Werror \
        -Itests/bsp_stubs -Icomponents/bsp/include \
        tests/test_bsp_lvgl_init.c components/bsp/src/bsp_display_rounding.c \
        -o "${test_dir}/test_bsp_lvgl_init"
    "${test_dir}/test_bsp_lvgl_init"
    "${CC:-cc}" -std=c11 -Wall -Wextra -Werror \
        -Itests/audio_stubs -Icomponents/bsp/include -Icomponents/bsp/src \
        tests/test_bsp_audio_recovery.c components/bsp/src/bsp_es8311_sleep_check.c \
        -o "${test_dir}/test_bsp_audio_recovery"
    "${test_dir}/test_bsp_audio_recovery"
    # GalGame 移植:排版分页纯逻辑(16px/20px 档、269 字长句、禁则、显式换行)。
    "${CC:-cc}" -std=c11 -Wall -Wextra -Werror -Imain -Imain/gal tests/test_gal_text.c main/gal/gal_text.c         -o "$test_dir/test_gal_text"
    "$test_dir/test_gal_text"
    # GalGame 移植:剧情图虚拟机(合成图回归 + 真包重放)。
    # 真包重放需要 build-pack/mahoyo.pack(由 tools/mahoyo_pack.py 从固定上游生成);
    # 缺包时只跑合成图回归,并在输出里显式注明,不假装覆盖了全量剧情。
    replay_pack=""
    if [[ -f build-pack/mahoyo.pack ]]; then
        replay_pack="build-pack/mahoyo.pack"
    fi
    "${CC:-cc}" -std=c11 -Wall -Wextra -Werror -Imain -Imain/gal tests/test_gal_graph.c main/gal/gal_graph.c main/gal/gal_pack.c         tests/host_media/gal_metrics_stub.c -o "$test_dir/test_gal_graph"
    if [[ -n "$replay_pack" ]]; then
        "$test_dir/test_gal_graph" "$replay_pack"
    else
        echo "NOTE: build-pack/mahoyo.pack absent; graph VM synthetic regression only." >&2
        "$test_dir/test_gal_graph"
    fi
    # GalGame 移植:自动进度 v3(CRC/包身份/边界/NVS 失败/旧 blob 迁移)。
    "${CC:-cc}" -std=c11 -Wall -Wextra -Werror -Imain -Imain/gal -Itests/gal_stubs         tests/test_gal_progress.c main/gal/gal_progress.c main/gal/gal_graph.c         -o "$test_dir/test_gal_progress"
    "$test_dir/test_gal_progress"
    # GalGame 移植:生产 reader 对真实 TEXT 全量(tinfl/Adler/块上限/负控)。
    "${CC:-cc}" -std=c11 -Wall -Wextra -Werror -Wno-type-limits -Imain -Imain/gal -Itests/gal_stubs -Itests/vendor -Itests/host_media/stubs         tests/test_gal_text_blocks.c main/gal/gal_pack.c main/gal/gal_graph.c         tests/vendor/miniz_tinfl.c tests/host_media/gal_metrics_stub.c -o "$test_dir/test_gal_text_blocks"
    if [[ -n "$replay_pack" ]]; then
        "$test_dir/test_gal_text_blocks" "$replay_pack"
    else
        echo "NOTE: build-pack/mahoyo.pack absent; text-block test skipped." >&2
    fi
    # GalGame 移植:指标所有权（LVGL 只允许 GUI owner 触碰）与故障计数。
    "${CC:-cc}" -std=gnu17 -O1 -Wall -Wextra -Werror -Wno-unused-variable         -Wno-unused-but-set-variable -Wno-unused-parameter         -Imain/gal -Itests/metrics_stubs tests/test_gal_metrics.c         main/gal/gal_metrics.c tests/metrics_stubs/metrics_stubs.c -lpthread         -o "$test_dir/test_gal_metrics"
    "$test_dir/test_gal_metrics"
    # GalGame 移植:按键管线（溢出保留 release、FIFO、丢弃计数）。
    "${CC:-cc}" -std=c11 -Wall -Wextra -Werror -Imain -Imain/gal -Icomponents/bsp/include         -DGAL_INPUT_HOST_THREADS -Itests/gal_stubs tests/test_gal_input.c main/gal/gal_input.c -lpthread         -o "$test_dir/test_gal_input"
    "$test_dir/test_gal_input"
    # GalGame 移植:真机挂载路径(真实 gal_store.c + esp_partition 适配层)。
    "${CC:-cc}" -std=c11 -Wall -Wextra -Werror -Imain -Imain/gal -Itests/gal_stubs         tests/test_gal_store.c main/gal/gal_store.c main/gal/gal_pack.c         tests/gal_stubs/esp_partition_stub.c tests/host_media/gal_metrics_stub.c -o "$test_dir/test_gal_store"
    if [[ -n "$replay_pack" ]]; then
        "$test_dir/test_gal_store" "$replay_pack"
    else
        echo "NOTE: build-pack/mahoyo.pack absent; store mount test skipped." >&2
    fi
    "${CC:-cc}" -std=c11 -Wall -Wextra -Werror -Imain -Imain/gal tests/test_gal_audio_envelope.c main/gal/gal_pack.c tests/host_media/gal_metrics_stub.c -o "$test_dir/test_gal_audio_envelope"
    "$test_dir/test_gal_audio_envelope"
    if [[ -n "$replay_pack" ]]; then
        "$test_dir/test_gal_audio_envelope" "$replay_pack" "$test_dir/audio-packets.bin"
        python3 tools/check_audio_envelope.py "$test_dir/audio-packets.bin" build-pack/mahoyo.pack.json
    fi
    # GalGame 移植:生产 music_task 在受控 RTOS/BSP 边界下跑真包两轨。
    if [[ -d components/opus/src_tree ]]; then
        "${CC:-cc}" -std=gnu17 -O1 -Imain -Imain/gal -Itests/music_stubs -Itests/host_media/stubs             -Icomponents/opus/src_tree/include -Icomponents/opus/src_tree -Icomponents/opus/src_tree/celt -Icomponents/opus/src_tree/silk -Icomponents/opus/src_tree/src             -DFIXED_POINT=1 -DDISABLE_FLOAT_API=1 -DVAR_ARRAYS=1 -DOPUS_HAVE_RTCD=0             -DOPUS_BUILD=1 -DPACKAGE_VERSION='"1.5.2"'             tests/test_gal_music.c main/gal/gal_music.c main/gal/gal_pack.c             tests/music_stubs/stubs.c tests/host_media/gal_metrics_stub.c             components/opus/src_tree/celt/*.c components/opus/src_tree/silk/*.c             components/opus/src_tree/silk/fixed/*.c components/opus/src_tree/src/*.c             -lpthread -o "$test_dir/test_gal_music"
        "$test_dir/test_gal_music" build-pack/mahoyo.pack
    else
        echo "NOTE: components/opus missing; music test skipped." >&2
    fi
    # 真实 LVGL framebuffer 光栅台（宿主构建，缓存在 build/host-raster）。
    ./tools/host_raster.sh "${repo_root}/build/host-raster" | tail -3
    # 生产 app 无动画鉴赏、保留音乐、真实阅读/导航及失败事务回归。
    ./tools/host_app_op.sh "${repo_root}/build/host-app-op" | tail -2
    PYTHONDONTWRITEBYTECODE=1 python3 tools/gal_font.py --check --out-dir assets/fonts
    for demo in audio low_power ble wifi; do
        "${CC:-cc}" -std=c11 -Wall -Wextra -Werror \
            -ffunction-sections -fdata-sections -Itests/demo_stubs -Imain \
            "tests/test_demo_${demo}_runtime.c" "${dead_strip_flag}" \
            -o "${test_dir}/test_demo_${demo}_runtime"
        "${test_dir}/test_demo_${demo}_runtime"
    done
    PYTHONDONTWRITEBYTECODE=1 python3 tests/test_battery_profile.py
    PYTHONDONTWRITEBYTECODE=1 python3 tests/test_mahoyo_portrait_bounds.py
    PYTHONDONTWRITEBYTECODE=1 python3 tests/test_mahoyo_storage.py
    PYTHONDONTWRITEBYTECODE=1 python3 tests/test_deep_sleep_contract.py
    PYTHONDONTWRITEBYTECODE=1 python3 tests/test_key_wake_contract.py
    PYTHONDONTWRITEBYTECODE=1 python3 tests/test_check_repo.py
    PYTHONDONTWRITEBYTECODE=1 python3 tests/test_verify_firmware.py
    PYTHONDONTWRITEBYTECODE=1 python3 tests/test_archive_firmware.py
    PYTHONDONTWRITEBYTECODE=1 python3 tests/test_install_passport_skills.py
    rm -rf "${test_dir}"
    echo "Host tests: PASS"
}

run_firmware_checks() (
    local validation_build_dir

    if ! command -v idf.py >/dev/null 2>&1; then
        echo "ERROR: idf.py is not available; activate ESP-IDF 5.5.3 first." >&2
        return 1
    fi

    if [[ ! -f build-pack/mahoyo.pack ]]; then
        echo "ERROR: build-pack/mahoyo.pack 缺失;先运行 tools/mahoyo_pack.py 生成内容包。" >&2
        echo "       (完整镜像缺少内容包不算 PASS。)" >&2
        return 1
    fi

    validation_build_dir="$(mktemp -d /tmp/ai-passport-firmware.XXXXXX)"
    trap 'case "${validation_build_dir}" in /tmp/ai-passport-firmware.*) rm -rf -- "${validation_build_dir}" ;; esac' EXIT

    SDKCONFIG_DEFAULTS="${repo_root}/sdkconfig.defaults" \
        idf.py -B "${validation_build_dir}" \
        -D "SDKCONFIG=${validation_build_dir}/sdkconfig" build
    idf.py -B "${validation_build_dir}" merge-bin \
        -o "${validation_build_dir}/FoloToy-AI-Passport-full.bin"
    python3 tools/mahoyo_image.py "${validation_build_dir}" -o "${validation_build_dir}/FoloToy-AI-Passport-full.bin"
    python3 tools/verify_firmware.py "${validation_build_dir}"
    PYTHONDONTWRITEBYTECODE=1 python3 tools/archive_firmware.py create \
        "${validation_build_dir}" --archive-root "${repo_root}/build/firmware"
    mkdir -p "${repo_root}/build"
    install -m 0644 \
        "${validation_build_dir}/FoloToy-AI-Passport-full.bin" \
        "${repo_root}/build/FoloToy-AI-Passport-full.bin"
    echo "Firmware build: PASS"
)

cd "${repo_root}"
case "${mode}" in
    --all)
        run_static_checks
        run_firmware_checks
        ;;
    --static)
        run_static_checks
        ;;
    --firmware)
        run_firmware_checks
        ;;
    *)
        usage
        exit 2
        ;;
esac
