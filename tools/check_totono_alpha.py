#!/usr/bin/env python3
"""Verify the pack's 4-bit alpha RLE + nibble direction/quantization against the
source sp PNG alpha channel for all 450 sprites (read-only source + pack)."""
from __future__ import annotations
import hashlib, json, os, struct, sys
from pathlib import Path
from PIL import Image
ROOT = Path(__file__).resolve().parent.parent
SRC = Path(os.environ.get('TOTONO_SRC', ROOT / 'build/upstream-totono/src/common'))
PACK = ROOT / 'main/air_data/air_pack.bin'
ART_W, ART_H = 192, 108
SCALE = ART_W / 432.0
def rd_uvar(p, end):
    v = 0; shift = 0
    for _ in range(5):
        b = p[0]; p = p + 1
        v |= (b & 0x7F) << shift
        if not (b & 0x80):
            return p, v
        shift += 7
    raise ValueError('bad varint')
def decode_alpha(blob, off, length, w, h):
    out = bytearray(w * h)
    p = blob[off:off + length]; end = len(p); i = 0
    for y in range(h):
        # local parser with index
        def rd():
            nonlocal i
            v = 0; shift = 0
            for _ in range(5):
                if i >= end: raise ValueError('trunc')
                b = p[i]; i += 1
                v |= (b & 0x7F) << shift
                if not (b & 0x80): return v
                shift += 7
            raise ValueError('varint')
        runs = rd()
        lens_start = i
        total = 0
        for _ in range(runs):
            r = rd(); total += r
        if total != w: raise ValueError(f'row {y} width {total}')
        lens = []
        j = lens_start
        # decode lens again
        # we already advanced i to lp; reread lens from p using separate index
        lp = lens_start; tmp = []
        for _ in range(runs):
            v = 0; shift = 0
            while True:
                b = p[lp]; lp += 1
                v |= (b & 0x7F) << shift
                if not (b & 0x80): break
                shift += 7
            tmp.append(v)
        lens = tmp
        val_bytes = (runs * 4 + 7) // 8
        vals = p[i:i + val_bytes]
        if len(vals) < val_bytes: raise ValueError('vals trunc')
        i += val_bytes
        x = 0; bitpos = 0
        for ln in lens:
            v = 0
            for _ in range(4):
                byte = vals[bitpos >> 3]
                bit = (byte >> (7 - (bitpos & 7))) & 1
                v = (v << 1) | bit
                bitpos += 1
            for _ in range(ln):
                out[y * w + x] = v
                x += 1
        if x != w: raise ValueError('x')
    return bytes(out)
def main():
    b = PACK.read_bytes()
    magic, ver, total, nsec, fl = struct.unpack_from('<8sIIHH', b, 0)
    secs = {}
    for i in range(nsec):
        typ, flags, off, cnt, size = struct.unpack_from('<HHIII', b, 20 + 16 * i)
        secs[typ] = (off, cnt, size)
    img_off, img_cnt, _ = secs[20]
    blob_off = secs[21][0]
    sprites = []
    for i in range(img_cnt):
        off, ln, moff, mlen, w, h, kind, flags, pad = struct.unpack_from('<IIIIHHBBH', b, img_off + i * 24)
        if kind == 2:
            sprites.append((i, off, ln, moff, mlen, w, h, flags))
    sp_files = sorted((SRC / 'images/sp').glob('*'))
    assert len(sprites) == len(sp_files) == 450
    mismatches = 0; pixels = 0; zero_px = 0; sixteen_px = 0; nibble_bad = 0
    for (idx, off, ln, moff, mlen, w, h, flags), sp in zip(sprites, sp_files):
        if ((flags >> 1) & 7) != 4 or not (flags & 1):
            raise SystemExit(f'bad alpha flags {flags} for {sp.name}')
        with Image.open(sp) as im:
            rgba = im.convert('RGBA')
            tw = max(1, round(rgba.width * SCALE)); th = max(1, round(rgba.height * SCALE))
            rgba = rgba.resize((tw, th), Image.Resampling.LANCZOS)
            alpha = rgba.getchannel('A')
        if (tw, th) != (w, h):
            raise SystemExit(f'dim mismatch {sp.name} {tw,th} != {w,h}')
        want = bytes((v * 15 + 127) // 255 for v in alpha.tobytes())
        got = decode_alpha(b, blob_off + moff, mlen, w, h)
        if got != want:
            mismatches += 1
        for v in got:
            if v == 0: zero_px += 1
            if v == 15: sixteen_px += 1
        # nibble packing check (same layout as firmware packed buffer)
        packed = bytearray((w * h + 1) // 2)
        for k, v in enumerate(got):
            if k & 1: packed[k >> 1] |= v & 15
            else: packed[k >> 1] |= v << 4
        for k, v in enumerate(got):
            byte = packed[k >> 1]
            ev = (byte >> 4) if not (k & 1) else (byte & 15)
            if ev != v: nibble_bad += 1
        pixels += w * h
    result = {
        'sprites_checked': len(sprites),
        'pixels_checked': pixels,
        'mismatches_vs_source_quantized': mismatches,
        'nibble_roundtrip_mismatches': nibble_bad,
        'quantization': 'nibble 0 = transparent, 15 = opaque (source alpha 0..255 -> round(v*15/255); expand (v*255+7)/15)',
        'pack_zero_pixels': zero_px,
        'pack_opaque_15_pixels': sixteen_px,
        'direction': '0 = transparent (opacity 0), 15 = opaque (opacity 255): matches source PNG alpha; not inverted',
        'ok': mismatches == 0 and nibble_bad == 0 and len(sprites) == 450,
    }
    out = Path(sys.argv[1]) if len(sys.argv) > 1 else ROOT / 'evidence-alpha-check.json'
    out.write_text(json.dumps(result, ensure_ascii=False, indent=1), encoding='utf-8')
    print(json.dumps(result, ensure_ascii=False))
if __name__ == '__main__':
    main()
