#!/usr/bin/env python3
"""Static meta gate for the checked-in Re:LieF near pack (no source checkout)."""
from __future__ import annotations
import json, struct, sys, zlib
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tools"))
import gal_font  # noqa: E402

ROOT = Path(__file__).resolve().parents[2]
PACK = ROOT / "assets/relief/near"
NONE = 0xffffffff


def u32(b, o):
    return struct.unpack_from("<I", b, o)[0]


def main():
    script = (PACK / "relief_script.bin").read_bytes()
    images = (PACK / "relief_images.bin").read_bytes()
    report = json.loads((PACK / "relief_pack_report.json").read_text("utf-8"))
    assert script[:8] == b"RELSC3\0\0"
    assert u32(script, 8) == 3 and u32(script, 12) == len(script)
    assert u32(script, 16) == (zlib.crc32(script[:16] + b"\0\0\0\0" + script[20:]) & NONE)
    h = struct.unpack_from("<62I", script, 8)
    assert h[7] == 8 and h[9] == 1334, "7 story nodes + OP entry / 1334 frames"
    assert h[25] == 101, "91 source chapters + 10 memories"
    assert h[36] == 50 and h[40] == 25, "dual gallery modes"
    assert h[41] == 115, "full source node count retained"
    assert h[33] == 16 and h[34] == 0 and h[37] == 8 and h[38] == 13 and h[39] == 9
    assert images[:8] == b"RELIM3\0\0"
    assert u32(images, 8) == 3 and u32(images, 12) == len(images)
    assert u32(images, 16) == (zlib.crc32(images[:16] + b"\0\0\0\0" + images[20:]) & NONE)
    assert u32(images, 20) == 932
    assert u32(images, 28) == 563
    assert u32(images, 36) == 2
    # Gallery mapping: R18 groups 0..24 and all-age 25..49, all images valid.
    gallery_count, gallery_off = u32(script, 124), u32(script, 128)
    image_count = u32(images, 20)
    r18_groups = set()
    allage_groups = set()
    for i in range(gallery_count):
        name, image, group = struct.unpack_from("<3I", script, gallery_off + i * 12)
        assert image < image_count, "gallery image id out of range"
        assert group < 50, "gallery group out of range"
        if group < 25:
            r18_groups.add(group)
        else:
            allage_groups.add(group)
    assert len(r18_groups) == 25 and len(allage_groups) == 25, "dual gallery groups"
    assert report["sourceCommit"] == "503c43c7e3a16dc60640fd6c9a097c6ff3965600"
    assert report["totalPackBytes"] == len(script) + len(images)
    fonts = json.loads((ROOT / "assets/fonts/relief_font_report.json").read_text("utf-8"))
    assert fonts["glyphs"] >= 3097 and fonts["missingGlyphs"] == 0 if "missingGlyphs" in fonts else True
    for size in ("16", "20"):
        assert fonts["sizes"][size]["missingGlyphs"] == 0
        assert fonts["sizes"][size]["verifiedGlyphs"] == fonts["glyphs"]
    print(f"PASS relief meta: {len(script)} + {len(images)} bytes, "
          f"{h[9]} frames, {fonts['glyphs']} glyphs/16+20")


if __name__ == "__main__":
    main()

