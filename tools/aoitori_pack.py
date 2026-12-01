#!/usr/bin/env python3
"""Build the AOI TORI content pack for the AI Passport reader.

The only supported input is the pinned REDMI Watch 5 quick-app conversion
(see tools/aoitori/README.md).  The pack is a flat little-endian file read
directly from a flash partition; no JSON parsing or per-image whole-file
copy happens on the device.

Layout:
  header 32 B: magic "AOTPK001", version, header size, total size, section
               count, flags, payload CRC, reserved
  table  24 B/section: type, flags, offset, size, count, CRC, reserved
  sections (8-byte aligned), see AOI_SEC_* below.

JPEG sharing: every re-encoded image is split into the segments that are
identical for a whole quality class (APP0+DQT, SOF, SOS) and a per-image /
per-class DHT.  Only the entropy stream is stored after that.  The device
feeds the segments to TJpgDec through a bounded virtual stream; it never
rebuilds a whole JPEG in RAM.  This is not a lossy shortcut: the exact
entropy bytes and a CRC per image/OP frame are retained.
"""

from __future__ import annotations

import argparse
import hashlib
import io
import json
import os
import re
import struct
import subprocess
import sys
import zlib
from collections import OrderedDict

from PIL import Image

MAGIC = b"AOTPK001"
VERSION = 1
HEADER_SIZE = 32
SECTION_ENTRY = 24

# Section ids.  Keep in sync with main/aoitori/aoitori_format.h.
SEC_META, SEC_STRS, SEC_TEXT_INDEX, SEC_TEXT_DATA, SEC_FRAMES, SEC_CHUNKS, SEC_NODES, SEC_CHOICES, SEC_VISUAL_RUNS, SEC_VISUAL_OFFSETS, SEC_VISUAL_DATA, SEC_SPRITE_VISUALS, SEC_IMAGES, SEC_IMAGE_DATA, SEC_JPEG_PRE_TABLE, SEC_JPEG_PRE_DATA, SEC_JPEG_SOF_TABLE, SEC_JPEG_SOF_DATA, SEC_JPEG_DHT_TABLE, SEC_JPEG_DHT_DATA, SEC_JPEG_SOS_TABLE, SEC_JPEG_SOS_DATA, SEC_OP_TABLE, SEC_OP_DATA, SEC_AUDIO, SEC_AUDIO_INDEX, SEC_AUDIO_PACKETS, SEC_GALLERY_GROUPS, SEC_GALLERY_ITEMS, SEC_COUNT = range(30)

SECTION_NAMES = [
    "meta", "strs", "text_index", "text_data", "frames", "chunks", "nodes",
    "choices", "visual_runs", "visual_offsets", "visual_data", "sprite_visuals",
    "images", "image_data", "jpeg_pre_table", "jpeg_pre_data", "jpeg_sof_table",
    "jpeg_sof_data", "jpeg_dht_table", "jpeg_dht_data", "jpeg_sos_table",
    "jpeg_sos_data", "op_table", "op_data", "audio", "audio_index",
    "audio_packets", "gallery_groups", "gallery_items",
]

SCALE = 320.0 / 432.0
NONE16 = 0xFFFF
TEXT_BLOCK_MAX = 8192
IMAGE_KIND_ART = 0
IMAGE_KIND_BODY = 1
IMAGE_KIND_FACE = 2
OP_KIND = 3


def log(msg: str) -> None:
    print(msg, file=sys.stderr, flush=True)


def align8(n: int) -> int:
    return (n + 7) & ~7


def crc32(data: bytes) -> int:
    return zlib.crc32(data) & 0xFFFFFFFF


