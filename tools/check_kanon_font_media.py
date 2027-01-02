#!/usr/bin/env python3
"""Font/media coverage gate for Kanon Stage 2.

Verifies that the pack chartab + every runtime UI string literal is covered by
both generated LVGL fonts (16px and 20px) with LVGL-semantic cmap lookup, that
every glyph decodes with non-empty pixels (except space), and documents the
upstream TTF's missing U+3000 / U+50A8 ("储") handling.
"""
from __future__ import annotations

import argparse
import json
import re
import struct
import sys
from pathlib import Path
from fontTools.ttLib import TTFont

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "tools"))
import gal_font  # noqa: E402
import kanon_pack as kp  # noqa: E402


def pack_chartab(pack: Path):
    b = pack.read_bytes()
    magic, ver, total, nsec, flags = kp.HEADER.unpack_from(b, 0)
    assert magic == kp.MAGIC and total == len(b) and nsec == kp.SEC_COUNT
    typ, fl, off, count, size = kp.SECTION.unpack_from(b, kp.HEADER.size + 16 * kp.SEC["CHARTAB"])
    assert typ == kp.SEC["CHARTAB"]
    cps = struct.unpack_from("<" + "H" * count, b, off)
    return {chr(c) for c in cps if c}


def ui_literals():
    chars = set()
    files = list((ROOT / "main/air").glob("*.c")) + list((ROOT / "main/air").glob("*.h")) + [ROOT / "main/main.c"]
    for p in files:
        s = p.read_text(encoding="utf-8")
        for lit in re.findall(r'"(?:[^"\\]|\\.)*"', s):
            chars.update(c for c in lit if ord(c) > 0x7F)
    return chars


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--pack", type=Path, default=ROOT / "main/air_data/air_pack.bin")
    ap.add_argument("--font-ttf", type=Path,
                    default=Path("E:/Git-Workspace/Shinku-Chen/kanon-src/src/common/kanon-text.ttf"))
    ap.add_argument("--out", type=Path, required=True)
    args = ap.parse_args()
    errors = []

    tt = TTFont(str(args.font_ttf))
    cmap_tt = set(tt.getBestCmap() or ())
    chartab = pack_chartab(args.pack)
    ui_chars = ui_literals()
    raw = chartab | ui_chars
    # U+3000 normalization: generator folds full-width space to ASCII space.
    normalized = {" " if c == "\u3000" else c for c in raw if c not in "\r\n\t"}
    for cp in range(0x20, 0x7F):
        normalized.add(chr(cp))
    expected = {ord(c) for c in normalized}
    missing_ttf = sorted(cp for cp in expected if cp not in cmap_tt)
    if missing_ttf:
        errors.append("source TTF missing expected UI/pack codepoints: " + ",".join(f"U+{c:04X}" for c in missing_ttf))

    # Report special missing upstream codepoints.
    special = {}
    for label, cp in (("U+3000_ideographic_space", 0x3000), ("U+50A8_chu", 0x50A8),
                      ("U+5E27_zhen", 0x5E27), ("U+690D_zhi", 0x690D)):
        special[label] = {
            "in_source_ttf": cp in cmap_tt,
            "in_pack_chartab": chr(cp) in chartab,
            "in_ui_literals": chr(cp) in ui_chars,
            "handling": ("folded to ASCII U+0020 before font generation" if cp == 0x3000 else
                         "not present in pack/UI; UI copy uses 保存/读档 and avoids the missing glyph" if cp == 0x50A8 else
                         "not present in pack/UI; replaced in UI copy to stay within source TTF coverage"),
        }
        if cp in (0x3000, 0x50A8) and (chr(cp) in chartab or chr(cp) in ui_chars):
            errors.append(f"forbidden missing codepoint U+{cp:04X} present in runtime text")
        if cp == 0x3000 and chr(cp) in ui_chars:
            errors.append("U+3000 present in UI literals (should be normalized)")

    syms_path = ROOT / "assets/fonts/air_cjk_symbols.txt"
    syms = set(syms_path.read_text(encoding="utf-8").split("\n", 1)[1].strip("\n"))
    if {ord(c) for c in syms} != expected:
        errors.append("air_cjk_symbols.txt does not match expected codepoint union")

    font_info = {}
    for size in (16, 20):
        path = ROOT / "assets/fonts" / f"air_cjk_{size}.c"
        font = gal_font.parse_font(str(path))
        gids = {}
        missing = []
        empty = []
        for cp in sorted(expected):
            gid = gal_font.lookup_glyph_id(font, cp)
            if not gid or gid >= len(font["dsc"]):
                missing.append(cp)
                continue
            got = gal_font.decode_glyph(font, cp)
            if got is None:
                missing.append(cp)
                continue
            adv_w, bw, bh, ofs_x, ofs_y, nibbles = got
            gids[cp] = gid
            if cp != 0x20 and all(v == 0 for v in nibbles):
                empty.append(cp)
        if missing:
            errors.append(f"{size}px font missing {len(missing)} glyphs: " + " ".join(f"U+{c:04X}" for c in missing[:10]))
        if empty:
            errors.append(f"{size}px font has {len(empty)} blank non-space glyphs: " + " ".join(f"U+{c:04X}" for c in empty[:10]))
        font_info[str(size)] = {
            "file": str(path), "bytes": path.stat().st_size,
            "source_kb": round(path.stat().st_size / 1024, 1),
            "codepoints_checked": len(expected), "missing_glyphs": len(missing),
            "blank_non_space_glyphs": len(empty), "glyph_descriptors": len(font["dsc"]),
            "bitmap_bytes": len(font["bitmap"]), "line_height": font["line_height"],
            "base_line": font["base_line"],
            "sha256": __import__("hashlib").sha256(path.read_bytes()).hexdigest(),
        }

    metrics = ROOT / "main/air/air_font_metrics.h"
    mtext = metrics.read_text(encoding="utf-8")
    if "air_font_advance_px(uint32_t cp, int px)" not in mtext:
        errors.append("air_font_metrics.h lacks dual-size air_font_advance_px")
    report_path = ROOT / "assets/fonts/kanon-font-report.json"
    freport = json.loads(report_path.read_text(encoding="utf-8"))
    if freport.get("missing_glyphs") != 0 or freport.get("generated_codepoints") != len(expected):
        errors.append("kanon-font-report.json out of date vs current codepoint union")

    result = {
        "status": "PASS" if not errors else "FAIL",
        "errors": errors,
        "source_ttf": {"path": str(args.font_ttf), "bytes": args.font_ttf.stat().st_size,
                       "cmap_codepoints": len(cmap_tt), "glyphs": len(tt.getGlyphOrder())},
        "pack_chartab_codepoints": len(chartab),
        "ui_literal_codepoints": len(ui_chars),
        "ui_only_chars": "".join(sorted(ui_chars - chartab)),
        "expected_codepoints": len(expected),
        "special_missing_codepoints": special,
        "fonts": font_info,
        "metrics_header": {"file": str(metrics), "sha256": __import__("hashlib").sha256(metrics.read_bytes()).hexdigest(),
                           "dual_size_advance": True},
    }
    args.out.parent.mkdir(parents=True, exist_ok=True)
    args.out.write_text(json.dumps(result, ensure_ascii=False, indent=1), encoding="utf-8")
    print(json.dumps(result, ensure_ascii=False, indent=1))
    if errors:
        sys.exit(1)


if __name__ == "__main__":
    main()
