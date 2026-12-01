#!/usr/bin/env python3
"""Byte-exact merge/slice verification for the frozen YAHBS firmware capsule."""
from __future__ import annotations

import hashlib
import json
import struct
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
BUILD = ROOT / "build"


def sha(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()


def main() -> int:
    boot = BUILD / "bootloader" / "bootloader.bin"
    part = BUILD / "partition_table" / "partition-table.bin"
    app = BUILD / "FoloToy-AI-Passport.bin"
    merged = BUILD / "FoloToy-AI-Passport-full.bin"
    for p in (boot, part, app, merged):
        if not p.exists():
            print(f"missing {p}", file=sys.stderr)
            return 1
    blob = merged.read_bytes()
    errors = []

    def slice_at(off: int, data: bytes, name: str) -> None:
        if blob[off:off + len(data)] != data:
            errors.append(f"{name} slice mismatch at 0x{off:x}")

    slice_at(0x0, boot.read_bytes(), "bootloader")
    slice_at(0x8000, part.read_bytes(), "partition table")
    slice_at(0x10000, app.read_bytes(), "app")
    if len(blob) != 0x10000 + len(app.read_bytes()):
        errors.append("merged tail length")

    # ESP image header: magic, segment count, flash mode/size/freq, entry.
    if app.read_bytes()[:1] != b"\xE9":
        errors.append("app image magic")
    # Partition table: verify app entry and bounds.
    pt = part.read_bytes()
    app_entry = None
    for i in range(0, len(pt), 32):
        e = pt[i:i + 32]
        if len(e) < 32 or e[:2] != b"\xaa\x50":
            break
        ptype, subtype, off, size = struct.unpack_from("<BBII", e, 2)
        label = e[12:28].split(b"\x00", 1)[0].decode("ascii", "replace")
        if label == "factory":
            app_entry = (off, size, ptype, subtype)
    if not app_entry:
        errors.append("no factory partition")
    else:
        off, size, ptype, subtype = app_entry
        if off != 0x10000 or ptype != 0 or subtype != 0:
            errors.append(f"factory partition {ptype}/{subtype} at {off:#x}")
        if len(app.read_bytes()) > size:
            errors.append("app exceeds partition")
    # Embedded pack must appear verbatim inside the app image.
    pack = ROOT / "assets" / "yahbs" / "yahbs.pack"
    pdata = pack.read_bytes()
    idx = app.read_bytes().find(pdata[:64])
    if idx < 0:
        errors.append("pack not embedded in app")
        pack_off = None
    else:
        pack_off = idx
        if app.read_bytes()[idx:idx + len(pdata)] != pdata:
            errors.append("embedded pack bytes differ")
    report = {
        "ok": not errors,
        "errors": errors,
        "slices": {
            "bootloader": {"offset": 0, "bytes": len(boot.read_bytes()), "sha256": sha(boot)},
            "partition_table": {"offset": 0x8000, "bytes": len(part.read_bytes()), "sha256": sha(part)},
            "app": {"offset": 0x10000, "bytes": len(app.read_bytes()), "sha256": sha(app)},
        },
        "merged": {"bytes": len(blob), "sha256": sha(merged)},
        "pack": {"bytes": len(pdata), "sha256": sha(pack), "app_offset": pack_off},
        "factory": ({"offset": app_entry[0], "size": app_entry[1],
                     "free": app_entry[1] - len(app.read_bytes())}
                    if app_entry else None),
    }
    (BUILD / "merge_verify.json").write_text(
        json.dumps(report, indent=2) + "\n", encoding="utf-8")
    print(json.dumps(report, indent=2))
    return 0 if not errors else 1


if __name__ == "__main__":
    raise SystemExit(main())
