#!/usr/bin/env python3
"""Encode frozen WebGAL media into bounded strip containers (host build tool)."""
from __future__ import annotations

import hashlib
import io
import json
import struct
import subprocess
from pathlib import Path

import numpy as np
from PIL import Image

STRIP_H = 20
BG_W, BG_H = 320, 180
FIG_W, FIG_H = 120, 180
THUMB_W, THUMB_H = 64, 36
BG_SRC_CROP_Y = 80
BG_SRC_CROP_H = 864


def rgb565(rgb: np.ndarray) -> np.ndarray:
    r = (rgb[..., 0].astype(np.uint16) >> 3) & 0x1F
    g = (rgb[..., 1].astype(np.uint16) >> 2) & 0x3F
    b = (rgb[..., 2].astype(np.uint16) >> 3) & 0x1F
    return (r << 11) | (g << 5) | b


def background_target(img: Image.Image) -> Image.Image:
    if img.size == (2560, 1440):
        return img.convert("RGB").resize((BG_W, BG_H), Image.LANCZOS)
    if img.size != (1536, 1024):
        raise ValueError(f"unexpected background size {img.size}")
    return (img.convert("RGB")
            .crop((0, BG_SRC_CROP_Y, 1536, BG_SRC_CROP_Y + BG_SRC_CROP_H))
            .resize((BG_W, BG_H), Image.LANCZOS))


def _jpeg_strip(strip: Image.Image, quality: int) -> bytes:
    buf = io.BytesIO()
    strip.save(buf, "JPEG", quality=quality, subsampling=2, optimize=True)
    return buf.getvalue()


def encode_background(path: Path, quality: int = 85) -> dict:
    img = Image.open(path)
    target = background_target(img)
    strips = []
    for y in range(0, BG_H, STRIP_H):
        rows = min(STRIP_H, BG_H - y)
        part = target.crop((0, y, BG_W, y + rows))
        strips.append({"rows": rows, "jpeg": _jpeg_strip(part, quality)})
    thumb = target.resize((THUMB_W, THUMB_H), Image.LANCZOS)
    return {
        "kind": "background",
        "stored_w": BG_W, "stored_h": BG_H,
        "src_w": img.width, "src_h": img.height,
        "scale": BG_W / img.width,
        "crop": [0, BG_SRC_CROP_Y, 1536, BG_SRC_CROP_H]
                 if img.size == (1536, 1024) else [0, 0, 2560, 1440],
        "strips": strips,
        "thumb565": rgb565(np.asarray(thumb)).astype("<u2").tobytes(),
        "reference": np.asarray(target).copy(),
    }


def _dilate_colour(rgb: np.ndarray, alpha: np.ndarray, passes: int = 3) -> np.ndarray:
    out = rgb.astype(np.float32).copy()
    known = alpha > 0
    for _ in range(passes):
        acc = np.zeros_like(out)
        cnt = np.zeros(alpha.shape, np.float32)
        for dy, dx in ((1, 0), (-1, 0), (0, 1), (0, -1)):
            shifted = np.roll(out, (dy, dx), axis=(0, 1))
            kmask = np.roll(known, (dy, dx), axis=(0, 1))
            acc += shifted * kmask[..., None]
            cnt += kmask
        grow = (~known) & (cnt > 0)
        out[grow] = acc[grow] / cnt[grow][:, None]
        known = known | grow
    return np.clip(out + 0.5, 0, 255).astype(np.uint8)


def encode_figure(path: Path, quality: int = 85) -> dict:
    img = Image.open(path).convert("RGBA")
    src_w, src_h = img.size
    scaled = img.resize((FIG_W, FIG_H), Image.LANCZOS)
    arr = np.asarray(scaled)
    alpha = arr[..., 3].copy()
    rgb = _dilate_colour(arr[..., :3], alpha)
    strips = []
    for y in range(0, FIG_H, STRIP_H):
        rows = min(STRIP_H, FIG_H - y)
        a4 = (alpha[y:y + rows].astype(np.uint16) + 8) // 17
        rle = bytearray()
        for row in a4:
            prev = int(row[0]); run = 1
            for v in row[1:]:
                v = int(v)
                if v == prev and run < 255:
                    run += 1
                else:
                    rle += bytes((run, prev))
                    prev = v; run = 1
            rle += bytes((run, prev))
        part = Image.fromarray(rgb[y:y + rows], "RGB")
        strips.append({"rows": rows, "jpeg": _jpeg_strip(part, quality),
                       "alpha_rle": bytes(rle), "alpha4": a4.astype(np.uint8)})
    return {
        "kind": "figure",
        "stored_w": FIG_W, "stored_h": FIG_H,
        "src_w": src_w, "src_h": src_h,
        "scale": FIG_W / src_w,
        "alpha_bbox": [int(v) for v in img.getchannel("A").getbbox()],
        "strips": strips,
        "reference": np.asarray(scaled),
    }


# ------------------------------------------------------------------ audio
def _ogg_crc(data: bytes) -> int:
    crc = 0
    for b in data:
        crc ^= b << 24
        for _ in range(8):
            crc = ((crc << 1) ^ 0x04C11DB7) & 0xFFFFFFFF if crc & 0x80000000 \
                  else (crc << 1) & 0xFFFFFFFF
    return crc


