#!/usr/bin/env bash
# Host regression for the YAHBS port.  Requires a generated pack and the
# independent stage references:
#   python tools/yahbs/build_pack.py --ffmpeg <ffmpeg> ...
#   python tools/yahbs/stage_reference.py build/yahbs.pack build/stage_ref
set -euo pipefail
cd "$(dirname "$0")/../.."
CC="${CC:-$(command -v gcc || command -v cc)}"
PACK="${PACK:-assets/yahbs/yahbs.pack}"
: "${REFS:?set REFS to the stage_reference.py output directory}"
OUT=".hostbuild"
mkdir -p "$OUT"

echo "[1/8] pack + text pagination + VM closure/save anchors"
"$CC" -std=c11 -Wall -Wextra -Werror -Imain -Itests/yahbs -Itests/yahbs/stubs \
  tests/yahbs/reader_test.c tests/yahbs/metrics.c \
  main/yahbs_pack.c main/yahbs_text.c main/yahbs_vm.c -o "$OUT/reader_test"
"$OUT/reader_test" "$PACK"

echo "[2/8] TJpgDec strip validation + stage composition vs Pillow reference"
"$CC" -std=c11 -Wall -Wextra -Werror -Imain -Itests/yahbs/stubs \
  -Itests/yahbs/vendor/tjpgd \
  tests/yahbs/stage_test.c main/yahbs_pack.c main/yahbs_image.c \
  main/yahbs_stage.c main/yahbs_rain.c main/yahbs_rain_frames.c \
  main/yahbs_text.c tests/yahbs/vendor/tjpgd/tjpgd.c \
  -lm -o "$OUT/stage_test"
"$OUT/stage_test" "$PACK" "$REFS"

echo "[3/8] real LVGL 9 PARTIAL framebuffer (full/ROI/name-tag)"
"$CC" -std=gnu11 -O1 -w -DLV_CONF_INCLUDE_SIMPLE -Itests/yahbs/lvgl_conf \
  -Imanaged_components/lvgl__lvgl -Imain -Itests/yahbs/stubs \
  -Itests/yahbs/vendor/tjpgd \
  tests/yahbs/lvgl_stage_test.c tests/yahbs/vendor/tjpgd/tjpgd.c \
  main/yahbs_pack.c main/yahbs_image.c main/yahbs_stage.c main/yahbs_text.c \
  main/yahbs_rain.c main/yahbs_rain_frames.c \
  $(find managed_components/lvgl__lvgl/src -name '*.c' | sort) \
  -lm -o "$OUT/lvgl_stage_test"
"$OUT/lvgl_stage_test" "$PACK" "$REFS"

echo "[4/8] real fixed-point libopus + Ogg owner + concurrent mixing/ACK/fault"
"$CC" -std=c11 -O2 -w -DFIXED_POINT -DOPUS_BUILD -DVAR_ARRAYS -DOPUS_EXPORT= \
  -Icomponents/opus/libopus/include -Icomponents/opus/libopus/src \
  -Icomponents/opus/libopus/celt -Icomponents/opus/libopus/silk \
  -Icomponents/opus/libopus/silk/fixed -Icomponents/opus/libopus/silk/float \
  -Imain -Itests/yahbs/stubs -Itests/yahbs/stubs/freertos \
  tests/yahbs/audio_test.c tests/yahbs/host_shim.c \
  main/yahbs_audio.c main/yahbs_pack.c \
  $(find components/opus/libopus/src components/opus/libopus/celt \
      components/opus/libopus/silk -name '*.c' \
      ! -path '*/arm/*' ! -path '*/x86/*' ! -path '*/float/*' \
      ! -path '*/tests/*' ! -path '*/test/*' ! -name '*_demo.c' \
      ! -name 'opus_compare.c' ! -name 'test_*.c' | sort) \
  -lm -pthread -o "$OUT/audio_test"
"$OUT/audio_test" "$PACK"

echo "[5/8] versioned save CRC/identity/NVS"
"$CC" -std=c11 -Wall -Wextra -Werror -Imain -Itests/yahbs/stubs \
  tests/yahbs/save_test.c tests/yahbs/nvs_shim.c \
  main/yahbs_pack.c main/yahbs_save.c -o "$OUT/save_test"
"$OUT/save_test" "$PACK"

echo "[6/8] bounded input queue ordering/overflow/RELEASE"
"$CC" -std=c11 -Wall -Wextra -Werror -Imain -Itests/yahbs/stubs \
  tests/yahbs/input_test.c main/yahbs_input.c -pthread -o "$OUT/input_test"
"$OUT/input_test"

echo "[7/8] source-derived rain fixed-seed trace + bounded raster"
RAIN_REF="${RAIN_REF:-tools/yahbs/rain_ref.txt}"
if [[ -n "${RAIN_PNG:-}" ]]; then
  python tools/yahbs/rain_reference.py \
    --png "${RAIN_PNG}" \
    --out "$OUT/rain_ref.txt"
  RAIN_REF="$OUT/rain_ref.txt"
fi
"$CC" -std=c11 -Wall -Wextra -Werror -Imain \
  tests/yahbs/rain_test.c main/yahbs_rain.c main/yahbs_rain_frames.c \
  -o "$OUT/rain_test"
"$OUT/rain_test" "$RAIN_REF"

echo "[8/8] source CSS intro fade/delay + hold/userForward"
python tools/yahbs/intro_reference.py --out "$OUT/intro_ref.txt"
"$CC" -std=c11 -Wall -Wextra -Werror -Imain -Itests/yahbs -Itests/yahbs/stubs \
  tests/yahbs/intro_test.c main/yahbs_pack.c main/yahbs_text.c main/yahbs_vm.c \
  -o "$OUT/intro_test"
"$OUT/intro_test" "$PACK" "$OUT/intro_ref.txt"

echo "ALL HOST TESTS PASS"
