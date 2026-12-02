#!/usr/bin/env python3
"""v4 script layer dedupe: 4-byte map + unique layer records.

Frames, text blocks, strings, visuals, edges, chapters, endings and gallery are
copied byte-for-byte. Only the layer table is replaced by a map; decoded text
and every layer record are identical. Script version becomes 4.
"""
from __future__ import annotations
import argparse, hashlib, json, struct, zlib
from pathlib import Path

MAGIC = b"RELSC3\x00\x00"
PAIRS = [
    ("node", 48), ("frame", 24), ("block", 16), ("visual", 8),
    ("layer", 24), ("var", 8), ("cond", 12), ("effect", 12),
    ("edge", 24), ("chapter", 12), ("ending", 12), ("gallery", 12),
]


def u32(b, o):
    return struct.unpack_from("<I", b, o)[0]


def p32(*v):
    return struct.pack("<" + "I" * len(v), *v)


def crc(b):
    return zlib.crc32(b) & 0xffffffff


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--pack", type=Path, required=True)
    ap.add_argument("--out", type=Path, required=True)
    a = ap.parse_args()
    old = (a.pack / "relief_script.bin").read_bytes()
    if old[:8] != MAGIC or u32(old, 8) != 3 or u32(old, 12) != len(old):
        raise SystemExit("expected v3 script pack")
    counts = {name: u32(old, 36 + i * 8) for i, (name, _) in enumerate(PAIRS)}
    offsets = {name: u32(old, 40 + i * 8) for i, (name, _) in enumerate(PAIRS)}
    strings_off, strings_size = u32(old, 132), u32(old, 136)
    episode, title, source, start = u32(old, 20), u32(old, 24), u32(old, 28), u32(old, 32)
    reserved = [u32(old, 140 + i * 4) for i in range(9)]

    rows = {}
    for name, stride in PAIRS:
        n, off = counts[name], offsets[name]
        if off + n * stride > len(old):
            raise SystemExit(f"table {name} out of range")
        rows[name] = [old[off + i * stride:off + (i + 1) * stride] for i in range(n)]

    layer_map, unique, index = [], [], {}
    for r in rows["layer"]:
        if r not in index:
            index[r] = len(unique)
            unique.append(r)
        layer_map.append(index[r])

    blob = bytearray(256)
    header = [4, 0, 0, episode, title, source, start]
    table_pos = {}
    for name, _ in PAIRS:
        if name == "layer":
            header.extend((len(rows["layer"]), len(blob)))
            table_pos["layer"] = len(blob)
            blob.extend(b"".join(p32(m) for m in layer_map))
        else:
            header.extend((len(rows[name]), len(blob)))
            table_pos[name] = len(blob)
            for r in rows[name]:
                blob.extend(r)
    unique_off = len(blob)
    for r in unique:
        blob.extend(r)
    header.extend((len(blob), strings_size))
    header.extend(reserved[:9] + [len(unique), unique_off])
    header.extend([0] * 18)
    blob.extend(old[strings_off:strings_off + strings_size])
    for bi, r in enumerate(rows["block"]):
        off, comp, raw, c = struct.unpack("<4I", r)
        struct.pack_into("<4I", blob, table_pos["block"] + bi * 16,
                         len(blob), comp, raw, c)
        blob.extend(old[off:off + comp])
    blob[:8] = MAGIC
    header[1] = len(blob)
    struct.pack_into("<" + "I" * len(header), blob, 8, *header)
    struct.pack_into("<I", blob, 16, crc(blob))

    a.out.mkdir(parents=True, exist_ok=True)
    (a.out / "relief_script.bin").write_bytes(blob)
    for name in ("relief_images.bin", "relief_pack_report.json"):
        (a.out / name).write_bytes((a.pack / name).read_bytes())
    rep = json.loads((a.pack / "relief_pack_report.json").read_text(encoding="utf-8"))
    rep["scriptVersion"] = 4
    rep["layerDedupe"] = True
    rep["uniqueLayers"] = len(unique)
    rep["scriptBytes"] = len(blob)
    rep["scriptSha256"] = hashlib.sha256(blob).hexdigest()
    rep["totalPackBytes"] = len(blob) + len((a.out / "relief_images.bin").read_bytes())
    (a.out / "relief_pack_report.json").write_text(
        json.dumps(rep, ensure_ascii=False, indent=2), encoding="utf-8")
    print(json.dumps({
        "script": len(blob), "old": len(old), "saved": len(old) - len(blob),
        "layers": len(rows["layer"]), "uniqueLayers": len(unique),
        "scriptSha256": rep["scriptSha256"],
        "imageSha256": hashlib.sha256((a.out / "relief_images.bin").read_bytes()).hexdigest(),
    }, ensure_ascii=False))


if __name__ == "__main__":
    main()