def _normalize_ogg_serial(data: bytes, serial: int = 0x59414253) -> bytes:
    """ffmpeg randomizes the Ogg stream serial; pin it so packs are reproducible."""
    out = bytearray(data)
    pos = 0
    while pos + 27 <= len(out):
        if out[pos:pos + 4] != b"OggS":
            raise ValueError("not Ogg")
        nseg = out[pos + 26]
        seg = out[pos + 27:pos + 27 + nseg]
        body = sum(seg)
        struct.pack_into("<I", out, pos + 14, serial)
        out[pos + 22:pos + 26] = bytes(4)
        struct.pack_into("<I", out, pos + 22,
                         _ogg_crc(bytes(out[pos:pos + 27 + nseg + body])))
        pos += 27 + nseg + body
    if pos != len(out):
        raise ValueError("trailing Ogg bytes")
    return bytes(out)


def _ogg_last_granule(data: bytes) -> tuple[int, int]:
    pos = 0
    granule = 0
    pre_skip = 0
    packet_index = 0
    while pos + 27 <= len(data):
        if data[pos:pos + 4] != b"OggS":
            raise ValueError("not an Ogg stream")
        nseg = data[pos + 26]
        seg = data[pos + 27:pos + 27 + nseg]
        body = sum(seg)
        granule = struct.unpack_from("<q", data, pos + 6)[0]
        p = pos + 27 + nseg
        off = 0
        cur = bytearray()
        for n in seg:
            cur += data[p + off:p + off + n]
            off += n
            if n < 255:
                if packet_index == 0 and cur[:8] == b"OpusHead" and len(cur) >= 12:
                    pre_skip = struct.unpack_from("<H", cur, 10)[0]
                packet_index += 1
                cur = bytearray()
        pos = p + body
    if granule < 0:
        raise ValueError("bad final granule")
    return granule, pre_skip


def encode_audio(path: Path, out: Path, bitrate: int, rate: int, ffmpeg: str,
                 loop: bool) -> dict:
    out.parent.mkdir(parents=True, exist_ok=True)
    subprocess.run([ffmpeg, "-y", "-hide_banner", "-loglevel", "error",
                    "-i", str(path), "-ac", "1", "-ar", str(rate),
                    "-c:a", "libopus", "-b:a", str(bitrate), "-vbr", "off",
                    "-application", "audio", "-frame_duration", "20", str(out)],
                   check=True)
    data = _normalize_ogg_serial(out.read_bytes())
    out.write_bytes(data)
    granule, pre_skip = _ogg_last_granule(data)
    total48 = granule - pre_skip
    return {
        "ogg": data, "rate": rate, "pre_skip": pre_skip,
        "total_48k": total48, "total_samples": total48 * rate // 48000,
        "loop": loop, "bitrate": bitrate, "bytes": len(data),
        "sha256": hashlib.sha256(data).hexdigest(),
    }


def psnr(a: np.ndarray, b: np.ndarray) -> float:
    mse = np.mean((a.astype(np.float32) - b.astype(np.float32)) ** 2)
    if mse <= 1e-9:
        return 99.0
    return float(10 * np.log10(255.0 * 255.0 / mse))


def verify_background(enc: dict) -> dict:
    dec = []
    for strip in enc["strips"]:
        im = Image.open(io.BytesIO(strip["jpeg"])).convert("RGB")
        dec.append(np.asarray(im)[:strip["rows"]])
    got = np.concatenate(dec, axis=0)
    ref = enc["reference"]
    return {"psnr_db": round(psnr(got, ref), 2),
            "max_abs": int(np.max(np.abs(got.astype(np.int16) - ref.astype(np.int16))))}


def verify_figure(enc: dict) -> dict:
    ref = enc["reference"]
    got_rgb, got_a = [], []
    for strip in enc["strips"]:
        im = Image.open(io.BytesIO(strip["jpeg"])).convert("RGB")
        got_rgb.append(np.asarray(im)[:strip["rows"]])
        a4 = np.zeros((strip["rows"], FIG_W), np.uint8)
        rle = strip["alpha_rle"]
        i = 0
        for y in range(strip["rows"]):
            x = 0
            while x < FIG_W:
                n = rle[i]; v = rle[i + 1]; i += 2
                a4[y, x:x + n] = v
                x += n
        got_a.append(a4)
    rgb = np.concatenate(got_rgb, axis=0)
    a4 = np.concatenate(got_a, axis=0).astype(np.int16) * 17
    ra = ref[..., 3].astype(np.int16)
    mask = ref[..., 3] > 8
    visible = psnr(rgb[mask], ref[..., :3][mask]) if np.any(mask) else 99.0
    return {"psnr_db": round(visible, 2),
            "alpha_max_err": int(np.max(np.abs(a4 - ra))),
            "alpha_mean_err": round(float(np.mean(np.abs(a4 - ra))), 2),
            "opaque_pixels": int(np.sum(ra > 0)),
            "alpha_4bit_pixels": int(a4.size)}


def write_json(path: Path, obj) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(json.dumps(obj, ensure_ascii=False, indent=2) + "\n",
                    encoding="utf-8")
