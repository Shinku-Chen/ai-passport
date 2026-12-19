#!/usr/bin/env python3
"""Hamidashi Creative pack builder for FoloToy AI Passport.

Reads the pinned xuanyide01/hamidashi-rw5 common data (graph.js, story/*.txt,
gallery.txt, opening.js, images, audio) and builds a self-contained HMPK01
pack plus a JSON manifest for size and host inspection.
"""
from __future__ import annotations

import argparse
import bisect
import hashlib
import io
import json
import math
import re
import struct
import subprocess
import sys
from collections import Counter, OrderedDict
from pathlib import Path

import numpy as np
from PIL import Image

ROOT = Path(__file__).resolve().parent.parent
DEFAULT_SOURCE = ROOT / "build" / "upstream-hamidashi"
STAGE_W, STAGE_H = 320, 180
REF_W, REF_H = 432.0, 243.0
SX = STAGE_W / REF_W
SY = STAGE_H / REF_H
BODY_MASK_THRESHOLD = 128
BODY_BLEED_ROUNDS = 1

MAGIC = b"HMPK01\0\0"
VERSION = 1
HEADER = struct.Struct("<8sIIHH")
SECTION = struct.Struct("<HHIII")

SEC_NAMES = [
    "META", "CHARTAB", "TEXT", "NODE", "FRAME", "PICTURE", "SPRITE",
    "EDGE", "COND", "CHOICE", "SET", "FLAG", "CHAPTER", "ROUTE",
    "ENDING", "GALLERY_TAB", "GALLERY_GROUP", "GALLERY_ITEM",
    "MEMORY", "SPEAKER", "IMAGE", "BLOB", "AUDIO", "UI", "OP", "OPCUE",
    "NODE_LABEL",
]
SEC = {name: idx for idx, name in enumerate(SEC_NAMES)}
SEC_COUNT = len(SEC_NAMES)

META_FMT = struct.Struct("<22I")
NODE_FMT = struct.Struct("<IIHI" + "H" * 11 + "BB")
FRAME_FMT = struct.Struct("<IHHHBB")
SPRITE_FMT = struct.Struct("<HHhhhhHHBBH")
PICTURE_FMT = struct.Struct("<HBB5H")
EDGE_FMT = struct.Struct("<HBBHH")
COND_FMT = struct.Struct("<HBBi")
CHOICE_FMT = struct.Struct("<IHHBBHBBhH")
SET_FMT = struct.Struct("<HBBI")
FLAG_FMT = struct.Struct("<IBBH")
CHAPTER_FMT = struct.Struct("<IHHBB")
ROUTE_FMT = struct.Struct("<IHHHH")
ENDING_FMT = struct.Struct("<IIHHI")
GALLERY_TAB_FMT = struct.Struct("<IHH")
GALLERY_GROUP_FMT = struct.Struct("<IHHBB")
GALLERY_ITEM_FMT = struct.Struct("<HI")
MEMORY_FMT = struct.Struct("<IIIHBB")
IMAGE_FMT = struct.Struct("<IIIIHHBBH")
AUDIO_FMT = struct.Struct("<IIHBB")
UI_FMT = struct.Struct("<8H")
OP_FMT = struct.Struct("<IHHI")
OPCUE_FMT = struct.Struct("<IHH")
NODE_LABEL_FMT = struct.Struct("<I")

COND_OPS = {"==": 0, "!=": 1, ">=": 2, ">": 3, "<=": 4, "<": 5}
SET_OPS = {"set": 0, "add": 1, "copy": 2}
IMG_SCENE = 0
IMG_BODY = 1
IMG_FACE = 2
IMG_TITLE = 3
IMG_OP = 4
TARGET_END = 0xFFFF
TARGET_MISSING = 0xFFFE
TARGET_HANDOFF_BASE = 0xFFF0

PROFILES = {
    "s320": dict(art_w=320, art_h=180, art_q=38, sprite_q=65,
                 sprite_subsampling=2, face_alpha_bits=0,
                 title_w=320, title_h=180, title_q=45,
                 op_w=320, op_h=180, op_q=30, op_fps=2, audio_rate=8000),
    "a240": dict(art_w=240, art_h=135, art_q=32, sprite_q=60,
                 sprite_subsampling=2, face_alpha_bits=0,
                 title_w=320, title_h=180, title_q=45,
                 op_w=240, op_h=135, op_q=20, op_fps=2, audio_rate=6000),
    "b192": dict(art_w=192, art_h=108, art_q=30, sprite_q=55,
                 sprite_subsampling=2, face_alpha_bits=0,
                 title_w=320, title_h=180, title_q=45,
                 op_w=192, op_h=108, op_q=18, op_fps=2, audio_rate=6000),
}

DIALOGUE_ZONE_H = 60
UI_STRINGS = [
    "新的故事", "继续游戏", "CG 与特典", "设置", "关于", "章节选择",
    "CG 鉴赏", "记忆回想", "篇章目录", "OP 动画", "返回标题",
    "大字号", "存档", "读档", "下一句", "上一句", "菜单", "返回",
    "共通线", "和泉妃爱线", "常磐华乃线", "锦亚澄线", "镰仓诗樱线",
    "妃爱", "华乃", "亚澄", "诗樱", "广梦", "OP 回放", "鉴赏室",
]


