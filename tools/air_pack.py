#!/usr/bin/env python3
"""Build the AIR resource pack for FoloToy AI Passport.

Source: xuanyide01/air-rw5 at the pinned commit recorded in build/air_source.json.
The source is expected next to the worktree at build/upstream-air (git clone).

The pack is read directly from flash by main/air/air_pack.c. Text is stored as
12-bit chartab indexes, frames carry node-local text offsets, and pictures are
deduplicated art states (background + up to two scaled sprites).
"""
from __future__ import annotations

import argparse
import hashlib
import io
import json
import math
import re
import struct
import subprocess
import sys
from bisect import bisect_right
from collections import OrderedDict
from pathlib import Path

from PIL import Image, ImageOps

ROOT = Path(__file__).resolve().parent.parent
MAGIC = b"AIRPK01\0"
VERSION = 1
HEADER = struct.Struct("<8sIIHH")
SECTION = struct.Struct("<HHIII")
STAGE_W, STAGE_H = 320, 180
UPSTREAM_W = 432.0

SEC = {
    "META": 0, "CHARTAB": 1, "TEXT": 2, "NODE": 3, "FRAME": 4, "PICTURE": 5,
    "EDGE": 6, "COND": 7, "CHOICE": 8, "SET": 9, "FLAG": 10, "CHAPTER": 11,
    "ROUTE": 12, "ENDING": 13, "GALLERY_GROUP": 14, "GALLERY_ITEM": 15,
    "SPEAKER": 16, "DATE": 17, "IMAGE": 18, "BLOB": 19, "AUDIO": 20, "UI": 21,
    "OP": 22, "OPCUE": 23,
}
SEC_COUNT = 24

CLEAR_BITS = {"dreamClear": 1, "summerClear": 2, "airClear": 4, "soraClear": 8}
ROUTE_NAMES = ["Dream", "Summer", "Air", "初空之章"]
ROUTE_UNLOCK = [0, 1, 2, 4]

NODE_FMT = struct.Struct("<IIHIHHHHHHHHHBB")
FRAME_FMT = struct.Struct("<HHHBBBB")
PICTURE_FMT = struct.Struct("<HBB" + "h h H H B B" * 2)
EDGE_FMT = struct.Struct("<HBBHH")
COND_FMT = struct.Struct("<BBh")
CHOICE_FMT = struct.Struct("<HHBBHBBHI")
SET_FMT = struct.Struct("<BBBB")
FLAG_FMT = struct.Struct("<IBBH")
CHAPTER_FMT = struct.Struct("<IHBB")
ROUTE_FMT = struct.Struct("<IHBB")
ENDING_FMT = struct.Struct("<IIHBB")
GALLERY_GROUP_FMT = struct.Struct("<IHBB")
GALLERY_ITEM_FMT = struct.Struct("<HH")
IMAGE_FMT = struct.Struct("<IIIIHHBBH")
AUDIO_FMT = struct.Struct("<IIHBB")
OP_FMT = struct.Struct("<IHHI")
META_FMT = struct.Struct("<18I")


def fail(msg: str) -> None:
    raise SystemExit(msg)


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


def jpeg_bytes(im: Image.Image, quality: int) -> bytes:
    b = io.BytesIO()
    im.save(b, "JPEG", quality=quality, optimize=True, progressive=False, subsampling=2)
    return b.getvalue()


