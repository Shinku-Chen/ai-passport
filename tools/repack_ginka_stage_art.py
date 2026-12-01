#!/usr/bin/env python3
"""Replace stage-only files with their exact BGRA planes in a GINKAPK1 pack."""
import argparse
import struct
import zlib
from pathlib import Path


def u32(data, offset):
    return struct.unpack_from("<I", data, offset)[0]


def u64(data, offset):
    return struct.unpack_from("<Q", data, offset)[0]


def repack(pack, art):
    count = u32(pack, 52)
    if (pack[:8] != b"GINKAPK1" or len(pack) != u32(pack, 192) or
            art[:8] != b"GINKARG2" or art[8:16] != pack[16:24] or
            u32(art, 16) != count or u32(art, 20) != u32(pack, 200) or
            len(art) < 24 + count * 8):
        raise ValueError("mismatched GINKA pack and stage art")
    asset_base = u64(pack, 144)
    file_base = u64(pack, 152)
    backdrop_assets = {
        struct.unpack_from("<H", pack, u64(pack, 104) + i * 24 + 14)[0] - 1
        for i in range(u32(pack, 28))
    }
    backdrop_assets.update(u32(pack, u64(pack, 168) + i * 24) - 1 for i in range(u32(pack, 60)))
    backdrop_assets.update(i for i in range(u32(pack, 48)) if pack[asset_base + i * 40 + 36] == 2)
    protected = {u32(pack, asset_base + i * 40 + 8) for i in backdrop_assets if i >= 0}
    stage = set()
    for i in range(u32(pack, 32)):
        asset = asset_base + (u32(pack, u64(pack, 112) + i * 12) - 1) * 40
        stage.add(u32(pack, asset + 8))
        face_plus = u32(pack, asset + 16)
        if face_plus:
            stage.add(face_plus - 1)
    if protected & stage:
        raise ValueError("stage-only replacement would change a background, gallery or UI file")

    data = bytearray(pack[:u64(pack, 184)])
    for i in range(count):
        record = file_base + i * 32
        offset, size, crc, w, h, fmt, flags = struct.unpack_from("<QIIHHBB", pack, record)
        raw = pack[offset:offset + size]
        if len(raw) != size or zlib.crc32(raw) != crc:
            raise ValueError(f"invalid original file {i}")
        art_offset, art_w, art_h = struct.unpack_from("<IHH", art, 24 + i * 8)
        if i in stage:
            if art_offset < 24 + count * 8 or art_offset % 4 or not art_w or not art_h:
                raise ValueError(f"invalid stage plane {i}")
            raw = art[art_offset:art_offset + art_w * art_h * 4]
            if len(raw) != art_w * art_h * 4:
                raise ValueError(f"truncated stage plane {i}")
            w, h, fmt, flags = art_w, art_h, 3, 1  # BGRA8888 with alpha
        elif art_offset:
            raise ValueError(f"unexpected stage plane {i}")
        data.extend(bytes((-len(data)) % 4))
        struct.pack_into("<QIIHHBB", data, record, len(data), len(raw), zlib.crc32(raw), w, h, fmt, flags)
        data.extend(raw)
    struct.pack_into("<I", data, 192, len(data))
    struct.pack_into("<I", data, 200, 0)
    struct.pack_into("<I", data, 200, zlib.crc32(data))
    print(f"{len(stage)} stage-only planes, {len(protected)} protected files, {len(pack)} -> {len(data)} bytes")
    return data


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("pack", type=Path)
    parser.add_argument("stage_art", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    args.output.write_bytes(repack(args.pack.read_bytes(), args.stage_art.read_bytes()))
