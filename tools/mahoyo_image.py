#!/usr/bin/env python3
"""Assemble a complete 8 MB flash image for the Mahoyo port.

`idf.py merge-bin` stops at the last artifact, which leaves the tail of the
8 MB layout unbound. This tool reads the build's `flash_args`, places every
artifact at its offset in a full 8 MiB image (erased flash = 0xFF), checks the
partition table covers every offset/length, and writes a manifest with the
SHA-256 of the image and of each part.

Usage:
  python3 tools/mahoyo_image.py <build-dir> [-o out.bin] [--flash-size 0x800000]
"""

import argparse
import hashlib
import json
import os
import struct
import sys

PART_ENTRY = 32
PART_MAGIC = b"\xaa\x50"
FLASH_SIZES = {"1MB": 0x100000, "2MB": 0x200000, "4MB": 0x400000,
               "8MB": 0x800000, "16MB": 0x1000000}


def sha256(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def read_flash_args(path):
    text = open(path, encoding="utf-8").read()
    size = 0x800000
    entries = []
    tokens = text.split()
    for token in tokens:
        if token in FLASH_SIZES:
            size = FLASH_SIZES[token]
        elif token.startswith("0x"):
            entries.append(token)
        elif entries and len(entries) == 1:
            pass
    # 逐对解析：offset file
    parts = []
    i = 0
    while i < len(tokens):
        t = tokens[i]
        if t.startswith("0x") and i + 1 < len(tokens):
            parts.append((int(t, 16), tokens[i + 1]))
            i += 2
        else:
            i += 1
    return size, parts


def parse_partitions(raw):
    parts = []
    for off in range(0, len(raw), PART_ENTRY):
        entry = raw[off:off + PART_ENTRY]
        if len(entry) < PART_ENTRY or entry[:2] != PART_MAGIC:
            break
        ptype, subtype, offset, size = struct.unpack("<BBII", entry[2:12])
        label = entry[12:28].split(b"\0")[0].decode("ascii", "replace")
        parts.append({"type": ptype, "subtype": subtype, "offset": offset,
                      "size": size, "label": label})
    return parts


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("build_dir")
    ap.add_argument("-o", "--out", default=None)
    ap.add_argument("--flash-size", type=lambda s: int(s, 0), default=None)
    args = ap.parse_args()

    build = os.path.abspath(args.build_dir)
    flash_args = os.path.join(build, "flash_args")
    if not os.path.isfile(flash_args):
        print("ERROR: flash_args missing", file=sys.stderr)
        return 1

    size, parts = read_flash_args(flash_args)
    if args.flash_size:
        size = args.flash_size

    # 分区表：用来确认每个偏移都落在某个分区里，且没有越界。
    table_path = None
    for off, name in parts:
        if name.endswith("partition-table.bin"):
            table_path = os.path.join(build, name)
            table_off = off
            break
    if not table_path or not os.path.isfile(table_path):
        print("ERROR: partition table not found in flash_args", file=sys.stderr)
        return 1
    partitions = parse_partitions(open(table_path, "rb").read())
    if not partitions:
        print("ERROR: empty partition table", file=sys.stderr)
        return 1
    for p in partitions:
        if p["offset"] + p["size"] > size:
            print(f"ERROR: partition {p['label']} exceeds flash size", file=sys.stderr)
            return 1

    image = bytearray(b"\xff") * size
    manifest = {"flash_size": size, "parts": {}}
    for off, name in parts:
        if off >= size:
            print(f"ERROR: {name} at 0x{off:x} outside flash", file=sys.stderr)
            return 1
        path = os.path.join(build, name)
        if not os.path.isfile(path):
            print(f"ERROR: missing artifact {name}", file=sys.stderr)
            return 1
        data = open(path, "rb").read()
        if off + len(data) > size:
            print(f"ERROR: {name} overflows flash", file=sys.stderr)
            return 1
        image[off:off + len(data)] = data
        host = None
        for p in partitions:
            if p["offset"] <= off and off + len(data) <= p["offset"] + p["size"]:
                host = p["label"]
                break
        if host is None:
            # bootloader / 分区表在第一个分区之前，允许存在但不能越过它。
            first = min(p["offset"] for p in partitions)
            if off + len(data) > first:
                print(f"ERROR: {name} at 0x{off:x} does not fit any partition",
                      file=sys.stderr)
                return 1
            host = "boot"
        manifest["parts"][name] = {"offset": off, "bytes": len(data),
                                   "sha256": sha256(data), "partition": host}
        print(f"Placed {name}: {len(data)} bytes at 0x{off:x} ({host})")

    # appdescriptor 魔数：合并镜像里 0x10000 处必须是 ESP 应用镜像。
    app_offsets = [off for off, name in parts if name.endswith(".bin") and
                   any(p["label"] == "factory" and p["offset"] == off for p in partitions)]
    for off in app_offsets:
        if image[off] != 0xE9:
            print(f"ERROR: no ESP application image at 0x{off:x}", file=sys.stderr)
            return 1

    out = args.out or os.path.join(build, "FoloToy-AI-Passport-full.bin")
    open(out, "wb").write(image)
    manifest["image"] = {"path": os.path.basename(out), "bytes": len(image),
                         "sha256": sha256(image)}
    manifest["partitions"] = partitions
    json_path = out + ".json"
    json.dump(manifest, open(json_path, "w"), indent=1)
    print(f"Full image: {out} ({len(image)} bytes, sha256 {manifest['image']['sha256']})")
    print(f"Manifest: {json_path}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