def sha256(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


# ---------------------------------------------------------------------------
# Source model


def load_js_json(path: str):
    text = open(path, encoding="utf-8").read()
    head, sep, tail = text.partition("module.exports = ")
    if not sep:
        raise SystemExit(f"{path}: not a module.exports data file")
    return json.loads(tail.rstrip().rstrip(";"))


def read_story(src: str, chunk: str):
    path = os.path.join(src, "story", chunk + ".txt")
    raw = open(path, "rb").read()
    try:
        text = raw.decode("utf-8")
    except UnicodeDecodeError as exc:
        raise SystemExit(f"{path}: not UTF-8: {exc}") from exc
    return text.splitlines()


def build_model(src: str):
    graph = load_js_json(os.path.join(src, "graph.js"))
    gallery = load_js_json(os.path.join(src, "gallery.js"))
    sprite_meta = load_js_json(os.path.join(src, "sprite-meta.js"))

    images = sorted(x[:-4] for x in os.listdir(os.path.join(src, "images"))
                    if x.lower().endswith(".jpg"))
    image_index = {name: i for i, name in enumerate(images)}
    bodies = sorted(x[:-4] for x in os.listdir(os.path.join(src, "sprites"))
                    if x.lower().endswith(".png"))
    faces = sorted(x for x in os.listdir(os.path.join(src, "faces"))
                   if x.lower().endswith(".png"))
    body_index = {name: len(images) + i for i, name in enumerate(bodies)}
    face_index = {name: len(images) + len(bodies) + i for i, name in enumerate(faces)}

    # sprite visual -> asset ids and scaled face placement
    visual_assets = {}
    for asset, entry in sprite_meta.items():
        base, face, fx, fy, fw, fh, full, mw, mh = entry
        if not base and not face:
            raise SystemExit(f"sprite {asset}: empty base and face")
        if full:
            if face not in face_index:
                raise SystemExit(f"sprite {asset}: full face missing {face}")
            body_id = NONE16
            face_id = face_index[face]
        else:
            if base not in body_index:
                raise SystemExit(f"sprite {asset}: body missing {base}")
            body_id = body_index[base]
            face_id = face_index.get(face, NONE16) if face else NONE16
        visual_assets[asset] = {
            "body": body_id,
            "face": face_id,
            "fx": int(round(fx * SCALE)),
            "fy": int(round(fy * SCALE)),
            "fw": int(round(fw * SCALE)),
            "fh": int(round(fh * SCALE)),
            "full": 1 if full else 0,
        }

    nodes = []
    chunks = []
    frames = []          # (chunk_index, block_offset, text bytes)
    visual_states = OrderedDict()
    visual_runs = []
    frame_visual = []
    pending_text = []    # per frame: (speaker, body)
    node_by_id = {}

    for node_index, node in enumerate(graph["nodes"]):
        first_chunk = len(chunks)
        first_frame = len(frames)
        node_frames = []
        for chunk in node["chunks"]:
            chunk_index = len(chunks)
            chunk_first_frame = len(frames)
            lines = read_story(src, chunk)
            bg = "black"
            sprites = {}
            for raw in lines:
                if not raw:
                    continue
                if raw[0] == "@":
                    parts = raw.split("\t")
                    cmd = parts[0]
                    if cmd == "@bg":
                        if len(parts) < 2 or parts[1] not in image_index:
                            raise SystemExit(f"{chunk}: bad @bg {raw!r}")
                        bg = parts[1]
                    elif cmd == "@sp0":
                        sprites = {}
                    elif cmd == "@sp-":
                        if len(parts) >= 2:
                            sprites.pop(parts[1], None)
                    elif cmd == "@sp" and len(parts) >= 8:
                        cid = parts[1]
                        asset = parts[3]
                        if asset not in visual_assets:
                            raise SystemExit(f"{chunk}: unknown sprite visual {asset}")
                        sprites[cid] = (
                            asset,
                            int(parts[4]),
                            int(parts[5]),
                            int(parts[6]),
                            int(parts[7]),
                        )
                    else:
                        raise SystemExit(f"{chunk}: unsupported command {raw!r}")
                    continue
                if "\t" in raw:
                    speaker, body = raw.split("\t", 1)
                else:
                    speaker, body = "", raw
                if not body:
                    raise SystemExit(f"{chunk}: empty dialogue body at frame {len(frames)}")
                key = (bg, tuple(
                    (cid,) + values for cid, values in
                    sorted(sprites.items(), key=lambda kv: int(kv[0]))
                ))
                visual = visual_states.get(key)
                if visual is None:
                    visual = len(visual_states)
                    visual_states[key] = visual
                if not visual_runs or visual_runs[-1][1] != visual:
                    visual_runs.append((len(frames), visual))
                frames.append([chunk_index, 0, None])
                frame_visual.append(visual)
                pending_text.append((speaker, body))
                node_frames.append(len(frames) - 1)
            chunks.append({
                "node": node_index,
                "first_frame": chunk_first_frame,
                "frame_count": len(frames) - chunk_first_frame,
                "chunks": chunk,
            })
        node_by_id[node["id"]] = node_index
        nodes.append({
            "id": node["id"],
            "title": node.get("title") or node["id"],
            "route": node.get("route") or "common",
            "route_label": node.get("routeLabel") or "共通篇",
            "first_chunk": first_chunk,
            "chunk_count": len(chunks) - first_chunk,
            "first_frame": first_frame,
            "frame_count": len(frames) - first_frame,
            "next": node.get("next"),
            "choices": node.get("choices") or [],
            "unlocks": node.get("unlocks") or [],
            "ending_img": {
                "sn299": "unlock02", "sn399": "unlock03",
                "sn499": "unlock04", "sn605": "unlock05",
            }.get(node["id"]),
        })

    if len(frames) != graph["totalLines"]:
        raise SystemExit(f"frame count {len(frames)} != declared {graph['totalLines']}")

    # Resolve next / choice targets after all nodes exist.
    for node, src_node in zip(nodes, graph["nodes"]):
        node["next_node"] = node_by_id.get(node["next"], NONE16) if node["next"] else NONE16
        if node["next"] and node["next"] not in node_by_id:
            raise SystemExit(f"node {node['id']}: missing next {node['next']}")
        for choice in node["choices"]:
            if choice["next"] not in node_by_id:
                raise SystemExit(f"node {node['id']}: missing choice target {choice['next']}")
        for unlock in node["unlocks"]:
            if unlock not in ("title02", "clear_risa", "clear_sayo",
                              "clear_mari", "clear_true"):
                raise SystemExit(f"node {node['id']}: unknown unlock {unlock}")
        del src_node

    # gallery: keep source order, resolve every item
    gallery_groups = []
    gallery_items = []
    for group in gallery:
        first = len(gallery_items)
        for name in group["items"]:
            if name not in image_index:
                raise SystemExit(f"gallery {group['base']}: missing {name}")
            gallery_items.append(image_index[name])
        gallery_groups.append({
            "hero": group["hero"],
            "base": image_index[group["base"]],
            "first": first,
            "count": len(group["items"]),
        })

    return {
        "graph": graph,
        "gallery": gallery_groups,
        "gallery_items": gallery_items,
        "images": images,
        "image_index": image_index,
        "bodies": bodies,
        "faces": faces,
        "body_index": body_index,
        "face_index": face_index,
        "visual_assets": visual_assets,
        "nodes": nodes,
        "chunks": chunks,
        "frames": frames,
        "pending_text": pending_text,
        "visual_states": visual_states,
        "visual_runs": visual_runs,
        "frame_visual": frame_visual,
    }


# ---------------------------------------------------------------------------
# JPEG split / share


def jpeg_segments(data: bytes):
    if data[:2] != b"\xff\xd8":
        raise ValueError("not a JPEG (no SOI)")
    i = 2
    out = []
    while i < len(data):
        if data[i] != 0xFF:
            raise ValueError(f"bad marker at {i}")
        while data[i] == 0xFF:
            i += 1
        marker = data[i]
        i += 1
        if marker == 0xD9:
            out.append((marker, b""))
            break
        if marker == 0xD8 or 0xD0 <= marker <= 0xD7:
            out.append((marker, b""))
            continue
        if i + 2 > len(data):
            raise ValueError("truncated marker length")
        length = int.from_bytes(data[i:i + 2], "big")
        payload = data[i + 2:i + length]
        out.append((marker, payload))
        i += length
        if marker == 0xDA:
            start = i
            while i + 1 < len(data):
                if data[i] == 0xFF and data[i + 1] == 0xD9:
                    break
                i += 1
            out.append(("entropy", data[start:i]))
            if i + 1 < len(data):
                out.append((0xD9, b""))
                i += 2
            break
    return out


def split_jpeg(data: bytes):
    pre = bytearray()
    sof = bytearray()
    dht = bytearray()
    sos = bytearray()
    entropy = bytearray()
    for marker, payload in jpeg_segments(data):
        if marker == "entropy":
            entropy += payload
            continue
        if marker == 0xD9:
            continue
        raw = b"\xff" + bytes([marker])
        if marker not in (0xD8,) and not 0xD0 <= marker <= 0xD7:
            raw += (len(payload) + 2).to_bytes(2, "big")
        raw += payload
        if marker == 0xC4:
            dht += raw
        elif marker in (0xC0, 0xC1, 0xC2) and not sof:
            sof += raw
        elif marker == 0xDA:
            sos += raw
        else:
            pre += raw
    if not pre or not sof or not dht or not sos:
        raise ValueError("JPEG missing a required segment")
    return bytes(pre), bytes(sof), bytes(dht), bytes(sos), bytes(entropy)


class Pools:
    def __init__(self):
        self.pre = OrderedDict()
        self.sof = OrderedDict()
        self.dht = OrderedDict()
        self.sos = OrderedDict()

    @staticmethod
    def _add(pool: OrderedDict, data: bytes) -> int:
        if data not in pool:
            pool[data] = len(pool)
        return pool[data]


def encode_jpeg(image: Image.Image, quality: int) -> bytes:
    buf = io.BytesIO()
    image.save(buf, "JPEG", quality=quality, optimize=True,
               progressive=False, subsampling=2)
    return buf.getvalue()


def fit_contain(image: Image.Image, width: int, height: int) -> Image.Image:
    image = image.convert("RGB")
    ratio = min(width / image.width, height / image.height)
    nw = max(1, round(image.width * ratio))
    nh = max(1, round(image.height * ratio))
    scaled = image.resize((nw, nh), Image.LANCZOS)
    out = Image.new("RGB", (width, height), (0, 0, 0))
    out.paste(scaled, ((width - nw) // 2, (height - nh) // 2))
    return out


def quantize_alpha4(alpha: Image.Image) -> bytes:
    """4-bit alpha, independent of colour. 0/255 stay exact, max error 8."""
    w, h = alpha.size
    px = alpha.load()
    out = bytearray((w * h + 1) // 2)
    i = 0
    for y in range(h):
        for x in range(w):
            value = px[x, y]
            q = (value + 8) // 17
            if q > 15:
                q = 15
            if i & 1:
                out[i >> 1] |= q
            else:
                out[i >> 1] |= q << 4
            i += 1
    return bytes(out)


def image_record(entropy: bytes, alpha: bytes, w: int, h: int,
                 pre_id: int, sof_id: int, dht_id: int, kind: int):
    return {
        "entropy": entropy,
        "alpha": alpha,
        "alpha_raw": 0,
        "w": w,
        "h": h,
        "pre": pre_id,
        "sof": sof_id,
        "dht": dht_id,
        "kind": kind,
        "entropy_crc": crc32(entropy),
        "alpha_crc": crc32(alpha),
    }


def add_encoded_image(pools: Pools, records: list, jpeg: bytes, alpha: bytes,
                      kind: int):
    pre, sof, dht, sos, entropy = split_jpeg(jpeg)
    rec = image_record(entropy, alpha, 0, 0,
                       pools._add(pools.pre, pre),
                       pools._add(pools.sof, sof),
                       pools._add(pools.dht, dht),
                       kind)
    pools._add(pools.sos, sos)
    records.append(rec)
    return rec


# ---------------------------------------------------------------------------
# Ogg / Opus


def read_ogg(path: str):
    data = open(path, "rb").read()
    i = 0
    have = bytearray()
    packets = []
    pre_skip = 0
    channels = 0
    last_granule = 0
    while i + 27 <= len(data):
        if data[i:i + 4] != b"OggS":
            raise SystemExit(f"{path}: not Ogg at {i}")
        granule = int.from_bytes(data[i + 6:i + 14], "little")
        segs = data[i + 26]
        off = i + 27
        body_len = sum(data[off:off + segs])
        if off + segs + body_len > len(data):
            raise SystemExit(f"{path}: truncated page")
        if granule not in (0, 0xFFFFFFFFFFFFFFFF):
            last_granule = granule
        pay = off + segs
        pos = 0
        for s in range(segs):
            seg_len = data[off + s]
            have += data[pay + pos:pay + pos + seg_len]
            pos += seg_len
            if seg_len < 255:
                if have[:8] == b"OpusHead":
                    channels = have[9] or 1
                    pre_skip = int.from_bytes(have[10:12], "little")
                elif have[:8] == b"OpusTags":
                    pass
                else:
                    packets.append(bytes(have))
                have = bytearray()
        i = pay + body_len
    if have:
        raise SystemExit(f"{path}: dangling Ogg packet")
    samples = last_granule - pre_skip
    if samples <= 0 or channels != 1:
        raise SystemExit(f"{path}: bad Opus metadata pre_skip={pre_skip} "
                         f"granule={last_granule} channels={channels}")
    return {
        "packets": packets,
        "pre_skip": pre_skip,
        "samples": samples,
        "channels": channels,
        "rate": 48000,
        "sha": sha256(data),
        "bytes": len(data),
    }


def maybe_encode_audio(src: str, out_dir: str, bitrate: int, ffmpeg: str | None):
    """Return three Ogg Opus paths, re-encoding only when asked."""
    names = [("title", "title-bgm", "title.opus"),
             ("title-true", "title-true-bgm", "title-true.opus"),
             ("opening", "opening-bgm", "opening.opus")]
    if not ffmpeg:
        return {key: os.path.join(out_dir, name) for key, _src, name in names}
    os.makedirs(out_dir, exist_ok=True)
    result = {}
    for key, src_name, name in names:
        out = os.path.join(out_dir, name)
        cmd = [ffmpeg, "-v", "error", "-y", "-i", os.path.join(src, src_name + ".opus"),
               "-c:a", "libopus", "-b:a", f"{bitrate}k", "-ac", "1", "-ar", "48000",
               "-frame_duration", "60", out]
        subprocess.run(cmd, check=True)
        result[key] = out
    return result


# ---------------------------------------------------------------------------
# Pack builder


class Builder:
    def __init__(self):
        self.sections = {name: bytearray() for name in SECTION_NAMES}
        self.counts = {name: 0 for name in SECTION_NAMES}

    def add(self, name: str, data: bytes, count: int = 0):
        self.sections[name] += data
        if count:
            self.counts[name] += count


def build_pack(args) -> dict:
    src = args.source
    model = build_model(src)
    graph = model["graph"]

    pools = Pools()
    image_records = []

    # ---- art -------------------------------------------------------------
    images_dir = os.path.join(src, "images")
    art_w, art_h = args.art_width, args.art_height
    max_art_jpeg = 0
    max_art_entropy = 0
    for name in model["images"]:
        im = Image.open(os.path.join(images_dir, name + ".jpg"))
        if name in ("title01", "title02", "title03"):
            tw, th = args.title_width, args.title_height
            out = fit_contain(im, tw, th)
            jpeg = encode_jpeg(out, args.title_quality)
            rec_w, rec_h = tw, th
        else:
            out = fit_contain(im, art_w, art_h)
            jpeg = encode_jpeg(out, args.art_quality)
            rec_w, rec_h = art_w, art_h
        max_art_jpeg = max(max_art_jpeg, len(jpeg))
        pre, sof, dht, sos, entropy = split_jpeg(jpeg)
        max_art_entropy = max(max_art_entropy, len(entropy))
        rec = image_record(entropy, b"", rec_w, rec_h,
                           pools._add(pools.pre, pre),
                           pools._add(pools.sof, sof),
                           pools._add(pools.dht, dht),
                           IMAGE_KIND_ART)
        image_records.append(rec)

    # ---- bodies ----------------------------------------------------------
    body_w_h = {}
    max_body_jpeg = 0
    max_body_entropy = 0
    max_body_pixels = 0
    max_alpha = 0
    max_alpha_z = 0
    for name in model["bodies"]:
        im = Image.open(os.path.join(src, "sprites", name + ".png"))
        w = max(1, round(im.width * SCALE))
        h = max(1, round(im.height * SCALE))
        rgb = im.convert("RGB").resize((w, h), Image.LANCZOS)
        alpha = im.convert("RGBA").getchannel("A").resize((w, h), Image.LANCZOS)
        a4 = quantize_alpha4(alpha)
        comp = zlib.compressobj(level=9, wbits=-15)
        a4z = comp.compress(a4) + comp.flush()
        jpeg = encode_jpeg(rgb, args.sprite_quality)
        max_body_jpeg = max(max_body_jpeg, len(jpeg))
        pre, sof, dht, sos, entropy = split_jpeg(jpeg)
        max_body_entropy = max(max_body_entropy, len(entropy))
        max_body_pixels = max(max_body_pixels, w * h)
        max_alpha = max(max_alpha, len(a4))
        max_alpha_z = max(max_alpha_z, len(a4z))
        rec = image_record(entropy, a4z, w, h,
                           pools._add(pools.pre, pre),
                           pools._add(pools.sof, sof),
                           pools._add(pools.dht, dht),
                           IMAGE_KIND_BODY)
        rec["alpha_raw"] = len(a4)
        image_records.append(rec)
        body_w_h[name] = (w, h)

    # ---- faces -----------------------------------------------------------
    face_w_h = {}
    max_face_jpeg = 0
    max_face_entropy = 0
    max_face_pixels = 0
    for name in model["faces"]:
        im = Image.open(os.path.join(src, "faces", name))
        w = max(1, round(im.width * SCALE))
        h = max(1, round(im.height * SCALE))
        rgb = im.convert("RGB").resize((w, h), Image.LANCZOS)
        alpha = im.convert("RGBA").getchannel("A").resize((w, h), Image.LANCZOS)
        a4 = quantize_alpha4(alpha)
        comp = zlib.compressobj(level=9, wbits=-15)
        a4z = comp.compress(a4) + comp.flush()
        jpeg = encode_jpeg(rgb, args.face_quality)
        max_face_jpeg = max(max_face_jpeg, len(jpeg))
        pre, sof, dht, sos, entropy = split_jpeg(jpeg)
        max_face_entropy = max(max_face_entropy, len(entropy))
        max_face_pixels = max(max_face_pixels, w * h)
        max_alpha = max(max_alpha, len(a4))
        max_alpha_z = max(max_alpha_z, len(a4z))
        rec = image_record(entropy, a4z, w, h,
                           pools._add(pools.pre, pre),
                           pools._add(pools.sof, sof),
                           pools._add(pools.dht, dht),
                           IMAGE_KIND_FACE)
        rec["alpha_raw"] = len(a4)
        image_records.append(rec)
        face_w_h[name] = (w, h)

    # ---- OP frames -------------------------------------------------------
    op_dir = os.path.join(src, "opening")
    op_files = sorted(x for x in os.listdir(op_dir) if x.lower().endswith(".jpg"))
    op_count = int(json.load(open(os.path.join(src, "opening-meta.json")))["frameCount"])
    if len(op_files) != op_count:
        raise SystemExit(f"OP frame count {len(op_files)} != {op_count}")
    op_records = []
    max_op_jpeg = 0
    max_op_entropy = 0
    for name in op_files:
        im = Image.open(os.path.join(op_dir, name)).convert("RGB")
        out = im.resize((args.op_width, args.op_height), Image.LANCZOS)
        jpeg = encode_jpeg(out, args.op_quality)
        max_op_jpeg = max(max_op_jpeg, len(jpeg))
        pre, sof, dht, sos, entropy = split_jpeg(jpeg)
        max_op_entropy = max(max_op_entropy, len(entropy))
        op_records.append({
            "entropy": entropy,
            "entropy_crc": crc32(entropy),
            "pre": pools._add(pools.pre, pre),
            "sof": pools._add(pools.sof, sof),
            "dht": pools._add(pools.dht, dht),
        })
        pools._add(pools.sos, sos)

    # ---- strings ---------------------------------------------------------
    strings = bytearray()
    string_offsets = {}

    def intern(text: str) -> int:
        if text is None:
            return 0
        if text not in string_offsets:
            string_offsets[text] = len(strings)
            strings.extend(text.encode("utf-8"))
            strings.append(0)
        return string_offsets[text]

    # ---- visual states ---------------------------------------------------
    # Assign sprite visual ids in first-use order (model already does that via
    # visual_assets insertion from sprite-meta; use a stable order).
    sprite_names = sorted(model["visual_assets"])
    for sid, name in enumerate(sprite_names):
        model["visual_assets"][name]["__id"] = sid

    # Rebuild visual data now that ids exist, and make fixed-width instance
    # records.  We keep a parallel table instead of patching earlier bytes.
    visual_data = bytearray()
    visual_offsets = []
    for (bg, sprites) in model["visual_states"].keys():
        visual_offsets.append(len(visual_data))
        bg_id = model["image_index"][bg]
        visual_data += struct.pack("<HH", bg_id, len(sprites))
        for cid, asset, x, y, w, h in sprites:
            va = model["visual_assets"][asset]
            visual_data += struct.pack(
                "<HhhHH", va["__id"],
                int(round(x * SCALE)), int(round(y * SCALE)),
                max(1, int(round(w * SCALE))), max(1, int(round(h * SCALE))),
            )

    # ---- text blocks -----------------------------------------------------
    text_index = bytearray()
    text_data = bytearray()
    block_first_frames = []
    block_offsets = []
    block_raw = bytearray()
    raw_offsets = [0] * len(model["frames"])
    current_first = 0
    current_block_id = -1

    def flush_block(first_frame: int):
        nonlocal block_raw, current_block_id
        if not block_raw:
            return
        if len(block_raw) > TEXT_BLOCK_MAX:
            raise SystemExit("text block overflow")
        comp = zlib.compressobj(level=9, wbits=-15)
        payload = comp.compress(bytes(block_raw)) + comp.flush()
        block_first_frames.append(first_frame)
        block_offsets.append(len(text_data))
        text_index.extend(struct.pack("<IIHHI", first_frame, len(text_data),
                                      len(payload), len(block_raw), crc32(block_raw)))
        text_data.extend(payload)
        current_block_id += 1
        block_raw = bytearray()

    for index, (speaker, body) in enumerate(model["pending_text"]):
        enc = (speaker.encode("utf-16-le") + b"\x00\x00" +
               body.encode("utf-16-le") + b"\x00\x00")
        if len(enc) > TEXT_BLOCK_MAX:
            raise SystemExit(f"line {index} too long")
        if block_raw and len(block_raw) + len(enc) > TEXT_BLOCK_MAX:
            flush_block(current_first)
            current_first = index
        if not block_raw:
            current_first = index
        raw_offsets[index] = len(block_raw)
        block_raw += enc
        if len(block_raw) > 0xFFFF:
            raise SystemExit("block offset overflow")
    flush_block(current_first)

    # Frame table stores the offset inside its block.  The block is found by
    # binary search over block_first_frames.
    frames = bytearray()
    for index, off in enumerate(raw_offsets):
        frames += struct.pack("<H", off)

    # ---- nodes / chunks / choices ---------------------------------------
    chunks = bytearray()
    for ch in model["chunks"]:
        chunks += struct.pack("<IHH", ch["first_frame"], ch["frame_count"], ch["node"])

    nodes = bytearray()
    choices = bytearray()
    # Rewrite choice records with label/target only; struct is label, pad,
    # target, pad.  (The first pass above was only to reserve ids.)
    choices = bytearray()
    node_choice_first = []
    for node in model["nodes"]:
        node_choice_first.append(len(choices) // 10)
        for choice in node["choices"]:
            target = next(i for i, n in enumerate(model["nodes"])
                          if n["id"] == choice["next"])
            choices += struct.pack("<IHHH", intern(choice["label"]),
                                   0, target, 0)

    for node, first_choice in zip(model["nodes"], node_choice_first):
        unlock_flags = 0
        for unlock in node["unlocks"]:
            unlock_flags |= {
                "title02": 1, "clear_risa": 2, "clear_sayo": 4,
                "clear_mari": 8, "clear_true": 16,
            }[unlock]
        route_id = {
            "common": 0, "risa": 1, "sayo": 2, "mari": 3,
            "true": 4, "hscene": 5, "extra": 6,
        }.get(node["route"], 0)
        ending = model["image_index"].get(node["ending_img"], NONE16) \
            if node["ending_img"] else NONE16
        nodes += struct.pack(
            "<IIIHHHHHHHHHHH",
            intern(node["id"]), intern(node["title"]), intern(node["route_label"]),
            node["first_chunk"], node["chunk_count"],
            node["first_frame"], node["frame_count"],
            node["next_node"], NONE16,
            first_choice, len(node["choices"]),
            unlock_flags, ending, route_id,
        )

    # ---- visual runs / sprite visuals -----------------------------------
    runs = bytearray()
    for first_frame, visual in model["visual_runs"]:
        runs += struct.pack("<IHH", first_frame, visual, 0)

    sprite_visuals = bytearray()
    for name in sprite_names:
        va = model["visual_assets"][name]
        sprite_visuals += struct.pack(
            "<HHhhHHBB2x", va["body"], va["face"], va["fx"], va["fy"],
            va["fw"], va["fh"], va["full"], 0,
        )

    # ---- images ----------------------------------------------------------
    image_table = bytearray()
    image_data = bytearray()
    for rec in image_records:
        off = align8(len(image_data))
        if off > len(image_data):
            image_data += b"\x00" * (off - len(image_data))
        image_data += rec["entropy"]
        if rec["alpha"]:
            image_data += rec["alpha"]
        image_table += struct.pack(
            "<IIIIIIHHHHHHBB",
            off, len(rec["entropy"]), rec["entropy_crc"],
            off + len(rec["entropy"]), len(rec["alpha"]), rec["alpha_crc"],
            rec["pre"], rec["sof"], rec["dht"], rec["w"], rec["h"],
            rec["alpha_raw"], rec["kind"], 0,
        )
        image_data += b"\x00" * (align8(len(image_data)) - len(image_data))

    # ---- OP --------------------------------------------------------------
    op_table = bytearray()
    op_data = bytearray()
    for rec in op_records:
        off = align8(len(op_data))
        if off > len(op_data):
            op_data += b"\x00" * (off - len(op_data))
        op_data += rec["entropy"]
        op_table += struct.pack("<IIIHHH2x", off, len(rec["entropy"]),
                                rec["entropy_crc"], rec["pre"], rec["sof"],
                                rec["dht"])
        op_data += b"\x00" * (align8(len(op_data)) - len(op_data))

    # ---- audio -----------------------------------------------------------
    audio_paths = maybe_encode_audio(src, args.audio_dir, args.audio_bitrate,
                                     args.ffmpeg)
    audio_records = []
    audio_index = bytearray()
    audio_packets = bytearray()
    for name, key in (("标题曲 · 月下", "title"),
                      ("真相篇标题曲 · 青鸟", "title-true"),
                      ("OP 主题曲", "opening")):
        ogg = read_ogg(audio_paths[key])
        lengths = [len(p) for p in ogg["packets"]]
        if any(n <= 0 or n > 0xFFFF for n in lengths):
            raise SystemExit("audio packet length out of range")
        packet_index = len(audio_index)
        audio_index += b"".join(struct.pack("<H", n) for n in lengths)
        data_off = len(audio_packets)
        audio_packets += b"".join(ogg["packets"])
        audio_records.append({
            "name": intern(name),
            "index": packet_index,
            "data": data_off,
            "packets": len(lengths),
            "samples": ogg["samples"],
            "pre_skip": ogg["pre_skip"],
            "rate": ogg["rate"],
            "channels": ogg["channels"],
            "sha": ogg["sha"],
            "source_bytes": ogg["bytes"],
        })

    # ---- gallery ---------------------------------------------------------
    gallery_groups = bytearray()
    gallery_items = bytearray()
    for group in model["gallery"]:
        gallery_groups += struct.pack("<IHHH2x", intern(group["hero"]),
                                      group["first"], group["count"],
                                      group["base"])
    for item in model["gallery_items"]:
        gallery_items += struct.pack("<H", item)

    # ---- pools -----------------------------------------------------------
    def pool_sections(pool: OrderedDict, table_name: str, data_name: str):
        table = bytearray()
        data = bytearray()
        for blob in pool.keys():
            table += struct.pack("<II", len(data), len(blob))
            data += blob
            data += b"\x00" * (align8(len(data)) - len(data))
        return table, data

    pre_table, pre_data = pool_sections(pools.pre, "jpeg_pre_table", "jpeg_pre_data")
    sof_table, sof_data = pool_sections(pools.sof, "jpeg_sof_table", "jpeg_sof_data")
    dht_table, dht_data = pool_sections(pools.dht, "jpeg_dht_table", "jpeg_dht_data")
    sos_table, sos_data = pool_sections(pools.sos, "jpeg_sos_table", "jpeg_sos_data")

    # ---- meta ------------------------------------------------------------
    start_node = next(i for i, n in enumerate(model["nodes"]) if n["id"] == graph["startNode"])
    true_node = next(i for i, n in enumerate(model["nodes"]) if n["id"] == graph["trueRouteStartNode"])
    title_default = model["image_index"].get("title01", NONE16)
    title02 = model["image_index"].get("title02", NONE16)
    title03 = model["image_index"].get("title03", NONE16)
    meta = b"".join([
        struct.pack("<13I",
                    len(model["frames"]), len(model["chunks"]), len(model["nodes"]),
                    len(choices) // 10, len(visual_offsets),
                    len(model["visual_runs"]), len(sprite_names),
                    len(image_records), len(op_records), len(audio_records),
                    len(model["gallery"]), len(model["gallery_items"]),
                    len(block_first_frames)),
        struct.pack("<4H", start_node, true_node, 0, 0),
        struct.pack("<4H", art_w, art_h, args.op_width, args.op_height),
        struct.pack("<3H", title_default, title02, title03),
        struct.pack("<5H", NONE16, NONE16, NONE16, NONE16, NONE16),
        struct.pack("<I", int(json.load(open(os.path.join(src, "opening-meta.json")))["durationMs"])),
        struct.pack("<4H", 48000, 18, 24, 0),
    ])
    # Keep the struct length stable across the C side; pad to 64.
    if len(meta) < 64:
        meta += b"\x00" * (64 - len(meta))

    builder = Builder()
    builder.sections["meta"] = bytearray(meta)
    builder.sections["strs"] = strings
    builder.sections["text_index"] = text_index
    builder.sections["text_data"] = text_data
    builder.sections["frames"] = frames
    builder.sections["chunks"] = chunks
    builder.sections["nodes"] = nodes
    builder.sections["choices"] = choices
    builder.sections["visual_runs"] = runs
    builder.sections["visual_offsets"] = b"".join(struct.pack("<I", x) for x in visual_offsets)
    builder.sections["visual_data"] = visual_data
    builder.sections["sprite_visuals"] = sprite_visuals
    builder.sections["images"] = image_table
    builder.sections["image_data"] = image_data
    builder.sections["jpeg_pre_table"] = pre_table
    builder.sections["jpeg_pre_data"] = pre_data
    builder.sections["jpeg_sof_table"] = sof_table
    builder.sections["jpeg_sof_data"] = sof_data
    builder.sections["jpeg_dht_table"] = dht_table
    builder.sections["jpeg_dht_data"] = dht_data
    builder.sections["jpeg_sos_table"] = sos_table
    builder.sections["jpeg_sos_data"] = sos_data
    builder.sections["op_table"] = op_table
    builder.sections["op_data"] = op_data
    builder.sections["audio"] = b"".join(struct.pack(
        "<IIIIIIIHH4x", rec["name"], rec["index"], rec["data"], rec["packets"],
        rec["samples"], rec["pre_skip"], 0, rec["rate"], rec["channels"])
        for rec in audio_records)
    builder.sections["audio_index"] = audio_index
    builder.sections["audio_packets"] = audio_packets
    builder.sections["gallery_groups"] = gallery_groups
    builder.sections["gallery_items"] = gallery_items

    # Sanity counts.
    builder.counts["jpeg_pre_table"] = len(pools.pre)
    builder.counts["jpeg_sof_table"] = len(pools.sof)
    builder.counts["jpeg_dht_table"] = len(pools.dht)
    builder.counts["jpeg_sos_table"] = len(pools.sos)
    expected_counts = {
        "meta": 1,
        "frames": len(model["frames"]),
        "chunks": len(model["chunks"]),
        "nodes": len(model["nodes"]),
        "choices": len(choices) // 10,
        "visual_runs": len(model["visual_runs"]),
        "visual_offsets": len(visual_offsets),
        "sprite_visuals": len(sprite_names),
        "images": len(image_records),
        "op_table": len(op_records),
        "audio": len(audio_records),
        "gallery_groups": len(model["gallery"]),
        "gallery_items": len(model["gallery_items"]),
        "text_index": len(block_first_frames),
    }
    for name, count in expected_counts.items():
        builder.counts[name] = count

    # Serialize sections, table, header.
    table_size = SECTION_ENTRY * SEC_COUNT
    offset = align8(HEADER_SIZE + table_size)
    sections_meta = []
    payload = bytearray()
    for name in SECTION_NAMES:
        data = bytes(builder.sections[name])
        if offset > len(payload) + align8(HEADER_SIZE + table_size):
            payload += b"\x00" * (offset - (align8(HEADER_SIZE + table_size) + len(payload)))
        position = offset
        sections_meta.append({
            "name": name, "offset": position, "size": len(data),
            "count": builder.counts[name], "crc": crc32(data),
        })
        payload += data
        offset = align8(position + len(data))
        if len(payload) < offset - align8(HEADER_SIZE + table_size):
            payload += b"\x00" * (offset - align8(HEADER_SIZE + table_size) - len(payload))
    total = align8(HEADER_SIZE + table_size) + len(payload)

    header = bytearray(HEADER_SIZE)
    header[0:8] = MAGIC
    struct.pack_into("<HHIIHH", header, 8, VERSION, HEADER_SIZE, total,
                     SEC_COUNT, 0, 0)
    struct.pack_into("<I", header, 24, crc32(bytes(payload)))
    table = bytearray()
    for sec in sections_meta:
        type_id = SECTION_NAMES.index(sec["name"])
        table += struct.pack("<HHIIIII", type_id, 0, sec["offset"], sec["size"],
                             sec["count"], sec["crc"], 0)
    blob = bytes(header) + bytes(table)
    blob += b"\x00" * (align8(len(blob)) - len(blob))
    blob += bytes(payload)
    if len(blob) != total:
        raise SystemExit(f"pack length {len(blob)} != declared {total}")

    # ---- report ----------------------------------------------------------
    report = {
        "format": "AOTPK001",
        "version": VERSION,
        "source": {
            "graph_nodes": len(model["nodes"]),
            "chunks": len(model["chunks"]),
            "frames": len(model["frames"]),
            "frames_named": sum(1 for s, _ in model["pending_text"] if s),
            "choices": len(choices) // 10,
            "gallery_groups": len(model["gallery"]),
            "gallery_items": len(model["gallery_items"]),
            "images": len(model["images"]),
            "bodies": len(model["bodies"]),
            "faces": len(model["faces"]),
            "sprite_visuals": len(sprite_names),
            "visual_states": len(visual_offsets),
            "visual_runs": len(model["visual_runs"]),
            "text_blocks": len(block_first_frames),
        },
        "quality": {
            "art": [art_w, art_h, args.art_quality],
            "op": [args.op_width, args.op_height, args.op_quality],
            "sprite": args.sprite_quality,
            "face": args.face_quality,
            "audio_bitrate": args.audio_bitrate,
            "text_block": TEXT_BLOCK_MAX,
        },
        "limits": {
            "max_art_jpeg": max_art_jpeg,
            "max_art_entropy": max_art_entropy,
            "max_body_jpeg": max_body_jpeg,
            "max_body_entropy": max_body_entropy,
            "max_body_pixels": max_body_pixels,
            "max_face_jpeg": max_face_jpeg,
            "max_face_entropy": max_face_entropy,
            "max_face_pixels": max_face_pixels,
            "max_op_jpeg": max_op_jpeg,
            "max_op_entropy": max_op_entropy,
            "max_alpha_bytes": max_alpha,
            "max_alpha_compressed": max_alpha_z,
        },
        "sections": sections_meta,
        "total_bytes": total,
        "sha256": sha256(blob),
        "audio": audio_records,
    }

    os.makedirs(os.path.dirname(args.out) or ".", exist_ok=True)
    open(args.out, "wb").write(blob)
    if args.report:
        open(args.report, "w", encoding="utf-8").write(
            json.dumps(report, ensure_ascii=False, indent=2))
    return report, blob


# ---------------------------------------------------------------------------
# Verification: read the pack back without trusting the builder.


def verify_pack(blob: bytes, model, args):
    if blob[:8] != MAGIC:
        raise SystemExit("verify: bad magic")
    version, header_size, total, sec_count, flags, _ = struct.unpack_from("<HHIIHH", blob, 8)
    if version != VERSION or header_size != HEADER_SIZE or total != len(blob):
        raise SystemExit("verify: header mismatch")
    secs = {}
    for i in range(sec_count):
        type_id, sflags, off, size, count, crc, _ = struct.unpack_from(
            "<HHIIIII", blob, HEADER_SIZE + i * SECTION_ENTRY)
        if off + size > len(blob) or crc32(blob[off:off + size]) != crc:
            raise SystemExit(f"verify: section {type_id} bounds/crc")
        secs[type_id] = blob[off:off + size]

    # decode every text frame and compare to source
    frames_sec = secs[SEC_FRAMES]
    text_index = secs[SEC_TEXT_INDEX]
    text_data = secs[SEC_TEXT_DATA]
    blocks = []
    for i in range(len(text_index) // 16):
        first, off, clen, rawlen, crc = struct.unpack_from("<IIHHI", text_index, i * 16)
        blocks.append((first, off, clen, rawlen, crc))
    if len(frames_sec) // 2 != len(model["pending_text"]):
        raise SystemExit("verify: frame count")
    cache = {}
    for index, (speaker, body) in enumerate(model["pending_text"]):
        off = struct.unpack_from("<H", frames_sec, index * 2)[0]
        # find block
        lo, hi = 0, len(blocks) - 1
        while lo < hi:
            mid = (lo + hi + 1) // 2
            if blocks[mid][0] <= index:
                lo = mid
            else:
                hi = mid - 1
        first, data_off, clen, rawlen, crc = blocks[lo]
        if index not in cache:
            raw = zlib.decompress(text_data[data_off:data_off + clen], -15)
            if len(raw) != rawlen or crc32(raw) != crc:
                raise SystemExit(f"verify: text block {lo} crc")
            cache[index] = raw
        raw = cache[index]
        if off + 2 > len(raw):
            raise SystemExit("verify: text offset")
        # speaker
        end = off
        while end + 1 < len(raw) and raw[end:end + 2] != b"\x00\x00":
            end += 2
        got_speaker = raw[off:end].decode("utf-16-le")
        end += 2
        end2 = end
        while end2 + 1 < len(raw) and raw[end2:end2 + 2] != b"\x00\x00":
            end2 += 2
        got_body = raw[end:end2].decode("utf-16-le")
        if got_speaker != speaker or got_body != body:
            raise SystemExit(f"verify: frame {index} text mismatch: "
                             f"{got_speaker!r}/{got_body!r} != {speaker!r}/{body!r}")
    log(f"  text verify: {len(model['pending_text'])} frames exact")

    # verify every image reconstructs and decodes
    images = secs[SEC_IMAGES]
    image_data = secs[SEC_IMAGE_DATA]
    pre_table = secs[SEC_JPEG_PRE_TABLE]
    pre_data = secs[SEC_JPEG_PRE_DATA]
    sof_table = secs[SEC_JPEG_SOF_TABLE]
    sof_data = secs[SEC_JPEG_SOF_DATA]
    dht_table = secs[SEC_JPEG_DHT_TABLE]
    dht_data = secs[SEC_JPEG_DHT_DATA]
    sos_table = secs[SEC_JPEG_SOS_TABLE]
    sos_data = secs[SEC_JPEG_SOS_DATA]

    def pool(blob_table, blob_data, ident):
        off, size = struct.unpack_from("<II", blob_table, ident * 8)
        return blob_data[off:off + size]

    for i in range(len(images) // 38):
        (ent_off, ent_len, ent_crc, alpha_off, alpha_len, alpha_crc,
         pre_id, sof_id, dht_id, w, h, alpha_raw, kind, flags) = struct.unpack_from(
            "<IIIIIIHHHHHHBB", images, i * 38)
        ent = image_data[ent_off:ent_off + ent_len]
        if crc32(ent) != ent_crc:
            raise SystemExit(f"verify: image {i} entropy crc")
        if alpha_len:
            alpha = image_data[alpha_off:alpha_off + alpha_len]
            if crc32(alpha) != alpha_crc or zlib.decompress(alpha, -15) is None:
                raise SystemExit(f"verify: image {i} alpha crc")
            if len(zlib.decompress(alpha, -15)) != alpha_raw:
                raise SystemExit(f"verify: image {i} alpha raw")
        jpeg = (b"\xff\xd8" + pool(pre_table, pre_data, pre_id) +
                pool(sof_table, sof_data, sof_id) +
                pool(dht_table, dht_data, dht_id) +
                pool(sos_table, sos_data, 0) + ent + b"\xff\xd9")
        im = Image.open(io.BytesIO(jpeg))
        im.load()
        if im.size != (w, h):
            raise SystemExit(f"verify: image {i} size {im.size} != {(w, h)}")
    log(f"  image verify: {len(images)//38} images reconstruct/decode")

    # OP
    op_table = secs[SEC_OP_TABLE]
    op_data = secs[SEC_OP_DATA]
    for i in range(len(op_table) // 20):
        ent_off, ent_len, crc, pre_id, sof_id, dht_id = struct.unpack_from(
            "<IIIHHH2x", op_table, i * 20)
        ent = op_data[ent_off:ent_off + ent_len]
        if crc32(ent) != crc:
            raise SystemExit(f"verify: op {i} crc")
        jpeg = (b"\xff\xd8" + pool(pre_table, pre_data, pre_id) +
                pool(sof_table, sof_data, sof_id) +
                pool(dht_table, dht_data, dht_id) +
                pool(sos_table, sos_data, 0) + ent + b"\xff\xd9")
        im = Image.open(io.BytesIO(jpeg))
        im.load()
        if im.size != (args.op_width, args.op_height):
            raise SystemExit(f"verify: op {i} size")
    log(f"  OP verify: {len(op_table)//20} frames reconstruct/decode")

    # audio packet bounds
    audio = secs[SEC_AUDIO]
    audio_index = secs[SEC_AUDIO_INDEX]
    audio_packets = secs[SEC_AUDIO_PACKETS]
    for i in range(len(audio) // 36):
        (name, index, data, packets, samples, pre_skip, _,
         rate, channels) = struct.unpack_from("<IIIIIIIHH4x", audio, i * 36)
        total = 0
        for p in range(packets):
            n = struct.unpack_from("<H", audio_index, index + p * 2)[0]
            total += n
        if data + total > len(audio_packets) or rate != 48000 or channels != 1:
            raise SystemExit(f"verify: audio {i}")
    log(f"  audio verify: {len(audio)//32} tracks")

    return True


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--source", required=True,
                    help="pinned aoitori-rw5 source snapshot")
    ap.add_argument("--out", required=True, help="output .pack")
    ap.add_argument("--report", help="JSON report path")
    ap.add_argument("--audio-dir", required=True,
                    help="directory for re-encoded Ogg Opus files")
    ap.add_argument("--ffmpeg", help="ffmpeg path; omit to reuse existing audio-dir")
    ap.add_argument("--audio-bitrate", type=int, default=20)
    ap.add_argument("--art-width", type=int, default=320)
    ap.add_argument("--art-height", type=int, default=180)
    ap.add_argument("--art-quality", type=int, default=5)
    ap.add_argument("--title-width", type=int, default=160)
    ap.add_argument("--title-height", type=int, default=180)
    ap.add_argument("--title-quality", type=int, default=12)
    ap.add_argument("--op-width", type=int, default=320)
    ap.add_argument("--op-height", type=int, default=180)
    ap.add_argument("--op-quality", type=int, default=14)
    ap.add_argument("--sprite-quality", type=int, default=18)
    ap.add_argument("--face-quality", type=int, default=22)
    ap.add_argument("--no-verify", action="store_true")
    args = ap.parse_args()
    model = build_model(args.source)
    report, blob = build_pack(args)
    if not args.no_verify:
        verify_pack(blob, model, args)
    log(f"pack: {args.out} {len(blob)} bytes sha256 {report['sha256']}")
    for sec in report["sections"]:
        log(f"  {sec['name']:18s} {sec['size']:9d} count={sec['count']}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
