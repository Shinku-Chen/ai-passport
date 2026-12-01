#!/usr/bin/env python3
"""Convert the packed stage PNGs to lossless LVGL BGRA pixels for flash mapping."""
import argparse
import hashlib
import io
import json
import struct
import zlib
from pathlib import Path

from PIL import Image

PACK_MAGIC = b"GINKAPK1"
ART_MAGIC = b"GINKARG2"
SPRITE_RECORD = struct.Struct("<IhhBBH")
HEADER = struct.Struct("<8sQII")
PLANE = struct.Struct("<IHH")
# This frozen pack converted these transparent body images to opaque JPEG.
# Recover their alpha and aspect ratio from the pinned upstream PNGs.
ORIGINALS = {
    "b90edf96630ba4bb": ("08/10.png", "f290a2d83fac400d160dfcb0dca3ff13609a45e62b52e36c38304e3196830570"),
    "612c728f435b3baf": ("08/30.png", "a4cfe7f73c32e3c8238932aa1cc53b556631326020fd0ade7f998343eb30c14c"),
    "14602eba8957c7cd": ("08/31.png", "eb1bde408d5bdd4cbe6c909a484dd44345398c303b34be2b385fda638fd65737"),
}


def hash_id(text: str) -> int:
    value = 1469598103934665603
    for byte in text.encode("ascii"):
        value = ((value ^ byte) * 1099511628211) & ((1 << 64) - 1)
    return value


def build(pack: bytes, upstream: Path, manifest: dict | None = None) -> bytes:
    if pack[:8] != PACK_MAGIC or struct.unpack_from("<H", pack, 8)[0] != 1:
        raise ValueError("expected a version 1 GINKA content pack")

    view_w, view_h = struct.unpack_from("<II", pack, 216)
    records = {}
    if manifest is not None:
        if hashlib.sha256(pack).hexdigest() != manifest["pack"]["sha256"]:
            raise ValueError("source manifest does not match the pack")
        records = {item["pack_offset"]: item for item in manifest["files"]}
    pack_id, = struct.unpack_from("<Q", pack, 16)
    sprite_count, = struct.unpack_from("<I", pack, 32)
    asset_count, file_count = struct.unpack_from("<II", pack, 48)
    sprite_base, = struct.unpack_from("<Q", pack, 112)
    asset_base, file_base = struct.unpack_from("<QQ", pack, 144)
    file_ids = set()
    sources = {}
    originals = {hash_id(key): value for key, value in ORIGINALS.items()}
    for i in range(sprite_count):
        asset_plus, *_ = SPRITE_RECORD.unpack_from(pack, sprite_base + i * SPRITE_RECORD.size)
        if not 1 <= asset_plus <= asset_count:
            raise ValueError("sprite asset outside the pack")
        offset = asset_base + (asset_plus - 1) * 40
        asset_id, body = struct.unpack_from("<QI", pack, offset)
        face_plus = struct.unpack_from("<I", pack, offset + 16)[0]
        file_ids.add(body)
        if asset_id in originals:
            sources[body] = originals[asset_id]
        if face_plus:
            file_ids.add(face_plus - 1)

    pack_crc = struct.unpack_from("<I", pack, 200)[0]
    result = bytearray(HEADER.pack(ART_MAGIC, pack_id, file_count, pack_crc))
    result.extend(bytes(PLANE.size * file_count))
    restored = 0
    for index in sorted(file_ids):
        if index >= file_count:
            raise ValueError("sprite file outside the pack")
        offset, size, crc, width, height, kind = struct.unpack_from("<QIIHHB", pack, file_base + index * 32)
        payload = pack[offset:offset + size]
        if len(payload) != size or zlib.crc32(payload) != crc:
            raise ValueError(f"invalid stage raster {index}")
        if kind == 0:
            if manifest is not None:
                record = records[offset]
                relative = record["source"].replace(chr(92), "/")
                expected_sha = record["source_sha256"]
                source = (upstream / relative).resolve()
                if not source.is_relative_to(upstream.resolve()) or source.suffix.lower() != ".png":
                    raise ValueError(f"stage file {index} needs a pinned source PNG")
            else:
                if index not in sources:
                    raise ValueError(f"stage file {index} needs its original PNG")
                relative, expected_sha = sources[index]
                source = upstream / "src/common/images" / relative
            payload = source.read_bytes()
            if hashlib.sha256(payload).hexdigest() != expected_sha:
                raise ValueError(f"upstream sprite checksum mismatch: {relative}")
            restored += 1
        elif kind != 1:
            raise ValueError(f"unsupported stage raster {index}")
        with Image.open(io.BytesIO(payload)) as image:
            if image.format != "PNG" or (kind == 1 and image.size != (width, height)):
                raise ValueError(f"sprite PNG {index} does not match its descriptor")
            rgba = image.convert("RGBA")
            if kind == 0:
                # Preserve the original sprite dimensions and apply the pack's existing scene scale.
                rgba = rgba.resize((round(rgba.width * view_w / 432), round(rgba.height * view_h / 243)),
                                   Image.Resampling.LANCZOS)
                print(f"restored transparent {relative}: {image.size} -> {rgba.size}")
            bgra = rgba.tobytes("raw", "BGRA")
            if Image.frombytes("RGBA", rgba.size, bgra, "raw", "BGRA").tobytes() != rgba.tobytes():
                raise ValueError(f"sprite {index} pixel round-trip failed")
        PLANE.pack_into(result, HEADER.size + index * PLANE.size, len(result), *rgba.size)
        result.extend(bgra)
    print(f"{len(file_ids)} BGRA planes, {restored} restored from original PNG, {len(result)} bytes")
    return result


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("pack", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--upstream", required=True, type=Path)
    parser.add_argument("--manifest", type=Path, help="pinned source map for a full-content input pack")
    args = parser.parse_args()
    manifest = json.loads(args.manifest.read_text(encoding="utf-8")) if args.manifest else None
    args.output.write_bytes(build(args.pack.read_bytes(), args.upstream, manifest))


if __name__ == "__main__":
    main()
