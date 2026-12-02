#!/usr/bin/env bash
# Re:LieF release host gate: full pack route walk and title image decode.
set -euo pipefail
repo_root="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/../.." && pwd)"
cd "$repo_root"
if [[ -z "${RELIEF_CONTENT_DIR:-}" || ! -f "${RELIEF_CONTENT_DIR}/relief_script.bin" ]]; then
    echo "SKIP Re:LieF host tests: set RELIEF_CONTENT_DIR to the authorized full pack"
    exit 0
fi
pack="${RELIEF_CONTENT_DIR}"
work="$(mktemp -d "${TMPDIR:-/tmp}/relief-host.XXXXXX")"
cc_bin="${CC:-cc}"
if ! command -v "$cc_bin" >/dev/null 2>&1; then cc_bin=gcc; fi
trap 'rm -rf "$work"' EXIT

echo "== Re:LieF release host tests =="
"$cc_bin" -std=gnu11 -O1 -Wall -Wextra -Werror -Imain/relief -Itests/relief_host \
    tests/relief_host/test_relief_full_routes.c main/relief/relief_pack.c \
    main/relief/relief_crc32.c main/relief/relief_vm.c tests/relief_host/tinfl_shim.c \
    -o "$work/test_relief_full_routes"
"$work/test_relief_full_routes" "$pack/relief_script.bin"

"$cc_bin" -std=gnu11 -Wall -Wextra -Werror -DRELIEF_IMAGE_HOST -Imain/relief -Itests/relief_host \
    tests/relief_host/test_relief_title_image.c main/relief/relief_image.c \
    main/relief/relief_pack.c main/relief/relief_crc32.c main/relief/tjpgd/tjpgd.c \
    tests/relief_host/tinfl_shim.c -o "$work/test_relief_title_image"
"$work/test_relief_title_image" "$pack/relief_script.bin" "$pack/relief_images.bin"

if [[ -n "${RELIEF_SOURCE:-}" && -d "${RELIEF_SOURCE}/src/common/story" ]]; then
    PYTHONDONTWRITEBYTECODE=1 python3 tools/relief_audit.py --source "$RELIEF_SOURCE" \
        --pack "$pack" --fonts assets/fonts --out "$work/audit.json" --repro
else
    echo "SKIP Re:LieF source/image audit: set RELIEF_SOURCE to the pinned relief-rw5 checkout"
fi
echo "== Re:LieF release host tests PASS =="