def fit_scene(path: Path, quality: int, canvas=(STAGE_W, STAGE_H)) -> tuple[bytes, int, int]:
    with Image.open(path) as src:
        im = src.convert("RGB")
    im.thumbnail(canvas, Image.LANCZOS)
    out = Image.new("RGB", canvas, (0, 0, 0))
    out.paste(im, ((canvas[0] - im.width) // 2, (canvas[1] - im.height) // 2))
    return jpeg_bytes(out, quality), canvas[0], canvas[1]


def encode_sprite(path: Path, scale: float, quality: int) -> tuple[bytes, bytes, int, int]:
    with Image.open(path) as src:
        im = src.convert("RGBA")
    w = max(1, round(im.width * scale))
    h = max(1, round(im.height * scale))
    im = im.resize((w, h), Image.LANCZOS)
    alpha = im.getchannel("A").point(lambda a: 255 if a >= 96 else 0)
    rgb = Image.new("RGB", (w, h), (0, 0, 0))
    rgb.paste(im, mask=im.getchannel("A"))
    return jpeg_bytes(rgb, quality), rle_mask(alpha), w, h


def fit_cover(path: Path, size: tuple[int, int], quality: int) -> tuple[bytes, int, int]:
    with Image.open(path) as src:
        im = src.convert("RGB")
    im = ImageOps.fit(im, size, method=Image.LANCZOS, centering=(0.5, 0.5))
    return jpeg_bytes(im, quality), size[0], size[1]


def opening_selection(src: Path, fps: float):
    duration = 188560
    if fps <= 0:
        return duration, []
    text = (src / "src/common/opening.js").read_text(encoding="utf-8")
    m = re.search(r"export const OPENING_CUES = (\[.*?\]);", text, re.S)
    if not m:
        fail("opening cues missing")
    cues = json.loads(m.group(1))
    times = [c[0] for c in cues]
    n = math.ceil(duration * fps / 1000.0)
    selected = []
    last = -1
    for i in range(n):
        t = round(i * 1000.0 / fps)
        if t > duration - 1:
            break
        ci = bisect_right(times, t) - 1
        if ci < 0:
            ci = 0
        k = cues[ci][1]
        if k != last:
            selected.append((k, max(0, int(cues[ci][0]))))
            last = k
    return duration, selected


def opening_path(k: int) -> str:
    return f"/common/opening/{k // 48:02d}/{k % 48:02d}.jpg"


def parse_when(when, var_id, errors):
    if not when:
        return [], False
    if not isinstance(when, list) or len(when) != 2:
        errors.append(f"bad when {when!r}")
        return [], False
    expr, negate = when
    conds = []
    for part in str(expr).split("&&"):
        part = part.strip()
        m = re.fullmatch(r"([A-Za-z_]\w*)\s*(==|!=)\s*(-?\d+)", part)
        if not m:
            errors.append(f"unsupported condition {part!r}")
            continue
        name, op, value = m.group(1), m.group(2), int(m.group(3))
        if name not in var_id:
            var_id[name] = len(var_id)
        conds.append((var_id[name], 0 if op == "==" else 1, value))
    return conds, bool(negate)


def parse_value(value, var_id, errors):
    if isinstance(value, bool):
        return int(value), 0
    if isinstance(value, int):
        if not 0 <= value <= 127:
            errors.append(f"set value out of range {value}")
        return value, 0
    if isinstance(value, str) and value.startswith("@"):
        name = value[1:]
        if name not in var_id:
            var_id[name] = len(var_id)
        return var_id[name], 0x80
    errors.append(f"unsupported set value {value!r}")
    return 0, 0


class TextPool:
    def __init__(self):
        self.chars = set()
        self.strings = []
        self.ids = {}

    def intern(self, s: str) -> int:
        if s is None:
            s = ""
        if s not in self.ids:
            self.ids[s] = len(self.strings)
            self.strings.append(s)
            self.chars.update(s)
        return self.ids[s]

    def add(self, s: str) -> None:
        self.chars.update(s or "")


def main() -> None:
    ap = argparse.ArgumentParser()
    ap.add_argument("--source", default=str(ROOT / "build/upstream-air"))
    ap.add_argument("--out", default=str(ROOT / "main/air_data/air_pack.bin"))
    ap.add_argument("--manifest", default=str(ROOT / "build/air_manifest.json"))
    ap.add_argument("--art-quality", type=int, default=40)
    ap.add_argument("--sprite-scale", type=float, default=0.45)
    ap.add_argument("--sprite-quality", type=int, default=55)
    ap.add_argument("--ui-quality", type=int, default=62)
    ap.add_argument("--audio-rate", type=int, default=6000)
    ap.add_argument("--no-audio", action="store_true")
    ap.add_argument("--cg-full-quality", type=int, default=32)
    ap.add_argument("--op-fps", type=float, default=2.0)
    ap.add_argument("--op-width", type=int, default=240)
    ap.add_argument("--op-height", type=int, default=135)
    ap.add_argument("--op-quality", type=int, default=20)
    args = ap.parse_args()

    src = Path(args.source)
    graph_path = src / "src/common/graph.js"
    if not graph_path.exists():
        fail(f"missing {graph_path}; clone xuanyide01/air-rw5 first")
    graph_text = graph_path.read_text(encoding="utf-8").strip()
    if not graph_text.startswith("export const graph = "):
        fail("unexpected graph.js")
    graph = json.loads(graph_text[len("export const graph = "):].removesuffix(";"))
    nodes_by_id = graph["nodes"]
    node_ids = list(nodes_by_id.keys())
    node_index = {name: i for i, name in enumerate(node_ids)}
    source_sha = subprocess.run(["git", "-C", str(src), "rev-parse", "HEAD"], capture_output=True,
                                text=True, check=True).stdout.strip()

    errors: list[str] = []
    var_id: dict[str, int] = {}
    for name in CLEAR_BITS:
        var_id[name] = len(var_id)

    # Parse frames and collect picture states.
    node_frames: list[list[dict]] = []
    picture_keys: OrderedDict[tuple, int] = OrderedDict()
    picture_states: list[dict] = []
    image_paths: set[str] = set()
    all_frames = 0
    for name in node_ids:
        node = nodes_by_id[name]
        frames = []
        for chunk in node.get("chunks", []):
            path = src / "src/common/story" / chunk["file"]
            arr = json.loads(path.read_text(encoding="utf-8"))
            frames.extend(arr)
        cur_b = None
        cur_p = []
        normalised = []
        for idx, fr in enumerate(frames):
            if "b" in fr:
                cur_b = fr["b"]
            if "p" in fr:
                cur_p = fr["p"] or []
            if cur_b:
                image_paths.add(cur_b)
            for sp in cur_p:
                image_paths.add(sp[0])
            key = (cur_b, tuple((s[0], int(s[3]), int(s[4]), int(s[1]), int(s[2]), int(s[5]),
                                 float(s[6])) for s in cur_p))
            if key not in picture_keys:
                picture_keys[key] = len(picture_states)
                picture_states.append({"bg": cur_b, "sprites": [list(s) for s in cur_p]})
            flags = 1 if idx in node.get("ops", []) else 0
            normalised.append({
                "text": fr.get("t", "") or "",
                "speaker": fr.get("s", "") or "",
                "date": fr.get("d", "") or "",
                "picture": picture_keys[key],
                "flags": flags,
            })
        node_frames.append(normalised)
        all_frames += len(normalised)

    # Gallery: all variants become images.  Group labels are generated.
    gallery = json.loads((src / "src/common/gallery.txt").read_text(encoding="utf-8"))
    gallery_tabs = gallery.get("tabs", [])
    gallery_groups = []
    gallery_items = []
    for tab_idx, tab in enumerate(gallery_tabs):
        for gidx, group in enumerate(tab.get("groups", [])):
            variants = group.get("variants", [])
            label = f"{tab.get('title', tab.get('id', ''))} {gidx + 1:02d}"
            first = len(gallery_items)
            for vidx, path in enumerate(variants):
                image_paths.add(path)
                gallery_items.append({"path": path, "label": f"差分 {vidx + 1}"})
            gallery_groups.append({"label": label, "first": first, "count": len(variants),
                                   "tab": tab_idx})

    # UI images (title stage art and OP poster).
    ui_paths = [
        "/common/ui/title1a.jpg", "/common/ui/title2a.jpg",
        "/common/ui/title3a.jpg", "/common/ui/title4a.jpg",
        "/common/ui/title-lower-bg.jpg",
    ]
    for p in ui_paths:
        if not (src / "src" / p.lstrip("/")).exists():
            fail(f"missing UI image {p}")
        image_paths.add(p)
    op_poster = "/common/opening/00/00.jpg"
    if (src / "src" / op_poster.lstrip("/")).exists():
        image_paths.add(op_poster)

    # Opening frame selection (default 2 fps, 240x135 q20).
    op_duration, op_selection = opening_selection(src, args.op_fps)
    if op_selection and op_selection[0][1] != 0:
        op_selection[0] = (op_selection[0][0], 0)
    op_paths = [opening_path(k) for k, _ in op_selection]
    for pth in op_paths:
        if not (src / "src" / pth.lstrip("/")).exists():
            fail(f"missing OP frame {pth}")
        image_paths.add(pth)
    missing = [p for p in image_paths if not (src / "src" / p.lstrip("/")).exists()]
    if missing:
        fail(f"missing {len(missing)} image paths: {missing[:8]}")

    cg_paths = {pth for pth in image_paths if "/images/cg/" in pth}
    cg_dims = {}
    for pth in sorted(cg_paths):
        with Image.open(src / "src" / pth.lstrip("/")) as im:
            cg_dims[pth] = im.size
    cg_full = args.cg_full_quality > 0

    records = []
    op_set = set(op_paths)
    for path in sorted(p for p in image_paths if p not in op_set):
        if "/images/cg/" in path:
            special = cg_dims[path] != (381, 286)
            if cg_full:
                if special:
                    records.append({"key": path + "#stage", "path": path, "kind": 0,
                                    "w": STAGE_W, "h": STAGE_H, "quality": args.art_quality})
                records.append({"key": path + "#full", "path": path, "kind": 3,
                                "w": 320, "h": 240, "quality": args.cg_full_quality})
            else:
                records.append({"key": path, "path": path, "kind": 0,
                                "w": STAGE_W, "h": STAGE_H, "quality": args.art_quality})
        elif "/images/sp/" in path:
            records.append({"key": path, "path": path, "kind": 1,
                            "w": 0, "h": 0, "quality": args.sprite_quality})
        else:
            kind = 2 if path.startswith("/common/ui/") else 0
            quality = args.ui_quality if kind == 2 else args.art_quality
            records.append({"key": path, "path": path, "kind": kind,
                            "w": STAGE_W, "h": STAGE_H, "quality": quality})
    op_first_image = len(records)
    for k, cue in op_selection:
        path = opening_path(k)
        records.append({"key": path + "#op", "path": path, "kind": 4,
                        "w": args.op_width, "h": args.op_height,
                        "quality": args.op_quality, "cue": cue})
    image_index_by_key = {r["key"]: i for i, r in enumerate(records)}

    def story_key(path):
        if path in cg_paths and cg_full:
            return path + ("#full" if cg_dims[path] == (381, 286) else "#stage")
        return path

    def gallery_key(path):
        if path in cg_paths and cg_full:
            return path + "#full"
        return path

    blob = bytearray()
    images = []

    def add_image_blob(data: bytes) -> tuple[int, int]:
        off = len(blob)
        blob.extend(data)
        return off, len(data)

    for rec in records:
        pth = src / "src" / rec["path"].lstrip("/")
        if rec["kind"] == 1:
            jpeg, mask, w, h = encode_sprite(pth, args.sprite_scale, args.sprite_quality)
            off, ln = add_image_blob(jpeg)
            moff, mlen = add_image_blob(mask)
        else:
            if rec["kind"] == 3:
                jpeg, w, h = fit_cover(pth, (320, 240), rec["quality"])
            elif rec["kind"] == 4:
                jpeg, w, h = fit_cover(pth, (args.op_width, args.op_height), rec["quality"])
            else:
                jpeg, w, h = fit_scene(pth, rec["quality"], (STAGE_W, STAGE_H))
            off, ln = add_image_blob(jpeg)
            moff, mlen = 0, 0
        images.append({"key": rec["key"], "path": rec["path"], "kind": rec["kind"],
                       "off": off, "len": ln, "mask_off": moff, "mask_len": mlen,
                       "w": w, "h": h})
    while len(blob) % 4:
        blob.append(0)

    picture_records = []
    for state in picture_states:
        bg = image_index_by_key[story_key(state["bg"])] + 1 if state["bg"] else 0
        sp = []
        for spr in state["sprites"]:
            sx = round(int(spr[3]) * STAGE_W / UPSTREAM_W)
            sy = round(int(spr[4]) * STAGE_H / 243.0)
            sw = max(1, round(int(spr[1]) * STAGE_W / UPSTREAM_W))
            sh = max(1, round(int(spr[2]) * STAGE_H / 243.0))
            opacity = max(0, min(255, round(float(spr[6]) * 255)))
            sp.append((image_index_by_key[spr[0]], sx, sy, sw, sh, opacity))
        picture_records.append((bg, len(sp), sp))

    # Text pool.  Global strings are interned; node dialogue uses node-local streams.
    pool = TextPool()
    speaker_table = []
    speaker_ids = {}
    date_table = []
    date_ids = {}
    for frames in node_frames:
        for fr in frames:
            if fr["speaker"] and fr["speaker"] not in speaker_ids:
                speaker_ids[fr["speaker"]] = len(speaker_table) + 1
                speaker_table.append(fr["speaker"])
                pool.intern(fr["speaker"])
            if fr["date"] and fr["date"] not in date_ids:
                date_ids[fr["date"]] = len(date_table) + 1
                date_table.append(fr["date"])
                pool.intern(fr["date"])
            pool.add(fr["text"])

    # Node ids and all metadata strings into the pool.
    node_id_off = [pool.intern(n) for n in node_ids]
    chapter_records = []
    scene_to_chapter = {}
    for cidx, ch in enumerate(graph.get("chapters", [])):
        scene_to_chapter[ch["scene"]] = cidx
        chapter_records.append({"title": ch["title"], "node": ch["node"], "route": ch["route"]})
        pool.intern(ch["title"])
    route_records = []
    for ridx, route in enumerate(graph.get("routes", [])):
        route_records.append({"title": route["title"], "entry": route["entry"],
                              "unlock": ROUTE_UNLOCK[ridx] if ridx < len(ROUTE_UNLOCK) else 0})
        pool.intern(route["title"])
    ending_records = []
    ending_index = {}
    for eidx, ending in enumerate(graph.get("endings", [])):
        ending_index[ending["id"]] = eidx
        body = f"{ending.get('route', '')} · 结局"
        ending_records.append({"title": ending["title"], "body": body, "node": ending["node"],
                               "route": ending.get("route", "")})
        pool.intern(ending["title"])
        pool.intern(body)

    # Choices, edges, sets and completion flags.
    edge_records = []
    cond_records = []
    choice_records = []
    choice_texts = []
    set_records = []
    node_meta = []
    for name in node_ids:
        node = nodes_by_id[name]
        edge_first = len(edge_records)
        for edge in node.get("next", []):
            conds, negate = parse_when(edge.get("when"), var_id, errors)
            cfirst = len(cond_records)
            cond_records.extend(conds)
            to = node_index.get(edge["to"], 0xFFFF)
            if edge["to"] != "@end" and to == 0xFFFF:
                errors.append(f"unknown edge target {edge['to']}")
            edge_records.append((to, negate, len(conds), cfirst))
        choice_first = len(choice_records)
        for ch in node.get("choices", []):
            conds, negate = parse_when(ch.get("when"), var_id, errors)
            cfirst = len(cond_records)
            cond_records.extend(conds)
            text = ch.get("text", "") or ""
            choice_texts.append(text)
            pool.intern(text)
            to = node_index.get(ch["to"], 0xFFFF)
            if ch["to"] != "@end" and to == 0xFFFF:
                errors.append(f"unknown choice target {ch['to']}")
            effect = ch.get("effect")
            if effect:
                value, flags = parse_value(effect[1], var_id, errors)
                if effect[0] not in var_id:
                    var_id[effect[0]] = len(var_id)
                evar = var_id[effect[0]]
            else:
                evar, value, flags = 0xFF, 0, 0
            choice_records.append((0, to, negate, len(conds), cfirst, evar, value, flags))
        set_first = len(set_records)
        for key, value in node.get("sets", []):
            if key not in var_id:
                var_id[key] = len(var_id)
            v, flags = parse_value(value, var_id, errors)
            set_records.append((var_id[key], v, flags, 0))
        complete_first = len(set_records)
        for key in node.get("complete", []):
            if key not in var_id:
                var_id[key] = len(var_id)
            set_records.append((var_id[key], 1, 0, 0))
        scene = name.split("_")[0]
        cidx = scene_to_chapter.get(scene, 0)
        route = chapter_records[cidx]["route"] if chapter_records else "Dream"
        route_idx = ROUTE_NAMES.index(route) if route in ROUTE_NAMES else 0
        ending = ending_index.get(node.get("ending")) if node.get("ending") else None
        node_meta.append({
            "id_off": node_id_off[len(node_meta)],
            "frame_first": sum(len(x) for x in node_frames[:len(node_meta)]),
            "frame_count": len(node_frames[len(node_meta)]),
            "edge_first": edge_first, "edge_count": len(edge_records) - edge_first,
            "choice_first": choice_first, "choice_count": len(choice_records) - choice_first,
            "set_first": set_first, "set_count": complete_first - set_first,
            "complete_first": complete_first,
            "complete_count": len(set_records) - complete_first,
            "chapter": cidx, "route": route_idx,
            "ending": ending if ending is not None else 0xFF,
        })

    if len(var_id) > 160:
        errors.append(f"too many flags {len(var_id)}")
    if errors:
        fail("\n".join(errors[:20]))

    # Intern every metadata string before building offsets.
    for name in var_id:
        pool.intern(name)
    for group in gallery_groups:
        pool.intern(group["label"])
    for item in gallery_items:
        pool.intern(item["label"])

    # Build chartab, then encode all strings and node streams.
    chartab = sorted(pool.chars)
    if len(chartab) > 4095:
        fail(f"chartab too large: {len(chartab)}")
    code_of = {ch: i + 1 for i, ch in enumerate(chartab)}
    codes = []

    def add_string(s: str) -> int:
        off = len(codes)
        codes.extend(code_of[c] for c in s)
        codes.append(0)
        return off

    string_offsets = [add_string(s) for s in pool.strings]
    # Node dialogue streams.
    node_text_base = []
    frame_records = []
    for nidx, frames in enumerate(node_frames):
        base = len(codes)
        node_text_base.append(base)
        for fr in frames:
            text_off = len(codes) - base
            codes.extend(code_of[c] for c in fr["text"])
            codes.append(0)
            frame_records.append((text_off, len(fr["text"]), fr["picture"],
                                  speaker_ids.get(fr["speaker"], 0),
                                  date_ids.get(fr["date"], 0), fr["flags"], 0))

    # Flag table (var ids are assigned in discovery order; make room for late ids).
    if len(var_id) > 160:
        fail("flag overflow")
    flag_records = [None] * len(var_id)
    for name, vid in var_id.items():
        flag_records[vid] = (string_offsets[pool.ids[name]], 0, CLEAR_BITS.get(name, 0), 0)
    if any(x is None for x in flag_records):
        fail("flag hole")

    # Serialize sections.
    sec = {k: bytearray() for k in SEC}
    sec["META"] = bytearray(META_FMT.size)
    sec["CHARTAB"] = bytearray(struct.pack("<" + "H" * len(chartab), *[ord(c) for c in chartab]))
    packed = bytearray((len(codes) * 3 + 1) // 2)
    for i, c in enumerate(codes):
        if i & 1:
            base = (i - 1) * 3 // 2
            packed[base + 1] |= (c >> 8) & 0x0F
            packed[base + 2] = c & 0xFF
        else:
            base = i * 3 // 2
            packed[base] = (c >> 4) & 0xFF
            packed[base + 1] = (c & 0x0F) << 4
    sec["TEXT"] = packed
    # NODE id_off values are TextPool string IDs at this point. The engine
    # treats id_off as a TEXT code offset, so convert them before serializing.
    for rec in node_meta:
        rec["id_off"] = string_offsets[rec["id_off"]]
    for rec in node_meta:
        sec["NODE"] += NODE_FMT.pack(rec["id_off"], rec["frame_first"], rec["frame_count"],
                                     node_text_base[len(sec["NODE"]) // NODE_FMT.size],
                                     rec["edge_first"], rec["edge_count"], rec["choice_first"],
                                     rec["choice_count"], rec["set_first"], rec["set_count"],
                                     rec["complete_first"], rec["complete_count"],
                                     rec["chapter"], rec["route"], rec["ending"])
    for rec in frame_records:
        sec["FRAME"] += FRAME_FMT.pack(*rec)
    for bg, count, sp in picture_records:
        body = struct.pack("<HBB", bg, count, 0)
        for i in range(2):
            if i < len(sp):
                body += struct.pack("<HhhHHBB", sp[i][0], sp[i][1], sp[i][2], sp[i][3],
                                    sp[i][4], sp[i][5], 0)
            else:
                body += b"\0" * 12
        sec["PICTURE"] += body
    for rec in edge_records:
        sec["EDGE"] += EDGE_FMT.pack(rec[0], rec[1], rec[2], rec[3], 0)
    for rec in cond_records:
        sec["COND"] += COND_FMT.pack(*rec)
    for i, rec in enumerate(choice_records):
        text_off = string_offsets[pool.ids[choice_texts[i]]]
        sec["CHOICE"] += CHOICE_FMT.pack(text_off, rec[1], rec[2], rec[3], rec[4], rec[5], rec[6], rec[7], 0)
    for rec in set_records:
        sec["SET"] += SET_FMT.pack(*rec)
    for rec in flag_records:
        sec["FLAG"] += FLAG_FMT.pack(*rec)
    for cidx, ch in enumerate(chapter_records):
        sec["CHAPTER"] += CHAPTER_FMT.pack(string_offsets[pool.ids[ch["title"]]],
                                            node_index[ch["node"]], ROUTE_NAMES.index(ch["route"])
                                            if ch["route"] in ROUTE_NAMES else 0, 0)
    for route in route_records:
        sec["ROUTE"] += ROUTE_FMT.pack(string_offsets[pool.ids[route["title"]]],
                                        node_index[route["entry"]], route["unlock"], 0)
    for ending in ending_records:
        sec["ENDING"] += ENDING_FMT.pack(string_offsets[pool.ids[ending["title"]]],
                                          string_offsets[pool.ids[ending["body"]]],
                                          node_index[ending["node"]],
                                          ROUTE_NAMES.index(ending["route"])
                                          if ending["route"] in ROUTE_NAMES else 0, 0)
    for group in gallery_groups:
        sec["GALLERY_GROUP"] += GALLERY_GROUP_FMT.pack(string_offsets[pool.ids[group["label"]]],
                                                        group["first"], group["count"], group["tab"])
    for item in gallery_items:
        sec["GALLERY_ITEM"] += GALLERY_ITEM_FMT.pack(image_index_by_key[gallery_key(item["path"])],
                                                      string_offsets[pool.ids[item["label"]]])
    for s in speaker_table:
        sec["SPEAKER"] += struct.pack("<I", string_offsets[pool.ids[s]])
    for s in date_table:
        sec["DATE"] += struct.pack("<I", string_offsets[pool.ids[s]])
    for im in images:
        sec["IMAGE"] += IMAGE_FMT.pack(im["off"], im["len"], im["mask_off"], im["mask_len"],
                                        im["w"], im["h"], im["kind"], 0, 0)
    sec["BLOB"] = blob

    # Audio: IMA ADPCM, 8 kHz mono by default.
    audio_records = []
    if not args.no_audio:
        try:
            import imageio_ffmpeg
            ffmpeg = imageio_ffmpeg.get_ffmpeg_exe()
        except Exception as exc:  # pragma: no cover - tool dependency
            fail(f"audio requested but ffmpeg is unavailable: {exc}")
        for kind, rel in ((0, "title-bgm.opus"), (1, "opening-bgm.opus")):
            wav = subprocess.run([ffmpeg, "-v", "error", "-i", str(src / "src/common" / rel),
                                  "-f", "s16le", "-ac", "1", "-ar", str(args.audio_rate), "-"],
                                 capture_output=True, check=True).stdout
            samples = struct.unpack("<" + "h" * (len(wav) // 2), wav)
            adpcm = bytearray()
            step_table = [7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37,
                          41, 45, 50, 55, 60, 66, 73, 80, 88, 97, 107, 118, 130, 143, 157, 173,
                          190, 209, 230, 253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658,
                          724, 796, 876, 963, 1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066,
                          2272, 2499, 2749, 3024, 3327, 3660, 4026, 4428, 4871, 5358, 5894,
                          6484, 7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899, 15289,
                          16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767]
            index_table = [-1, -1, -1, -1, 2, 4, 6, 8, -1, -1, -1, -1, 2, 4, 6, 8]
            block = 2048
            for start in range(0, len(samples), block):
                chunk = samples[start:start + block]
                if not chunk:
                    break
                if len(chunk) < block:
                    chunk = chunk + (chunk[-1],) * (block - len(chunk))
                predictor = chunk[0]
                index = 0
                adpcm += struct.pack("<hBB", predictor, index, 0)
                nibbles = bytearray()
                for sample in chunk:
                    step = step_table[index]
                    diff = sample - predictor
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
                    adpcm.append((nibbles[i] << 4) | nibbles[i + 1])
                if len(nibbles) & 1:
                    adpcm.append(nibbles[-1] << 4)
            off = len(sec["BLOB"])
            sec["BLOB"] += adpcm
            audio_records.append((off, len(adpcm), args.audio_rate, 1, kind))

    title_paths = ["/common/ui/title1a.jpg", "/common/ui/title2a.jpg",
                   "/common/ui/title3a.jpg", "/common/ui/title4a.jpg"]
    title_idx = [image_index_by_key[p] for p in title_paths]
    op_idx = op_first_image if op_selection else image_index_by_key.get(op_poster, 0xFFFF)
    sec["UI"] = bytearray(struct.pack("<HHHHHHHH", *title_idx, op_idx, 0, 0, 0))
    if op_selection:
        sec["OP"] = bytearray(OP_FMT.pack(op_first_image, len(op_selection),
                                          max(1, round(args.op_fps)), op_duration))
        sec["OPCUE"] = bytearray(b"".join(struct.pack("<I", cue) for _, cue in op_selection))
    else:
        sec["OP"] = bytearray(OP_FMT.pack(0, 0, 0, op_duration))
        sec["OPCUE"] = bytearray()

    for rec in audio_records:
        sec["AUDIO"] += AUDIO_FMT.pack(*rec)

    # Section table and final file.
    sections = []
    offset = HEADER.size + SECTION.size * SEC_COUNT
    order = ["META", "CHARTAB", "TEXT", "NODE", "FRAME", "PICTURE", "EDGE", "COND",
             "CHOICE", "SET", "FLAG", "CHAPTER", "ROUTE", "ENDING", "GALLERY_GROUP",
             "GALLERY_ITEM", "SPEAKER", "DATE", "IMAGE", "BLOB", "AUDIO", "UI",
             "OP", "OPCUE"]
    counts = {
        "META": 1, "CHARTAB": len(chartab), "TEXT": len(codes), "NODE": len(node_ids),
        "FRAME": len(frame_records), "PICTURE": len(picture_records), "EDGE": len(edge_records),
        "COND": len(cond_records), "CHOICE": len(choice_records), "SET": len(set_records),
        "FLAG": len(var_id), "CHAPTER": len(chapter_records), "ROUTE": len(route_records),
        "ENDING": len(ending_records), "GALLERY_GROUP": len(gallery_groups),
        "GALLERY_ITEM": len(gallery_items), "SPEAKER": len(speaker_table), "DATE": len(date_table),
        "IMAGE": len(images), "BLOB": 0, "AUDIO": len(audio_records), "UI": 1,
        "OP": 1, "OPCUE": len(op_selection),
    }
    payloads = []
    for name in order:
        data = bytes(sec[name])
        offset = (offset + 3) & ~3
        payloads.append((SEC[name], offset, counts[name], len(data), data))
        offset += len(data)
    total = offset
    out = bytearray(total)
    HEADER.pack_into(out, 0, MAGIC, VERSION, total, SEC_COUNT, 0)
    for i, (typ, off, count, size, data) in enumerate(payloads):
        SECTION.pack_into(out, HEADER.size + i * SECTION.size, typ, 0, off, count, size)
        out[off:off + size] = data
    # META last so all counts are final.
    meta = META_FMT.pack(len(node_ids), len(frame_records), len(picture_records), len(edge_records),
                         len(cond_records), len(choice_records), len(set_records), len(var_id),
                         len(chapter_records), len(route_records), len(ending_records),
                         len(gallery_groups), len(gallery_items), len(images), len(codes),
                         len(chartab), len(audio_records), node_index[graph["initial"]])
    assert len(meta) == META_FMT.size
    out[payloads[0][1]:payloads[0][1] + len(meta)] = meta
    # META section count must be 1.
    SECTION.pack_into(out, HEADER.size + 0 * SECTION.size, SEC["META"], 0, payloads[0][1], 1,
                      len(meta))
    out_path = Path(args.out)
    out_path.parent.mkdir(parents=True, exist_ok=True)
    out_path.write_bytes(out)

    manifest = {
        "source": "https://github.com/xuanyide01/air-rw5",
        "source_commit": source_sha,
        "pack": str(out_path.resolve().relative_to(ROOT)).replace("\\", "/"),
        "pack_bytes": len(out),
        "pack_sha256": hashlib.sha256(out).hexdigest(),
        "nodes": len(node_ids), "frames": len(frame_records),
        "pictures": len(picture_records), "edges": len(edge_records),
        "choices": len(choice_records), "flags": len(var_id),
        "chapters": len(chapter_records), "endings": len(ending_records),
        "gallery_groups": len(gallery_groups), "gallery_items": len(gallery_items),
        "images": len(images),
        "image_payload_bytes": sum(im["len"] + im["mask_len"] for im in images),
        "text_codes": len(codes), "chartab": len(chartab),
        "audio_bytes": sum(r[1] for r in audio_records),
        "sections": {name: len(sec[name]) for name in order},
        "image_map": [{"key": im["key"], "path": im["path"], "kind": im["kind"],
                       "w": im["w"], "h": im["h"], "bytes": im["len"] + im["mask_len"]}
                      for im in images],
        "op": {"frames": len(op_selection), "duration_ms": op_duration,
                "fps": args.op_fps, "first_image": op_first_image if op_selection else 0,
                "width": args.op_width, "height": args.op_height, "quality": args.op_quality,
                "bytes": sum(im["len"] for im in images if im["kind"] == 4)},
        "cg_full": {"enabled": cg_full, "quality": args.cg_full_quality},
        "profile": {"art_quality": args.art_quality, "sprite_scale": args.sprite_scale,
                    "sprite_quality": args.sprite_quality, "audio_rate": args.audio_rate,
                    "cg_full_quality": args.cg_full_quality, "op_fps": args.op_fps,
                    "op_quality": args.op_quality},
    }
    Path(args.manifest).parent.mkdir(parents=True, exist_ok=True)
    Path(args.manifest).write_text(json.dumps(manifest, indent=2, ensure_ascii=False), encoding="utf-8")
    print(json.dumps(manifest, indent=2, ensure_ascii=False))


if __name__ == "__main__":
    main()