def jpeg_bytes(im: Image.Image, quality: int, subsampling: int = 2) -> bytes:
    buf = io.BytesIO()
    im.save(buf, "JPEG", quality=quality, optimize=True, progressive=False,
            subsampling=subsampling)
    return buf.getvalue()


def varint(n: int) -> bytes:
    out = bytearray()
    while True:
        b = n & 0x7F
        n >>= 7
        if n:
            out.append(b | 0x80)
        else:
            out.append(b)
            return bytes(out)


def rle_mask(mask: Image.Image) -> bytes:
    w, h = mask.size
    px = mask.load()
    out = bytearray()
    for y in range(h):
        runs = []
        opaque = False
        run = 0
        for x in range(w):
            bit = px[x, y] >= 96
            if bit == opaque:
                run += 1
            else:
                runs.append(run)
                opaque = bit
                run = 1
        if run or not runs:
            runs.append(run)
        out += varint(len(runs))
        for r in runs:
            out += varint(r)
    return bytes(out)


def rle_alpha(alpha: Image.Image, bits: int) -> bytes:
    if bits < 2 or bits > 8:
        raise ValueError("alpha bits must be 2..8")
    w, h = alpha.size
    maxv = (1 << bits) - 1
    raw = bytes((value * maxv + 127) // 255 for value in alpha.tobytes())
    out = bytearray()
    for y in range(h):
        row = raw[y * w:(y + 1) * w]
        values = []
        lengths = []
        prev = row[0]
        run = 1
        for value in row[1:]:
            if value == prev:
                run += 1
            else:
                values.append(prev)
                lengths.append(run)
                prev = value
                run = 1
        values.append(prev)
        lengths.append(run)
        out += varint(len(values))
        for length in lengths:
            out += varint(length)
        acc = 0
        nbits = 0
        for value in values:
            acc = (acc << bits) | value
            nbits += bits
            while nbits >= 8:
                nbits -= 8
                out.append((acc >> nbits) & 0xFF)
                acc &= (1 << nbits) - 1 if nbits else 0
        if nbits:
            out.append((acc << (8 - nbits)) & 0xFF)
    return bytes(out)


def bleed_mask_rgb(im: Image.Image, threshold: int = BODY_MASK_THRESHOLD,
                   rounds: int = BODY_BLEED_ROUNDS) -> Image.Image:
    arr = np.asarray(im, dtype=np.uint8)
    rgb = arr[:, :, :3].copy()
    valid = arr[:, :, 3] >= threshold
    out = np.zeros_like(rgb)
    out[valid] = rgb[valid]
    h, w = valid.shape
    for _ in range(rounds):
        new_rgb = out.copy()
        new_valid = valid.copy()
        for dy, dx in ((-1, 0), (1, 0), (0, -1), (0, 1),
                       (-1, -1), (-1, 1), (1, -1), (1, 1)):
            ys0 = max(0, -dy)
            ys1 = min(h, h - dy)
            xs0 = max(0, -dx)
            xs1 = min(w, w - dx)
            src_valid = valid[ys0:ys1, xs0:xs1]
            src_rgb = out[ys0:ys1, xs0:xs1]
            dst_valid = new_valid[ys0 + dy:ys1 + dy, xs0 + dx:xs1 + dx]
            dst_rgb = new_rgb[ys0 + dy:ys1 + dy, xs0 + dx:xs1 + dx]
            fill = (~dst_valid) & src_valid
            dst_rgb[fill] = src_rgb[fill]
            dst_valid[fill] = True
        out = new_rgb
        valid = new_valid
    out[~valid] = 0
    return Image.fromarray(out, "RGB")


def adpcm_encode(samples) -> bytes:
    step_table = [
        7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31,
        34, 37, 41, 45, 50, 55, 60, 66, 73, 80, 88, 97, 107, 118, 130,
        143, 157, 173, 190, 209, 230, 253, 279, 307, 337, 371, 408, 449,
        494, 544, 598, 658, 724, 796, 876, 963, 1060, 1166, 1282, 1411,
        1552, 1707, 1878, 2066, 2272, 2499, 2749, 3024, 3327, 3660, 4026,
        4428, 4871, 5358, 5894, 6484, 7132, 7845, 8630, 9493, 10442,
        11487, 12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623,
        27086, 29794, 32767,
    ]
    index_table = [-1, -1, -1, -1, 2, 4, 6, 8, -1, -1, -1, -1, 2, 4, 6, 8]
    block = 2048
    out = bytearray()
    for start in range(0, len(samples), block):
        chunk = samples[start:start + block]
        if not chunk:
            break
        if len(chunk) < block:
            chunk = list(chunk) + [chunk[-1]] * (block - len(chunk))
        predictor = int(chunk[0])
        index = 0
        out += struct.pack("<hBB", predictor, index, 0)
        nibbles = bytearray()
        for sample in chunk:
            step = step_table[index]
            diff = int(sample) - predictor
            sign = 0
            if diff < 0:
                sign = 8
                diff = -diff
            delta = min(7, diff * 4 // step) if step else 0
            predictor += (step * (2 * delta + 1) // 8) * (-1 if sign else 1)
            predictor = max(-32768, min(32767, predictor))
            index = max(0, min(88, index + index_table[delta]))
            nibbles.append((sign | delta) & 0x0F)
        for i in range(0, len(nibbles) - 1, 2):
            out.append((nibbles[i] << 4) | nibbles[i + 1])
        if len(nibbles) & 1:
            out.append(nibbles[-1] << 4)
    return bytes(out)


def encode_audio(src_common: Path, rate: int) -> list:
    import imageio_ffmpeg
    ffmpeg = imageio_ffmpeg.get_ffmpeg_exe()
    tracks = []
    for kind, name in ((0, "title-bgm.opus"), (1, "opening-bgm.opus")):
        wav = subprocess.run(
            [ffmpeg, "-v", "error", "-i", str(src_common / name),
             "-f", "s16le", "-ac", "1", "-ar", str(rate), "-"],
            capture_output=True, check=True,
        ).stdout
        samples = struct.unpack("<" + "h" * (len(wav) // 2), wav)
        tracks.append(dict(kind=kind, name=name, samples=len(samples),
                           rate=rate, seconds=round(len(samples) / rate, 3),
                           adpcm=adpcm_encode(samples)))
    return tracks


def load_graph(common: Path) -> dict:
    text = (common / "graph.js").read_text(encoding="utf-8")
    match = re.search(r"export const graph\s*=\s*(\{.*\})", text, re.S)
    if not match:
        raise SystemExit("graph.js parse failed")
    return json.loads(match.group(1))


def load_opening(common: Path) -> dict:
    text = (common / "opening.js").read_text(encoding="utf-8")
    duration = int(re.search(r"OPENING_DURATION\s*=\s*(\d+)", text).group(1))
    fps = int(re.search(r"OPENING_FPS\s*=\s*(\d+)", text).group(1))
    cues = json.loads(re.search(r"export const OPENING_CUES\s*=\s*(\[.*?\]);", text, re.S).group(1))
    files = sorted((common / "opening").rglob("*.jpg"))
    return dict(duration_ms=duration, source_fps=fps, cues=cues, files=files)


def select_opening_frames(opening: dict, out_fps: int):
    times = [int(c[0]) for c in opening["cues"]]
    idxs = [int(c[1]) for c in opening["cues"]]
    duration = opening["duration_ms"]
    selected = []
    last = None
    for k in range(int(duration * out_fps / 1000) + 1):
        tm = int(round(k * 1000 / out_fps))
        j = bisect.bisect_right(times, tm) - 1
        if j < 0:
            j = 0
        fidx = idxs[j]
        if fidx == last:
            continue
        last = fidx
        selected.append((tm, fidx))
    return selected


def norm_text(s: str) -> str:
    return (s or "").replace("\u3000", " ").replace("\t", " ")


def parse_conditions(when, flag_ids):
    if not when:
        return [], 0
    expr = str(when[0])
    negate = 1 if (len(when) > 1 and when[1]) else 0
    records = []
    for part in expr.split("&&"):
        m = re.fullmatch(r"(\w+)\s*(==|!=|>=|<=|>|<)\s*(-?\d+)", part.strip())
        if not m:
            raise SystemExit("unknown condition: " + part)
        name, op, value = m.group(1), m.group(2), int(m.group(3))
        if name not in flag_ids:
            raise SystemExit("unknown flag in condition: " + name)
        records.append(COND_FMT.pack(flag_ids[name], COND_OPS[op], 0, value))
    return records, negate


def parse_set_pair(flag_ids, pair):
    name, raw = pair[0], pair[1]
    if name not in flag_ids:
        raise SystemExit("unknown flag in set: " + name)
    var = flag_ids[name]
    if isinstance(raw, str) and raw.startswith("+"):
        return SET_FMT.pack(var, SET_OPS["add"], 0, int(raw[1:] or 0))
    if isinstance(raw, str) and raw.startswith("@"):
        src = raw[1:]
        if src not in flag_ids:
            raise SystemExit("unknown copy flag: " + src)
        return SET_FMT.pack(var, SET_OPS["copy"], 0, flag_ids[src])
    return SET_FMT.pack(var, SET_OPS["set"], 0, int(raw))


def encode_scope(source: Path, profile: dict, scope_routes=None, gallery_mode="all"):
    common = source / "src" / "common"
    graph = load_graph(common)
    opening = load_opening(common)
    gallery = json.loads((common / "gallery.txt").read_text(encoding="utf-8"))
    nodes = graph["nodes"]
    directory = graph.get("directory", [])
    route_prefix_to_idx = {}
    for ridx, group in enumerate(directory):
        short = group.get("id", "").replace("common", "com")
        route_prefix_to_idx[short] = ridx
    if gallery_mode == "none":
        gallery_tabs = []
    elif gallery_mode == "all" or not scope_routes:
        gallery_tabs = list(gallery.get("tabs", []))
    else:
        wanted_tabs = set(scope_routes)
        gallery_tabs = [tab for tab in gallery.get("tabs", []) if tab.get("id") in wanted_tabs]
    all_node_ids = list(nodes.keys())
    all_node_count = len(all_node_ids)

    if scope_routes:
        wanted = set(scope_routes)
        selected_ids = [nid for nid in all_node_ids if nid.split("_")[0] in wanted]
    else:
        selected_ids = list(all_node_ids)
    node_index = {nid: i for i, nid in enumerate(selected_ids)}

    node_frames = {}
    for nid in selected_ids:
        node = nodes[nid]
        frames = []
        for chunk in node["chunks"]:
            arr = json.loads((common / "story" / chunk["file"]).read_text(encoding="utf-8"))
            if len(arr) != int(chunk["count"]):
                raise SystemExit("chunk count mismatch: " + chunk["file"])
            frames.extend(arr)
        if len(frames) != int(node["count"]):
            raise SystemExit("node frame count mismatch: " + nid)
        node_frames[nid] = frames

    strings = OrderedDict()
    chars = set()

    def add_string(s):
        s = s or ""
        if s not in strings:
            strings[s] = None
        chars.update(norm_text(s))
        return s

    def add_text_chars(s):
        chars.update(norm_text(s or ""))

    for s in UI_STRINGS:
        add_string(s)

    for nid in selected_ids:
        add_string(nid)
        n = nodes[nid]
        add_string(n.get("chapter", ""))
        add_string(n.get("title", ""))
        for fr in node_frames[nid]:
            add_text_chars(norm_text(fr.get("t", "")))
            if fr.get("s"):
                add_string(fr["s"])
            for it in fr.get("p", []) or []:
                if it[5]:
                    add_string(it[5])
        for ch in nodes[nid].get("choices", []) or []:
            add_string(ch.get("text", ""))

    for g in directory:
        add_string(g.get("title", ""))
        for item in g.get("items", []):
            add_string(item.get("title", ""))

    ending_nodes = [nid for nid in selected_ids if "ending" in nodes[nid]]
    for nid in ending_nodes:
        add_string(nodes[nid]["ending"])
        add_string(nodes[nid].get("chapter", ""))
        add_string(nodes[nid].get("title", ""))

    gallery_images = set()
    for tab in gallery_tabs:
        add_string(tab.get("label", ""))
        for grp in tab.get("groups", []):
            add_string(grp.get("label", ""))
            for idx, item in enumerate(grp.get("items", [])):
                gallery_images.add(item["src"])
                add_string("差分 %d" % (idx + 1))

    memory_nodes = []
    for m in graph.get("memories", []):
        add_string(m.get("id", ""))
        add_string(m.get("title", ""))
        add_string(m.get("char", ""))
        if m.get("node") in node_index:
            memory_nodes.append(m)

    flag_names = []
    flag_seen = {}

    def need_flag(name):
        if name not in flag_seen:
            flag_seen[name] = len(flag_names)
            flag_names.append(name)
            add_string(name)
        return flag_seen[name]

    need_flag("is_scene")
    for nid in selected_ids:
        n = nodes[nid]
        for pair in n.get("sets", []) or []:
            need_flag(pair[0])
            raw = pair[1]
            if isinstance(raw, str) and raw.startswith("@"):
                need_flag(raw[1:])
        for ch in n.get("choices", []) or []:
            eff = ch.get("effect")
            if eff:
                need_flag(eff[0])
                raw = eff[1]
                if isinstance(raw, str) and raw.startswith("@"):
                    need_flag(raw[1:])
        for comp in n.get("complete", []) or []:
            need_flag(comp)
        for x in n.get("next", []) or []:
            if x.get("when"):
                for part in str(x["when"][0]).split("&&"):
                    m = re.fullmatch(r"(\w+)\s*(==|!=|>=|<=|>|<)\s*(-?\d+)", part.strip())
                    if m:
                        need_flag(m.group(1))

    image_params = OrderedDict()

    def add_image(path, kind, params):
        if path not in image_params:
            image_params[path] = dict(kind=kind, params=params)

    body_dims = {}
    face_dims = {}
    for nid in selected_ids:
        for fr in node_frames[nid]:
            for it in fr.get("p", []) or []:
                (body_path, bw, bh, bx, by, name, opacity,
                 face_path, fw, fh, fx, fy) = it
                body_dims.setdefault(body_path, (int(bw), int(bh)))
                old = face_dims.get(face_path, (0, 0))
                face_dims[face_path] = (max(old[0], int(fw)), max(old[1], int(fh)))

    for path, (bw, bh) in body_dims.items():
        add_image(path, IMG_BODY, dict(
            w=max(1, int(round(bw * SX))),
            h=max(1, int(round(bh * SY))),
            q=profile["sprite_q"],
            subsampling=profile["sprite_subsampling"],
        ))
    for path, (fw, fh) in face_dims.items():
        add_image(path, IMG_FACE, dict(
            w=max(1, int(round(fw * SX))),
            h=max(1, int(round(fh * SY))),
            q=profile["sprite_q"],
            subsampling=profile["sprite_subsampling"],
            alpha_bits=profile["face_alpha_bits"],
        ))

    scene_paths = set()
    for nid in selected_ids:
        for fr in node_frames[nid]:
            if fr.get("b"):
                scene_paths.add(fr["b"])
    scene_paths |= gallery_images
    for path in sorted(scene_paths):
        add_image(path, IMG_SCENE, dict(
            w=profile["art_w"], h=profile["art_h"], q=profile["art_q"]
        ))
    for path in ("/common/images/bg_black.jpg", "/common/images/bg_white.jpg"):
            add_image(path, IMG_SCENE, dict(
                w=profile["art_w"], h=profile["art_h"], q=profile["art_q"]
            ))

    title_rel = "/common/ui/title/title_default.png"
    add_image(title_rel, IMG_TITLE, dict(
        w=profile["title_w"], h=profile["title_h"], q=profile["title_q"]
    ))

    selected_op = select_opening_frames(opening, profile["op_fps"])
    op_paths = []
    for _, fidx in selected_op:
        rel = "/common/" + opening["files"][fidx].relative_to(common).as_posix()
        op_paths.append(rel)
        add_image(rel, IMG_OP, dict(w=profile["op_w"], h=profile["op_h"], q=profile["op_q"]))

    img_index = OrderedDict()
    image_records = []
    image_bytes_by_kind = Counter()
    image_count_by_kind = Counter()
    blob = bytearray()

    for rel, meta in image_params.items():
        path = common / rel.replace("/common/", "", 1)
        if not path.is_file():
            raise SystemExit("missing image: " + rel)
        kind = meta["kind"]
        p = meta["params"]
        with Image.open(path) as src:
            if kind in (IMG_SCENE, IMG_TITLE, IMG_OP):
                im = src.convert("RGB").resize((p["w"], p["h"]), Image.Resampling.LANCZOS)
                data = jpeg_bytes(im, p["q"])
                mask = b""
                img_flags = 0
                w, h = p["w"], p["h"]
            else:
                im = src.convert("RGBA").resize((p["w"], p["h"]), Image.Resampling.LANCZOS)
                alpha = im.getchannel("A")
                img_flags = 0
                if kind == IMG_BODY:
                    rgb = bleed_mask_rgb(im)
                    data = jpeg_bytes(rgb, p["q"], p.get("subsampling", 2))
                    binary = alpha.point(
                        lambda a: 255 if a >= BODY_MASK_THRESHOLD else 0
                    )
                    ext = binary.getextrema()
                    mask = b"" if ext[0] == 255 else rle_mask(binary)
                else:
                    rgb = Image.new("RGB", im.size, (0, 0, 0))
                    rgb.paste(im, mask=alpha)
                    data = jpeg_bytes(rgb, p["q"], p.get("subsampling", 2))
                    alpha_bits = int(p.get("alpha_bits", 0))
                    if alpha_bits:
                        if alpha.getextrema() != (255, 255):
                            mask = rle_alpha(alpha, alpha_bits)
                            img_flags = 1 | (alpha_bits << 1)
                        else:
                            mask = b""
                    else:
                        binary = alpha.point(lambda a: 255 if a >= 96 else 0)
                        ext = binary.getextrema()
                        mask = b"" if ext[0] == 255 else rle_mask(binary)
                w, h = p["w"], p["h"]
        off = len(blob)
        blob += data
        mask_off = len(blob) if mask else 0
        blob += mask
        idx = len(image_records)
        img_index[rel] = idx
        image_records.append(dict(
            off=off, len=len(data), mask_off=mask_off, mask_len=len(mask),
            w=w, h=h, kind=kind, flags=img_flags, rel=rel,
        ))
        image_bytes_by_kind[kind] += len(data) + len(mask)
        image_count_by_kind[kind] += 1

    chartab = sorted(chars)
    if len(chartab) > 4095:
        raise SystemExit("chartab too large: %d" % len(chartab))
    code_of = {ch: i + 1 for i, ch in enumerate(chartab)}
    codes = [0]
    string_offsets = {}

    def append_string(s):
        raw = s or ""
        if raw in string_offsets:
            return string_offsets[raw]
        normalized = norm_text(raw)
        if normalized in string_offsets:
            off = string_offsets[normalized]
            string_offsets[raw] = off
            return off
        off = len(codes)
        codes.extend(code_of[c] for c in normalized)
        codes.append(0)
        string_offsets[normalized] = off
        string_offsets[raw] = off
        return off

    for s in strings:
        append_string(s)

    speakers = [""]
    speaker_ids = {"": 0}
    for nid in selected_ids:
        for fr in node_frames[nid]:
            s = fr.get("s") or ""
            if s not in speaker_ids:
                speaker_ids[s] = len(speakers)
                speakers.append(s)
    speaker_offsets = [append_string(s) for s in speakers]
    flag_records = [FLAG_FMT.pack(append_string(name), 0, 0, 0) for name in flag_names]

    sprite_index = OrderedDict()
    sprite_records = []
    picture_index = OrderedDict()
    picture_records = []
    frame_records = []
    node_meta = []
    node_label_rows = []

    def get_sprite(it):
        (body_path, bw, bh, bx, by, name, opacity,
         face_path, fw, fh, fx, fy) = it
        bimg = img_index[body_path]
        fimg = img_index[face_path]
        key = (
            bimg, fimg,
            int(round(bx * SX)), int(round(by * SY)),
            int(round(fx * SX)), int(round(fy * SY)),
            max(1, int(round(fw * SX))), max(1, int(round(fh * SY))),
            int(opacity if opacity is not None else 1),
        )
        if key not in sprite_index:
            sprite_index[key] = len(sprite_records)
            sprite_records.append(SPRITE_FMT.pack(
                key[0], key[1], key[2], key[3], key[4], key[5], key[6], key[7],
                255 if key[8] else 0, 0, 0,
            ))
        return sprite_index[key]

    def get_picture(bg_rel, sprite_ids):
        bg_img = img_index[bg_rel] if bg_rel and bg_rel in img_index else 0xFFFF
        key = (bg_img, tuple(sprite_ids))
        if key not in picture_index:
            picture_index[key] = len(picture_records)
            ids = list(key[1])[:5] + [0xFFFF] * max(0, 5 - len(key[1]))
            picture_records.append(PICTURE_FMT.pack(bg_img, len(key[1]), 0, *ids[:5]))
        return picture_index[key]

    chapter_rows = []
    route_rows = []
    node_chapter = {}
    for ridx, g in enumerate(directory):
        first_chapter = len(chapter_rows)
        entry_node = None
        for item in g.get("items", []):
            nid = item.get("node")
            title_off = string_offsets[item.get("title", "")]
            cidx = len(chapter_rows)
            installed = nid in node_index
            if installed:
                if entry_node is None:
                    entry_node = node_index[nid]
                node_chapter.setdefault(nid, cidx)
            chapter_rows.append(CHAPTER_FMT.pack(
                title_off, node_index[nid] if installed else 0xFFFF,
                ridx, 1 if installed else 0, 0
            ))
        installed_route = entry_node is not None
        route_rows.append(ROUTE_FMT.pack(
            string_offsets[g.get("title", "")], first_chapter,
            len(chapter_rows) - first_chapter,
            entry_node if installed_route else 0xFFFF,
            1 if installed_route else 0,
        ))

    ending_rows = []
    ending_map = {}
    for nid in ending_nodes:
        n = nodes[nid]
        idx = len(ending_rows)
        ending_map[nid] = idx
        title_off = string_offsets[n["ending"]]
        body_text = (n.get("chapter", "") + " · " + n.get("title", "")).strip(" ·")
        body_off = string_offsets.get(body_text, string_offsets.get(n["ending"], 0))
        ridx = route_prefix_to_idx.get(nid.split("_")[0], 0)
        ending_rows.append(ENDING_FMT.pack(title_off, body_off, node_index[nid], ridx, 0))

    edge_rows = []
    cond_rows = []
    choice_rows = []
    set_rows = []

    def encode_target(to):
        if to == "@end":
            return TARGET_END
        if to in node_index:
            return node_index[to]
        prefix = (to or "").split("_")[0]
        ridx = route_prefix_to_idx.get(prefix)
        if ridx is not None and ridx > 0:
            return TARGET_HANDOFF_BASE | ridx
        return TARGET_MISSING

    for nid in selected_ids:
        n = nodes[nid]
        set_first = len(set_rows)
        for pair in n.get("sets", []) or []:
            set_rows.append(parse_set_pair(flag_seen, pair))
        set_count = len(set_rows) - set_first

        complete_first = len(set_rows)
        for comp in n.get("complete", []) or []:
            set_rows.append(SET_FMT.pack(flag_seen[comp], SET_OPS["set"], 0, 1))
        complete_count = len(set_rows) - complete_first

        edge_first = len(edge_rows)
        for x in n.get("next", []) or []:
            recs, neg = parse_conditions(x.get("when"), flag_seen)
            cond_first = len(cond_rows)
            cond_rows.extend(recs)
            to = x.get("to")
            to_idx = encode_target(to)
            edge_rows.append(EDGE_FMT.pack(to_idx, neg, len(recs), cond_first, 0))
        edge_count = len(edge_rows) - edge_first

        choice_first = len(choice_rows)
        for ch in n.get("choices", []) or []:
            text_off = append_string(ch.get("text", ""))
            recs, neg = parse_conditions(ch.get("when"), flag_seen)
            cond_first = len(cond_rows)
            cond_rows.extend(recs)
            to = ch.get("to")
            to_idx = encode_target(to)
            eff = ch.get("effect")
            if eff:
                var = flag_seen[eff[0]]
                raw = eff[1]
                if isinstance(raw, str) and raw.startswith("+"):
                    eop, evalue = SET_OPS["add"], int(raw[1:] or 0)
                elif isinstance(raw, str) and raw.startswith("@"):
                    eop, evalue = SET_OPS["copy"], flag_seen[raw[1:]]
                else:
                    eop, evalue = SET_OPS["set"], int(raw)
            else:
                var, eop, evalue = 0xFFFF, 0, 0
            choice_rows.append(CHOICE_FMT.pack(
                text_off, to_idx, cond_first, len(recs), neg, var, eop, 0, evalue, 0
            ))
        choice_count = len(choice_rows) - choice_first

        text_base = len(codes)
        frame_first = len(frame_records)
        op_indices = {int(x) for x in (n.get("ops") or [])}
        local_frame = 0
        for chunk in n["chunks"]:
            arr = json.loads((common / "story" / chunk["file"]).read_text(encoding="utf-8"))
            cur_bg = None
            cur_sprites = []
            for fr in arr:
                if "b" in fr:
                    cur_bg = fr.get("b") or None
                if "p" in fr:
                    cur_sprites = [get_sprite(it) for it in (fr.get("p") or [])]
                pic = get_picture(cur_bg, cur_sprites)
                text = norm_text(fr.get("t", ""))
                off = len(codes) - text_base
                codes.extend(code_of[c] for c in text)
                codes.append(0)
                spk = fr.get("s") or ""
                frame_records.append(FRAME_FMT.pack(
                    off, len(text), pic, speaker_ids.get(spk, 0),
                    1 if local_frame in op_indices else 0, 0
                ))
                local_frame += 1
        frame_count = len(frame_records) - frame_first
        node_meta.append(NODE_FMT.pack(
            string_offsets[nid], frame_first, frame_count, text_base,
            edge_first, edge_count, choice_first, choice_count,
            set_first, set_count, complete_first, complete_count,
            node_chapter.get(nid, 0xFFFF), route_prefix_to_idx.get(nid.split("_")[0], 0),
            ending_map.get(nid, 0xFFFF), 0, 0,
        ))
        label = n.get("chapter") or n.get("title") or nid
        node_label_rows.append(NODE_LABEL_FMT.pack(string_offsets.get(label, string_offsets[nid])))

    gallery_tab_rows = []
    gallery_group_rows = []
    gallery_item_rows = []
    for tab_idx, tab in enumerate(gallery_tabs):
        first_group = len(gallery_group_rows)
        for grp in tab.get("groups", []):
            first_item = len(gallery_item_rows)
            for i, item in enumerate(grp.get("items", [])):
                img_idx = img_index.get(item["src"], 0xFFFF)
                label_off = string_offsets.get("差分 %d" % (i + 1), 0)
                gallery_item_rows.append(GALLERY_ITEM_FMT.pack(img_idx, label_off))
            gallery_group_rows.append(GALLERY_GROUP_FMT.pack(
                string_offsets.get(grp.get("label", ""), 0),
                first_item, len(grp.get("items", [])), tab_idx, 0,
            ))
        gallery_tab_rows.append(GALLERY_TAB_FMT.pack(
            string_offsets.get(tab.get("label", ""), 0),
            first_group, len(tab.get("groups", [])),
        ))

    memory_rows = []
    char_order = {"hiy": 0, "kan": 1, "asu": 2, "shi": 3}
    for m in memory_nodes:
        memory_rows.append(MEMORY_FMT.pack(
            string_offsets.get(m.get("id", ""), 0),
            string_offsets.get(m.get("title", ""), 0),
            string_offsets.get(m.get("char", ""), 0),
            node_index[m["node"]],
            char_order.get(m.get("charId", ""), 0), 0,
        ))

    audio_tracks = encode_audio(common, profile["audio_rate"])
    audio_rows = []
    for tr in audio_tracks:
        off = len(blob)
        blob += tr["adpcm"]
        audio_rows.append(AUDIO_FMT.pack(off, len(tr["adpcm"]), tr["rate"], 1, tr["kind"]))

    op_first = img_index[op_paths[0]]
    op_rows = OP_FMT.pack(op_first, len(selected_op), max(1, int(round(profile["op_fps"]))), opening["duration_ms"])
    opcues = bytearray()
    for local_idx, (tm, fidx) in enumerate(selected_op):
        opcues += OPCUE_FMT.pack(tm, local_idx, 0)

    title_img = img_index[title_rel]
    ui_rows = UI_FMT.pack(title_img, 0, 0, 0, 0, 0, 0, 0)

    chartab_bytes = bytearray(struct.pack("<" + "H" * len(chartab), *[ord(c) for c in chartab])) if chartab else bytearray()
    text_packed = bytearray((len(codes) * 3 + 1) // 2)
    for i, c in enumerate(codes):
        if i & 1:
            base = (i - 1) * 3 // 2
            text_packed[base + 1] |= (c >> 8) & 0x0F
            text_packed[base + 2] = c & 0xFF
        else:
            base = i * 3 // 2
            text_packed[base] = (c >> 4) & 0xFF
            text_packed[base + 1] = (c & 0x0F) << 4

    img_rows = bytearray()
    for im in image_records:
        img_rows += IMAGE_FMT.pack(
            im["off"], im["len"], im["mask_off"], im["mask_len"],
            im["w"], im["h"], im["kind"], im["flags"], 0,
        )

    speaker_bytes = bytearray()
    for off in speaker_offsets:
        speaker_bytes += struct.pack("<I", off)

    sections = {
        "META": bytearray(META_FMT.size),
        "CHARTAB": chartab_bytes,
        "TEXT": text_packed,
        "NODE": bytearray(b"".join(node_meta)),
        "FRAME": bytearray(b"".join(frame_records)),
        "PICTURE": bytearray(b"".join(picture_records)),
        "SPRITE": bytearray(b"".join(sprite_records)),
        "EDGE": bytearray(b"".join(edge_rows)),
        "COND": bytearray(b"".join(cond_rows)),
        "CHOICE": bytearray(b"".join(choice_rows)),
        "SET": bytearray(b"".join(set_rows)),
        "FLAG": bytearray(b"".join(flag_records)),
        "CHAPTER": bytearray(b"".join(chapter_rows)),
        "ROUTE": bytearray(b"".join(route_rows)),
        "ENDING": bytearray(b"".join(ending_rows)),
        "GALLERY_TAB": bytearray(b"".join(gallery_tab_rows)),
        "GALLERY_GROUP": bytearray(b"".join(gallery_group_rows)),
        "GALLERY_ITEM": bytearray(b"".join(gallery_item_rows)),
        "MEMORY": bytearray(b"".join(memory_rows)),
        "SPEAKER": bytearray(speaker_bytes),
        "IMAGE": bytearray(img_rows),
        "BLOB": bytearray(blob),
        "AUDIO": bytearray(b"".join(audio_rows)),
        "UI": bytearray(ui_rows),
        "OP": bytearray(op_rows),
        "OPCUE": bytearray(opcues),
        "NODE_LABEL": bytearray(b"".join(node_label_rows)),
    }
    meta_values = [
        len(selected_ids), len(frame_records), len(picture_records),
        len(sprite_records), len(edge_rows), len(cond_rows), len(choice_rows),
        len(set_rows), len(flag_names), len(chapter_rows), len(route_rows),
        len(ending_rows), len(gallery_tab_rows), len(gallery_group_rows),
        len(gallery_item_rows), len(memory_rows), len(speakers),
        len(image_records), len(codes), len(chartab), len(audio_rows),
        node_index.get(graph.get("initial", ""), 0),
    ]
    sections["META"] = bytearray(META_FMT.pack(*meta_values))

    counts = {
        "META": 1, "CHARTAB": len(chartab), "TEXT": len(codes),
        "NODE": len(selected_ids), "FRAME": len(frame_records),
        "PICTURE": len(picture_records), "SPRITE": len(sprite_records),
        "EDGE": len(edge_rows), "COND": len(cond_rows), "CHOICE": len(choice_rows),
        "SET": len(set_rows), "FLAG": len(flag_names),
        "CHAPTER": len(chapter_rows), "ROUTE": len(route_rows),
        "ENDING": len(ending_rows), "GALLERY_TAB": len(gallery_tab_rows),
        "GALLERY_GROUP": len(gallery_group_rows), "GALLERY_ITEM": len(gallery_item_rows),
        "MEMORY": len(memory_rows), "SPEAKER": len(speakers),
        "IMAGE": len(image_records), "BLOB": 0, "AUDIO": len(audio_rows),
        "UI": 1, "OP": 1, "OPCUE": len(selected_op),
        "NODE_LABEL": len(node_label_rows),
    }

    offset = HEADER.size + SECTION.size * SEC_COUNT
    payloads = []
    for name in SEC_NAMES:
        offset = (offset + 3) & ~3
        payload = bytes(sections[name])
        payloads.append((SEC[name], offset, counts[name], len(payload), payload))
        offset += len(payload)
    total = offset
    out = bytearray(total)
    HEADER.pack_into(out, 0, MAGIC, VERSION, total, SEC_COUNT, 0)
    for i, (typ, off, count, size, payload) in enumerate(payloads):
        SECTION.pack_into(out, HEADER.size + i * SECTION.size, typ, 0, off, count, size)
        out[off:off + size] = payload

    op_bytes = sum(im["len"] + im["mask_len"] for im in image_records if im["kind"] == IMG_OP)
    manifest = dict(
        profile=profile,
        body_mask_threshold=BODY_MASK_THRESHOLD,
        body_bleed_rounds=BODY_BLEED_ROUNDS,
        scope_routes=scope_routes or [],
        selected_nodes=len(selected_ids),
        all_nodes=all_node_count,
        counts=counts,
        section_sizes={name: len(sections[name]) for name in SEC_NAMES},
        image_bytes_by_kind={str(k): v for k, v in sorted(image_bytes_by_kind.items())},
        image_count_by_kind={str(k): v for k, v in sorted(image_count_by_kind.items())},
        image_total_bytes=len(blob),
        audio_tracks=[{k: v for k, v in tr.items() if k != "adpcm"} | {"bytes": len(tr["adpcm"])} for tr in audio_tracks],
        op_frames=len(selected_op),
        op_bytes=op_bytes,
        title_image=title_img,
        total_bytes=total,
        sha256=hashlib.sha256(out).hexdigest(),
    )
    return bytes(out), manifest


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--source", type=Path, default=DEFAULT_SOURCE)
    ap.add_argument("--profile", choices=sorted(PROFILES), default="a240")
    ap.add_argument("--out", type=Path, required=True)
    ap.add_argument("--manifest", type=Path)
    ap.add_argument("--art-w", type=int)
    ap.add_argument("--art-h", type=int)
    ap.add_argument("--art-q", type=int)
    ap.add_argument("--sprite-q", type=int)
    ap.add_argument("--sprite-subsampling", type=int, choices=[0, 1, 2])
    ap.add_argument("--face-alpha-bits", type=int, choices=[0, 2, 3, 4, 5, 6, 7, 8])
    ap.add_argument("--title-w", type=int)
    ap.add_argument("--title-h", type=int)
    ap.add_argument("--title-q", type=int)
    ap.add_argument("--op-w", type=int)
    ap.add_argument("--op-h", type=int)
    ap.add_argument("--op-q", type=int)
    ap.add_argument("--op-fps", type=int)
    ap.add_argument("--audio-rate", type=int)
    ap.add_argument("--routes", default="", help="comma-separated node prefixes (com,hiy,kan,asu,shi)")
    ap.add_argument("--gallery-mode", choices=["all","routes","none"], default=None)
    args = ap.parse_args()
    profile = dict(PROFILES[args.profile])
    for key in ("art_w", "art_h", "art_q", "sprite_q", "sprite_subsampling",
                "face_alpha_bits", "title_w", "title_h", "title_q",
                "op_w", "op_h", "op_q", "op_fps", "audio_rate"):
        val = getattr(args, key)
        if val is not None:
            profile[key] = val
    scope_routes = [x.strip() for x in args.routes.split(",") if x.strip()] or None
    gallery_mode = args.gallery_mode or ("routes" if scope_routes else "all")
    data, manifest = encode_scope(args.source, profile, scope_routes, gallery_mode)
    args.out.parent.mkdir(parents=True, exist_ok=True)
    args.out.write_bytes(data)
    if args.manifest:
        args.manifest.parent.mkdir(parents=True, exist_ok=True)
        args.manifest.write_text(json.dumps(manifest, ensure_ascii=False, indent=2), encoding="utf-8")
    print(json.dumps({k: manifest[k] for k in ("selected_nodes", "counts", "image_total_bytes", "audio_tracks", "op_frames", "total_bytes", "sha256")}, ensure_ascii=False))


if __name__ == "__main__":
    main()
