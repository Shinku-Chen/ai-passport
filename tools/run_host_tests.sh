#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
OUT="${1:-build_totono_host_evidence}"
mkdir -p "$OUT"
CC="${CC:-gcc}"
PY="${PY:-python}"
"$CC" -std=c11 -Wall -Wextra -Werror -DAIR_IMAGE_HOST -Imain/air -Imain/vendor/tjpgd \
  tests/test_totono_all.c main/air/air_pack.c main/air/air_engine.c main/air/air_text.c \
  main/air/air_image.c main/vendor/tjpgd/tjpgd.c -o "$OUT/test_totono_all"
"$OUT/test_totono_all" main/air_data/air_pack.bin | tee "$OUT/host-pack-engine.log"
"$CC" -std=c11 -Wall -Wextra -Werror -DAIR_IMAGE_HOST -Imain/air -Itests/hamidashi_app_stubs \
  tests/test_totono_app.c main/air/air_app.c main/air/air_pack.c main/air/air_engine.c \
  main/air/air_text.c main/air/air_op_dma.c -o "$OUT/test_totono_app"
"$OUT/test_totono_app" main/air_data/air_pack.bin | tee "$OUT/host-app-keys.log"
"$CC" -std=c11 -Wall -Wextra -Werror -DAIR_IMAGE_HOST -DAIR_AUDIO_HOST -Imain/air -Imain/vendor/tjpgd \
  -Itests/hamidashi_app_stubs -Icomponents/bsp/include \
  tests/test_totono_av.c main/air/air_pack.c main/air/air_image.c main/air/air_op_dma.c \
  main/air/air_audio.c main/vendor/tjpgd/tjpgd.c -o "$OUT/test_totono_av"
"$OUT/test_totono_av" main/air_data/air_pack.bin | tee "$OUT/host-av-sync.log"
"$PY" tools/audit_totono_pack.py --pack main/air_data/air_pack.bin --source "${TOTONO_SRC:-build/upstream-totono/src/common}" --stage1 "${TOTONO_STAGE1:-tools/data}" --out "$OUT/pack-audit.json" | tee "$OUT/pack-audit.log"
TOTONO_EVIDENCE_OUT="$OUT" "$PY" tools/check_totono_font_media.py | tee "$OUT/font-media.log"
"$PY" tools/check_totono_alpha.py "$OUT/alpha-pack-check.json" | tee "$OUT/alpha-pack-check.log"
echo "HOST_TESTS_ALL_PASS"
