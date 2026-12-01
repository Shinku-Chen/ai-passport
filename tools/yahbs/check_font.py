#!/usr/bin/env python3
"""Check the generated LVGL font tables against the pagination metrics.

LVGL's fmt_txt tables store advance widths in 1/16 px and
lv_font_get_glyph_dsc_fmt_txt() converts them with (adv + 8) >> 4, so the C
paginator must use the returned value directly as pixels.  This script parses
the generated glyph_dsc rows, applies the same conversion, and compares them
with Pillow's advances for the frozen symbol inventory.
"""
from __future__ import annotations

import re
import sys
from pathlib import Path

from PIL import ImageFont

ROOT = Path(__file__).resolve().parents[2]
FONT = ROOT / "source" / "fonts" / "NotoSansSC-VF.ttf"
FONT_C = {
    13: Path("D:/Git-Workspace/Shinku-Chen/ai-passport/.cindy-worktrees/tender-ritchie/assets/fonts/yahbs_cjk_13.c"),
    16: Path("D:/Git-Workspace/Shinku-Chen/ai-passport/.cindy-worktrees/tender-ritchie/assets/fonts/yahbs_cjk_16.c"),
    20: Path("D:/Git-Workspace/Shinku-Chen/ai-passport/.cindy-worktrees/tender-ritchie/assets/fonts/yahbs_cjk_20.c"),
}
INVENTORY = Path("D:/Git-Workspace/Shinku-Chen/ai-passport/.cindy-worktrees/tender-ritchie/assets/fonts/yahbs_cjk_symbols.txt")


def main() -> int:
    chars = []
    for line in INVENTORY.read_text(encoding="utf-8").splitlines():
        if not line.startswith("#"):
            chars.extend(ch for ch in line if ch not in "\r\n\t")
    cps = sorted(ord(c) for c in chars)
    print(f"inventory: {len(cps)} code points")
    failures = 0
    for size, path in FONT_C.items():
        text = path.read_text(encoding="utf-8")
        block = text.split("glyph_dsc[] = {", 1)[1].split("};", 1)[0]
        adv = [int(m.group(1)) for m in
               re.finditer(r"\.adv_w = (\d+)", block)][1:]  # id 0 reserved
        if len(adv) != len(cps):
            print(f"{size}px: dsc rows {len(adv)} != inventory {len(cps)}")
            failures += 1
            continue
        font = ImageFont.truetype(str(FONT), size, layout_engine=ImageFont.Layout.BASIC)
        bad = 0
        worst = 0
        for cp, raw in zip(cps, adv):
            expected_raw = int(round(font.getlength(chr(cp)) * 16))
            # lv_font_get_glyph_dsc_fmt_txt: (adv_w + (1 << 3)) >> 4
            got_px = (raw + 8) >> 4
            want_px = (expected_raw + 8) >> 4
            if got_px != want_px:
                bad += 1
                worst = max(worst, abs(got_px - want_px))
        print(f"{size}px: rows {len(adv)}, pixel-advance mismatches {bad}, worst {worst}")
        failures += bad
    return 1 if failures else 0


if __name__ == "__main__":
    raise SystemExit(main())
