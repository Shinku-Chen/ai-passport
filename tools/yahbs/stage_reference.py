#!/usr/bin/env python3
"""Independent stage references for the host compositor tests.

The references decode the pack's own JPEG strips with Pillow (not TJpgDec) and
apply the same documented blend/rounded-corner rules.  Comparing the native
compositor against these files therefore checks layering/alpha/geometry against
an independent decoder, with the JPEG-decoder difference measured separately.
"""
from __future__ import annotations

import hashlib
import io
import json
import struct
import sys
from pathlib import Path

import numpy as np
from PIL import Image

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(Path(__file__).resolve().parent))
from verify_pack import PackView, STRIP  # noqa: E402

W, H = 320, 180
SLOT_X = {0: 3, 1: 100, 2: 197}
RADIUS = 30


def rounded_span(y: int, width=320, height=240, radius=RADIUS):
    radius = min(radius, min(width, height) // 2)
    if y >= radius and y < height - radius:
        return 0, width - 1
    edge = radius - y if y < radius else y - (height - 1 - radius)
    inset = 0
    while (inset + 1) ** 2 + edge ** 2 <= radius ** 2:
        inset += 1
    return max(0, radius - inset), min(width - 1, width - radius + inset - 1)


def decode_strips(asset, width):
    data = asset["data"]
    magic, strip_h, n, w, h = struct.unpack_from("<HBBHH", data, 0)
    out = np.zeros((h, w), np.uint16)
    for k in range(n):
        c_off, c_len, a_off, a_len, rows, _, _ = STRIP.unpack_from(data, 8 + k * STRIP.size)
        im = Image.open(io.BytesIO(data[c_off:c_off + c_len])).convert("RGB")
        rgb = np.asarray(im)[:rows]
        out[k * strip_h:k * strip_h + rows] = rgb_to_565(rgb)
    return out


def decode_alpha(asset):
    data = asset["data"]
    magic, strip_h, n, w, h = struct.unpack_from("<HBBHH", data, 0)
    out = np.zeros((h, w), np.uint8)
    for k in range(n):
        c_off, c_len, a_off, a_len, rows, _, _ = STRIP.unpack_from(data, 8 + k * STRIP.size)
        rle = data[a_off:a_off + a_len]
        i = 0
        for y in range(rows):
            x = 0
            while x < w:
                cnt, val = rle[i], rle[i + 1]
                i += 2
                out[k * strip_h + y, x:x + cnt] = val
                x += cnt
    return out


def rgb_to_565(rgb):
    r = (rgb[..., 0].astype(np.uint16) >> 3) & 0x1F
    g = (rgb[..., 1].astype(np.uint16) >> 2) & 0x3F
    b = (rgb[..., 2].astype(np.uint16) >> 3) & 0x1F
    return (r << 11) | (g << 5) | b


def blend(dst, src, a):
    if a >= 255:
        return src
    dr = (dst >> 11) & 0x1F; dg = (dst >> 5) & 0x3F; db = dst & 0x1F
    sr = (src >> 11) & 0x1F; sg = (src >> 5) & 0x3F; sb = src & 0x1F
    r = (dr * (255 - a) + sr * a) // 255
    g = (dg * (255 - a) + sg * a) // 255
    b = (db * (255 - a) + sb * a) // 255
    return (r << 11) | (g << 5) | b


def blend_arr(dst, src, alpha):
    out = dst.copy()
    for i in np.ndindex(dst.shape):
        out[i] = blend(int(dst[i]), int(src[i]), int(alpha[i]))
    return out


def lerp(a, b, w):
    ar = (a >> 11) & 0x1F; ag = (a >> 5) & 0x3F; ab = a & 0x1F
    br = (b >> 11) & 0x1F; bg = (b >> 5) & 0x3F; bb = b & 0x1F
    r = ((ar * (255 - w) + br * w) // 255) << 11
    g = ((ag * (255 - w) + bg * w) // 255) << 5
    bl = (ab * (255 - w) + bb * w) // 255
    return r | g | bl


def compose(p, bg, figs, bg_from=None, weight=255):
    by_name = {a["name"]: a for a in p.assets()}
    out = np.zeros((H, W), np.uint16)
    cur = decode_strips(by_name[bg], W) if bg else None
    if cur is not None:
        out = cur
    if bg_from and weight < 255:
        old = decode_strips(by_name[bg_from], W)
        for y in range(H):
            for x in range(W):
                out[y, x] = lerp(int(old[y, x]), int(out[y, x]), weight)
    for slot, name in enumerate(figs):
        if not name:
            continue
        a = by_name[name]
        rgb = decode_strips(a, W)
        al = decode_alpha(a)
        x0 = SLOT_X[slot]
        for y in range(H):
            for x in range(120):
                av = int(al[y, x]) * 17
                av = av * weight // 255
                if av == 0:
                    continue
                out[y, x0 + x] = blend(int(out[y, x0 + x]), int(rgb[y, x]), av)
    # rounded corner mask (screen is 320x240; stage is the top 180 rows)
    for y in range(H):
        x1, x2 = rounded_span(y)
        out[y, :x1] = 0
        out[y, x2 + 1:] = 0
    return out


def main() -> int:
    pack = Path(sys.argv[1] if len(sys.argv) > 1 else ROOT / "build" / "yahbs.pack")
    p = PackView(pack.read_bytes())
    out_dir = Path(sys.argv[2] if len(sys.argv) > 2 else ROOT / "build" / "stage_ref")
    out_dir.mkdir(parents=True, exist_ok=True)
    scenarios = {
        "single": {"bg": "room_night.webp", "figs": [None, "claude/normal.webp", None]},
        "stack": {"bg": "classroom.webp",
                  "figs": ["doubao/normal.webp", "gemini/smile.webp", "gpt/normal.webp"]},
        "fade": {"bg": "room_night.webp", "figs": [None, "claude/smile.webp", None],
                 "from": "room_day.webp", "weight": 127},
        "cg": {"bg": "cg_beach_claude.webp", "figs": [None, None, None]},
    }
    manifest = {"pack_sha256": hashlib.sha256(pack.read_bytes()).hexdigest(),
                "scenarios": {}}
    for name, sc in scenarios.items():
        arr = compose(p, sc["bg"], sc["figs"], sc.get("from"), sc.get("weight", 255))
        raw = arr.astype("<u2").tobytes()
        path = out_dir / f"{name}.bin"
        path.write_bytes(raw)
        manifest["scenarios"][name] = {
            "file": path.name, "bytes": len(raw),
            "sha256": hashlib.sha256(raw).hexdigest(),
            "bg": sc["bg"], "figs": sc["figs"],
            "from": sc.get("from"), "weight": sc.get("weight", 255),
        }
    (out_dir / "manifest.json").write_text(
        json.dumps(manifest, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    print(f"wrote {len(scenarios)} references to {out_dir}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
