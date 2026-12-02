#!/usr/bin/env python3
"""Audio table gate for the checked-in Re:LieF packs (no device, no decoder).

Checks both the development IMA pack and the source-Opus pack: record kind,
sample format, duration, bounds, CRC32 over the stored bytes, track names and,
for Opus, byte identity with the pinned upstream files.
"""
from __future__ import annotations
import hashlib
import struct
import sys
import zlib
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
NONE = 0xffffffff

PACKS = {
    "near": {
        "tracks": [
            {"name": "title", "kind": 1, "size": 1443420, "duration": 174953,
             "rate": 16000, "channels": 1},
            {"name": "opening", "kind": 1, "size": 929940, "duration": 112710,
             "rate": 16000, "channels": 1},
        ],
    },
    "near-opus": {
        "tracks": [
            {"name": "title", "kind": 2, "size": 997150, "duration": 174953,
             "rate": 48000, "channels": 2,
             "sha256": "02a9f7bc86010f976dfca490391a88986ca7eb3ec137741c0ed8b2ad0138ab57"},
            {"name": "opening", "kind": 2, "size": 504987, "duration": 112710,
             "rate": 48000, "channels": 2,
             "sha256": "ecc503b060e40fac4c25c77299a97438f7f294f7aac38278dd43f2df65ec01f3"},
        ],
    },
}


def u32(b, o):
    return struct.unpack_from("<I", b, o)[0]


def string_at(script, pool, size, off):
    assert off < size, "string offset out of range"
    end = script.find(b"\x00", pool + off, pool + size)
    assert end >= 0, "unterminated string"
    return script[pool + off:end].decode("utf-8")


def main():
    for pack_name, expect in PACKS.items():
        pack = ROOT / "assets/relief" / pack_name
        script = (pack / "relief_script.bin").read_bytes()
        images = (pack / "relief_images.bin").read_bytes()
        assert images[:8] == b"RELIM3\x00\x00"
        assert u32(images, 8) == 3 and u32(images, 12) == len(images)
        count, table = u32(images, 36), u32(images, 40)
        assert count == len(expect["tracks"]), (pack_name, count)
        strings, string_size = u32(script, 132), u32(script, 136)
        total = 0
        for i, want in enumerate(expect["tracks"]):
            off = table + i * 32
            kind, name_str, data_off, size, duration, rate, channels, crc = \
                struct.unpack_from("<8I", images, off)
            name = string_at(script, strings, string_size, name_str)
            assert name == want["name"], (pack_name, name)
            assert kind == want["kind"], (pack_name, name, kind)
            assert size == want["size"], (pack_name, name, size)
            assert duration == want["duration"], (pack_name, name, duration)
            assert rate == want["rate"] and channels == want["channels"], (pack_name, name)
            assert data_off >= 128 and data_off + size <= len(images), (pack_name, name)
            data = images[data_off:data_off + size]
            assert (zlib.crc32(data) & NONE) == crc, (pack_name, name, "crc")
            if kind == 2:
                assert data[:4] == b"OggS", (pack_name, name, "ogg magic")
                assert hashlib.sha256(data).hexdigest() == want["sha256"], (pack_name, name)
            else:
                assert len(data) % 132 == 0, (pack_name, name, "IMA block size")
            total += size
        print("PASS relief audio pack %s: %d tracks, %d bytes" %
              (pack_name, count, total))
    return 0


if __name__ == "__main__":
    sys.exit(main())

