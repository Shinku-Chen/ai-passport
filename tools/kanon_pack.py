#!/usr/bin/env python3
"""Builder for the Kanon AI Passport single-pack KNPK01 resource pack.

Adapted from the verified TOTONO TTPK01 builder with Kanon-specific graph semantics,
path-dependent visual deltas (inherited b/p state resolves at runtime), 5 fps OP cue
resampling (768 cue ticks mapped onto deduplicated 192x108 frames), 152 CG recall
groups, 1B-lite preview entry and 30-slot store metadata.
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
from collections import Counter, OrderedDict, defaultdict
from pathlib import Path

import numpy as np
from PIL import Image, ImageOps

DEFAULT_SRC = Path("E:/Git-Workspace/Shinku-Chen/kanon-src/src/common")
DEFAULT_STAGE1 = Path("E:/Git-Workspace/Shinku-Chen/ai-passport-deliveries/kanon-stage1-20270102/analysis")

MAGIC = b"KNPK01\0\0"
VERSION = 1
HEADER = struct.Struct("<8sIIHH")
SECTION = struct.Struct("<HHIII")
SEC_NAMES = ["META","CHARTAB","TEXT","NODE","FRAME","VISDELTA","SPRITE","EDGE","COND","CHOICE","SET","FLAG","CHAPTER","ROUTE","ENDING","GALLERY_TAB","GALLERY_GROUP","GALLERY_ITEM","MEMORY","SPEAKER","IMAGE","BLOB","AUDIO","UI","OP","OPCUE","NODE_LABEL"]
SEC = {n: i for i, n in enumerate(SEC_NAMES)}
SEC_COUNT = len(SEC_NAMES)
META_FMT = struct.Struct("<22I4H")
NODE_FMT = struct.Struct("<IIHI" + "H" * 12)
FRAME_FMT = struct.Struct("<IHHHBB")
VISDELTA_FMT = struct.Struct("<HHI")
SPRITE_FMT = struct.Struct("<HHhhhhHHBBH")
EDGE_FMT = struct.Struct("<HBBHH" + "HBBhH" * 2)
EXPR_FMT = struct.Struct("<BBh")
CHOICE_FMT = struct.Struct("<IHHBBHBBhH" + "HBBhH")
SET_FMT = struct.Struct("<HBBI")
FLAG_FMT = struct.Struct("<IBBH")
CHAPTER_FMT = struct.Struct("<IHHBB")
ROUTE_FMT = struct.Struct("<IHHHH")
ENDING_FMT = struct.Struct("<IIHHI")
GALLERY_TAB_FMT = struct.Struct("<IHH")
GALLERY_GROUP_FMT = struct.Struct("<IHHBB")
GALLERY_ITEM_FMT = struct.Struct("<HI")
MEMORY_FMT = struct.Struct("<IIIHHHH")
IMAGE_FMT = struct.Struct("<IIIIHHBBhh")
AUDIO_FMT = struct.Struct("<IIHBB")
UI_FMT = struct.Struct("<8H")
OP_FMT = struct.Struct("<IHHI")
OPCUE_FMT = struct.Struct("<IHH")
NODE_LABEL_FMT = struct.Struct("<I")

REF_W, REF_H = 432.0, 243.0
NONE16 = 0xFFFF
VIS_KEEP = 0xFFFF
VIS_CLEAR = 0xFFFE
VIS_DATE_KEEP = 0xFFFFFFFF
TARGET_END = 0xFFFF
TARGET_MISSING = 0xFFFE
IMG_SCENE = 0
IMG_BODY = 1
IMG_FACE = 2
IMG_TITLE = 3
IMG_OP = 4
SET_SET = 0
SET_ADD = 1
SET_COPY = 2
EXPR_PUSH_VAR = 0
EXPR_PUSH_NUM = 1
EXPR_EQ = 2
EXPR_NE = 3
EXPR_GE = 4
EXPR_GT = 5
EXPR_LE = 6
EXPR_LT = 7
EXPR_AND = 8
EXPR_OR = 9
EXPR_NOT = 10
CLEAR_KEYS = ["ayuClear", "nayukiClear", "makotoClear", "maiClear", "shioriClear", "sayuriClear"]
GLOBALS = set(CLEAR_KEYS) | {"v_12001", "v_12002"}


def jpeg_bytes(im: Image.Image, q: int, sub: int = 2) -> bytes:
    b = io.BytesIO()
    im.save(b, "JPEG", quality=q, optimize=True, progressive=False, subsampling=sub)
    return b.getvalue()


def varint(n: int) -> bytes:
    o = bytearray()
    while True:
        b = n & 0x7F
        n >>= 7
        if n:
            o.append(b | 0x80)
        else:
            o.append(b)
            return bytes(o)


def rle_alpha(alpha: Image.Image, bits: int) -> bytes:
    w, h = alpha.size
    maxv = (1 << bits) - 1
    raw = bytes((v * maxv + 127) // 255 for v in alpha.tobytes())
    out = bytearray()
    for y in range(h):
        row = raw[y * w:(y + 1) * w]
        vals = []
        lens = []
        prev = row[0]
        run = 1
        for v in row[1:]:
            if v == prev:
                run += 1
            else:
                vals.append(prev); lens.append(run); prev = v; run = 1
        vals.append(prev); lens.append(run)
        out += varint(len(vals))
        for length in lens:
            out += varint(length)
        acc = 0; nb = 0
        for v in vals:
            acc = (acc << bits) | v
            nb += bits
            while nb >= 8:
                nb -= 8
                out.append((acc >> nb) & 0xFF)
                acc &= (1 << nb) - 1 if nb else 0
        if nb:
            out.append((acc << (8 - nb)) & 0xFF)
    return bytes(out)


def bleed_mask_rgb(im: Image.Image, threshold: int = 128, rounds: int = 2) -> Image.Image:
    arr = np.asarray(im, dtype=np.uint8)
    rgb = arr[:, :, :3].copy()
    valid = arr[:, :, 3] >= threshold
    out = np.zeros_like(rgb)
    out[valid] = rgb[valid]
    h, w = valid.shape
    for _ in range(rounds):
        new_rgb = out.copy(); new_valid = valid.copy()
        for dy, dx in ((-1, 0), (1, 0), (0, -1), (0, 1), (-1, -1), (-1, 1), (1, -1), (1, 1)):
            ys0 = max(0, -dy); ys1 = min(h, h - dy)
            xs0 = max(0, -dx); xs1 = min(w, w - dx)
            sv = valid[ys0:ys1, xs0:xs1]; sr = out[ys0:ys1, xs0:xs1]
            dv = new_valid[ys0 + dy:ys1 + dy, xs0 + dx:xs1 + dx]
            dr = new_rgb[ys0 + dy:ys1 + dy, xs0 + dx:xs1 + dx]
            fill = (~dv) & sv
            dr[fill] = sr[fill]; dv[fill] = True
        out = new_rgb; valid = new_valid
    out[~valid] = 0
    return Image.fromarray(out, "RGB")


def fit_stage(im: Image.Image, sw: int, sh: int) -> Image.Image:
    src_ratio = im.width / im.height
    dst_ratio = sw / sh
    if abs(src_ratio - dst_ratio) < 0.04:
        return im.convert("RGB").resize((sw, sh), Image.Resampling.LANCZOS)
    contained = ImageOps.contain(im.convert("RGB"), (sw, sh), Image.Resampling.LANCZOS)
    canvas = Image.new("RGB", (sw, sh), (0, 0, 0))
    canvas.paste(contained, ((sw - contained.width) // 2, (sh - contained.height) // 2))
    return canvas


def adpcm_encode(samples):
    step_table = [7,8,9,10,11,12,13,14,16,17,19,21,23,25,28,31,34,37,41,45,50,55,60,66,73,80,88,97,107,118,130,143,157,173,190,209,230,253,279,307,337,371,408,449,494,544,598,658,724,796,876,963,1060,1166,1282,1411,1552,1707,1878,2066,2272,2499,2749,3024,3327,3660,4026,4428,4871,5358,5894,6484,7132,7845,8630,9493,10442,11487,12635,13899,15289,16818,18500,20350,22385,24623,27086,29794,32767]
    index_table = [-1,-1,-1,-1,2,4,6,8,-1,-1,-1,-1,2,4,6,8]
    block = 2048
    out = bytearray()
    for start in range(0, len(samples), block):
        chunk = samples[start:start + block]
        if not chunk:
            break
        if len(chunk) < block:
            chunk = list(chunk) + [chunk[-1]] * (block - len(chunk))
        predictor = int(chunk[0]); index = 0
        out += struct.pack("<hBB", predictor, index, 0)
        nibbles = bytearray()
        for sample in chunk:
            step = step_table[index]
            diff = int(sample) - predictor
            sign = 0
            if diff < 0:
                sign = 8; diff = -diff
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


def encode_audio(src: Path, rate: int):
    import imageio_ffmpeg
    ff = imageio_ffmpeg.get_ffmpeg_exe()
    tracks = []
    for kind, name in ((0, "title-bgm.opus"), (1, "opening-bgm.opus")):
        pcm = subprocess.run(
            [ff, "-v", "error", "-i", str(src / name), "-f", "s16le", "-ac", "1", "-ar", str(rate), "-"],
            capture_output=True, check=True,
        ).stdout
        samples = struct.unpack("<" + "h" * (len(pcm) // 2), pcm)
        enc = adpcm_encode(samples)
        tracks.append({
            "kind": kind, "name": name, "samples": len(samples), "rate": rate,
            "seconds": round(len(samples) / rate, 3), "adpcm": enc,
        })
    return tracks


def parse_expr(cond, flag_index):
    """Kanon conditions are single comparisons; still support && for safety."""
    if not cond or not cond[0]:
        return []
    parts = [p.strip() for p in cond[0].split("&&")]
    tokens = []
    first = True
    for part in parts:
        m = re.fullmatch(r"(\w+)\s*(==|!=|<=|>=|<|>)\s*(-?\d+)", part)
        if not m:
            raise SystemExit(f"unsupported condition: {cond}")
        if not first:
            tokens.append((EXPR_AND, 0))
        first = False
        tokens.append((EXPR_PUSH_VAR, flag_index[m.group(1)]))
        tokens.append((EXPR_PUSH_NUM, int(m.group(3))))
        op = {"==": EXPR_EQ, "!=": EXPR_NE, ">=": EXPR_GE, ">": EXPR_GT, "<=": EXPR_LE, "<": EXPR_LT}[m.group(2)]
        tokens.append((op, 0))
    return tokens


def parse_set_pair(pair, flag_index):
    k = pair[0]
    var = flag_index[k]
    if len(pair) >= 3:
        op = pair[1]
        val = pair[2]
        if op == "+=":
            return var, SET_ADD, int(val)
        if op == "-=":
            return var, SET_ADD, -int(val)
        if op == "=":
            if isinstance(val, str) and val.startswith("@"):
                return var, SET_COPY, flag_index[val[1:]]
            return var, SET_SET, int(val)
        raise SystemExit(f"unsupported set: {pair}")
    val = pair[1]
    if isinstance(val, str) and val.startswith("@"):
        return var, SET_COPY, flag_index[val[1:]]
    return var, SET_SET, int(val)


def pack_delta(bg, sprite, date_off):
    return VISDELTA_FMT.pack(bg, sprite, date_off)


def main() -> None:
    ap = argparse.ArgumentParser()
    ap.add_argument("--source", type=Path, default=DEFAULT_SRC)
    ap.add_argument("--stage1", type=Path, default=DEFAULT_STAGE1)
    ap.add_argument("--out", type=Path, required=True)
    ap.add_argument("--manifest", type=Path)
    ap.add_argument("--op-q", type=int, default=38)
    ap.add_argument("--audio-rate", type=int, default=8000)
    ap.add_argument("--alpha-bits", type=int, default=4)
    ap.add_argument("--art-w", type=int, default=192)
    ap.add_argument("--art-h", type=int, default=108)
    ap.add_argument("--scene-q", type=int, default=36)
    ap.add_argument("--sprite-q", type=int, default=60)
    ap.add_argument("--title-q", type=int, default=45)
    args = ap.parse_args()

    src = args.source
    art_w, art_h = args.art_w, args.art_h
    scene_q, sprite_q, title_q, op_q = args.scene_q, args.sprite_q, args.title_q, args.op_q
    alpha_bits = args.alpha_bits
    scale = art_w / REF_W
    assert abs((art_h / REF_H) - scale) < 1e-9

    graph = json.loads((src / "graph.js").read_text(encoding="utf-8").split("=", 1)[1].strip().rstrip(";"))
    gallery = json.loads((src / "gallery.txt").read_text(encoding="utf-8"))
    nodes = graph["nodes"]
    node_ids = sorted(nodes.keys())
    node_index = {nid: i for i, nid in enumerate(node_ids)}

    # Load all story frames once.
    node_frames = {}
    for nid in node_ids:
        frames = []
        for ch in nodes[nid].get("chunks", []):
            frames.extend(json.loads((src / "story" / ch["file"]).read_text(encoding="utf-8")))
        if len(frames) != nodes[nid].get("count", 0):
            raise SystemExit(f"frame count mismatch {nid}: {len(frames)} != {nodes[nid].get('count')}")
        node_frames[nid] = frames

    # Flags
    cond_re = re.compile(r"([A-Za-z_]\w*)\s*(?:==|!=|<=|>=|<|>)\s*-?\d+")
    flag_set = set(CLEAR_KEYS) | {"v_12001", "v_12002"}
    for n in nodes.values():
        for e in [*(n.get("next") or []), *(n.get("choices") or [])]:
            if e.get("when") and e["when"][0]:
                flag_set.update(re.findall(r"([A-Za-z_]\w*)\s*(?:==|!=|<=|>=|<|>)\s*-?\d+", e["when"][0]))
        for s in n.get("sets") or []:
            flag_set.add(s[0])
        for c in n.get("complete") or []:
            flag_set.add(c)
        for c in n.get("choices") or []:
            if c.get("effect"):
                flag_set.add(c["effect"][0])
    flag_names = sorted(flag_set)
    if len(flag_names) > 80:
        raise SystemExit(f"too many flags {len(flag_names)} > 80")
    flag_index = {n: i for i, n in enumerate(flag_names)}

    # Strings and characters. Use ordered collection.
    strings = []
    string_pos = {}

    def add_str(s):
        s = s or ""
        if s not in string_pos:
            string_pos[s] = len(strings)
            strings.append(s)

    speakers = [""]
    speaker_pos = {"": 0}
    chars = set()

    def add_chars(s):
        chars.update(s or "")

    for nid in node_ids:
        n = nodes[nid]
        add_str(nid)
        add_str(n.get("title") or "")
        add_str(nid)
        for c in n.get("choices") or []:
            add_str(c.get("text", ""))
            add_chars(c.get("text", ""))
        add_chars(n.get("title") or "")
        for fr in node_frames[nid]:
            t = fr.get("t", "") or ""
            add_chars(t)
            s = fr.get("s", "") or ""
            if s not in speaker_pos:
                speaker_pos[s] = len(speakers)
                speakers.append(s)
            add_chars(s)
            if fr.get("d"):
                add_str(fr["d"])
                add_chars(fr["d"])
        for vk in ("exitVis", "ownVis"):
            v = n.get(vk) or {}
            if v.get("d"):
                add_str(v["d"]); add_chars(v["d"])
    for c in graph.get("chapters", []):
        add_str(c.get("title", "")); add_chars(c.get("title", ""))
        v = c.get("initVis") or {}
        if v.get("d"):
            add_str(v["d"]); add_chars(v["d"])
    add_str("未采用章回 · 真琴清晨")
    add_chars("未采用章回 · 真琴清晨")
    for r in graph.get("routes", []):
        add_str(r.get("title", "")); add_chars(r.get("title", ""))
    for e in graph.get("endings", []):
        add_str(e.get("title", "")); add_str(e.get("id", "")); add_str(e.get("route", ""))
        add_chars(e.get("title", "")); add_chars(e.get("id", "")); add_chars(e.get("route", ""))
    for s in speakers:
        add_str(s)
    for s in flag_names:
        add_str(s)
    for tab in gallery.get("tabs", []):
        add_str(tab.get("title", "")); add_chars(tab.get("title", ""))
        for grp in tab.get("groups", []):
            add_str(grp.get("key", "") or grp.get("title", ""))
            add_chars(grp.get("key", "") or grp.get("title", ""))
            for i in range(len(grp.get("variants", []))):
                add_str("差分 %d" % (i + 1))
    for i in range(152):
        add_str("R%03d" % i)
    add_str("序章")
    add_chars("序章")
    for c in range(0x20, 0x7F):
        chars.add(chr(c))
    chars.update("".join(strings))
    chartab = sorted(chars, key=ord)
    if len(chartab) > 4095:
        raise SystemExit(f"chartab too big {len(chartab)}")
    code_of = {ch: i + 1 for i, ch in enumerate(chartab)}
    codes = [0]
    string_offsets = {}

    def append_string(s):
        s = s or ""
        if s in string_offsets:
            return string_offsets[s]
        off = len(codes)
        codes.extend(code_of[c] for c in s)
        codes.append(0)
        string_offsets[s] = off
        return off

    for s in strings:
        append_string(s)
    speaker_offsets = [append_string(s) for s in speakers]
    flag_rows = []
    for name in flag_names:
        flag_rows.append(FLAG_FMT.pack(append_string(name), 0, 1 if name in GLOBALS else 0, 0))

    # Images: blob and records.
    blob = bytearray()
    image_records = []
    img_index = OrderedDict()
    image_bytes_by_kind = Counter()
    image_count_by_kind = Counter()

    def add_image(rel, kind, data, mask=b"", w=0, h=0, flags=0, bx=0, by=0):
        off = len(blob)
        blob.extend(data)
        mask_off = len(blob) if mask else 0
        blob.extend(mask)
        idx = len(image_records)
        img_index[rel] = idx
        image_records.append(dict(off=off, len=len(data), mask_off=mask_off, mask_len=len(mask),
                                  w=w, h=h, kind=kind, flags=flags, bx=bx, by=by, rel=rel))
        image_bytes_by_kind[kind] += len(data) + len(mask)
        image_count_by_kind[kind] += 1
        return idx

    # 1) all 308 scene images (bg 164 + cg 142 + root black/white)
    scene_files = []
    for sub in ("bg", "cg"):
        for p in sorted((src / "images" / sub).rglob("*.jpg")):
            scene_files.append((f"/common/images/{sub}/{p.relative_to(src / 'images' / sub).as_posix()}", p))
    for p in sorted((src / "images").glob("*.jpg")):
        scene_files.append((f"/common/images/{p.name}", p))
    if len(scene_files) != 308:
        raise SystemExit(f"scene images {len(scene_files)}")
    for rel, p in scene_files:
        with Image.open(p) as im:
            im2 = fit_stage(im, art_w, art_h)
            data = jpeg_bytes(im2, scene_q, 2)
        add_image(rel, IMG_SCENE, data, w=art_w, h=art_h)

    # 2) all 380 sprites, fixed display position from graph p tuples.
    sprite_pos = {}
    for nid in node_ids:
        for fr in node_frames[nid]:
            for it in fr.get("p") or []:
                if not isinstance(it, list) or len(it) < 5:
                    continue
                srcp, w, h, left, top, slot = it[0], it[1], it[2], it[3], it[4], it[5] if len(it) > 5 else "1"
                key = (int(w), int(h), int(left), int(top))
                if srcp in sprite_pos and sprite_pos[srcp] != key:
                    raise SystemExit(f"sprite position not fixed {srcp}")
                sprite_pos[srcp] = key
    sprite_paths = sorted((src / "images/sp").rglob("*.png"))
    if len(sprite_paths) != 380:
        raise SystemExit(f"sprite count {len(sprite_paths)}")
    for p in sprite_paths:
        rel = f"/common/images/sp/{p.relative_to(src / 'images' / 'sp').as_posix()}"
        with Image.open(p) as im:
            rgba = im.convert("RGBA")
            tw = max(1, round(rgba.width * scale))
            th = max(1, round(rgba.height * scale))
            rgba = rgba.resize((tw, th), Image.Resampling.LANCZOS)
            alpha = rgba.getchannel("A")
            rgb = bleed_mask_rgb(rgba, 128, 2)
            data = jpeg_bytes(rgb, sprite_q, 0)
            mask = rle_alpha(alpha, alpha_bits) if alpha.getextrema() != (255, 255) else b""
        w0, h0, left0, top0 = sprite_pos[rel]
        bx = round(left0 * scale)
        by = round(top0 * scale)
        flags = (1 | (alpha_bits << 1)) if mask else 0
        add_image(rel, IMG_FACE, data, mask, w=tw, h=th, flags=flags, bx=bx, by=by)

    # 3) title image + logo (B192 title image full stage; logo 108x108)
    title_rels = []
    with Image.open(src / "ui/title-bg.jpg") as im:
        data = jpeg_bytes(fit_stage(im, art_w, art_h), title_q, 2)
    tid = add_image("/common/ui/title-bg.jpg", IMG_TITLE, data, w=art_w, h=art_h)
    title_rels = [tid, tid, tid, tid]
    with Image.open(src / "logo.png") as im:
        logo = im.convert("RGB").resize((art_h, art_h), Image.Resampling.LANCZOS)
        data = jpeg_bytes(logo, title_q, 2)
    logo_img = add_image("/common/logo.png", IMG_TITLE, data, w=art_h, h=art_h)

    # 4) OP resampled at 5 fps from source cue schedule (768 ticks -> 670 unique keyframes)
    op_js = (src / "opening.js").read_text(encoding="utf-8")
    src_cues = json.loads(re.search(r"export const OPENING_CUES = (\[\[.*?\]\]);", op_js, re.S).group(1))
    op_duration_ms = 153570
    op_fps = 5

    def src_cue_kf(ms):
        lo, hi, ans = 0, len(src_cues) - 1, 0
        while lo <= hi:
            mid = (lo + hi) // 2
            if src_cues[mid][0] <= ms:
                ans = mid; lo = mid + 1
            else:
                hi = mid - 1
        return src_cues[ans][1]

    sample_times = []
    t = 0
    while t <= op_duration_ms:
        sample_times.append(t)
        t += 1000 // op_fps
    op_unique = []
    op_cue_rows = []
    last_kf = -1
    local = -1
    for at in sample_times:
        kf = src_cue_kf(min(at, op_duration_ms - 1))
        if kf != last_kf:
            op_unique.append(kf)
            local += 1
            last_kf = kf
        op_cue_rows.append((at, local))
    op_first_idx = len(image_records)
    for kf in op_unique:
        p = src / "opening" / f"{kf // 48:02d}" / f"{kf % 48:02d}.jpg"
        with Image.open(p) as im:
            data = jpeg_bytes(fit_stage(im, art_w, art_h), op_q, 2)
        add_image(f"/common/opening/{kf}", IMG_OP, data, w=art_w, h=art_h)
    op_count = len(op_unique)
    # Keep source 799 frame/cue provenance in manifest.

    # Visual deltas: default (index 0), frame deltas, node exit deltas, chapter init deltas.
    delta_list = []
    delta_index = {}

    def add_delta(bg, sprite, date_off):
        key = (bg, sprite, date_off)
        if key not in delta_index:
            delta_index[key] = len(delta_list)
            delta_list.append(key)
        return delta_index[key]

    # default vis: bg_black, no sprite, date '序章'
    default_delta = add_delta(img_index["/common/images/bg_black.jpg"], VIS_CLEAR,
                              string_offsets["序章"])
    assert default_delta == 0

    def delta_from_fields(b):
        bg = VIS_KEEP
        sprite = VIS_KEEP
        date_off = VIS_DATE_KEEP
        if b is not None and "b" in b:
            val = b["b"]
            if val:
                bg = img_index[val]
        if "p" in b:
            p = b["p"] or []
            if len(p) == 0:
                sprite = VIS_CLEAR
            elif len(p) == 1 and p[0] and p[0][0]:
                sprite = img_index[p[0][0]]
            else:
                raise SystemExit(f"multi-sprite frame: {p}")
        if "d" in b and b["d"] is not None:
            date_off = string_offsets[b["d"]]
        if bg == VIS_KEEP and sprite == VIS_KEEP and date_off == VIS_DATE_KEEP:
            return NONE16
        return add_delta(bg, sprite, date_off)

    # Node exit deltas: defer building until strings/image map ready (now ready).
    node_exit_delta = {}
    for nid in node_ids:
        n = nodes[nid]
        if n.get("exitVis"):
            node_exit_delta[nid] = delta_from_fields(n["exitVis"])
        else:
            node_exit_delta[nid] = NONE16

    # Chapters/routes
    route_order = [
        ("common", "共通线"), ("ayu", "月宫亚由线"), ("nayuki", "水濑名雪线"),
        ("makoto", "泽渡真琴线"), ("mai", "川澄舞线"), ("sayuri", "仓田佐祐理线"),
        ("shiori", "美坂栞线"), ("extras", "未采用章回 · 特典"),
    ]
    route_rank = {rid: i for i, (rid, _) in enumerate(route_order)}
    graph_ch = graph.get("chapters", [])
    ch_raw = []
    for c in graph_ch:
        ch_raw.append(dict(scene=c["scene"], node=c["node"], title=c["title"], route=c["route"],
                           initVis=c.get("initVis"), extra=False))
    ch_raw.append(dict(scene="extras", node="seen120_156474", title="未采用章回 · 真琴清晨",
                       route="extras", initVis={"b": "/common/images/bg_black.jpg", "p": []}, extra=True))
    ch_raw.sort(key=lambda c: (route_rank.get(c["route"], 99), 0 if not c["extra"] else 1))
    chapter_rows = []
    chapter_map = {}
    route_defs = []
    for rid, rtitle in route_order:
        items = [c for c in ch_raw if c["route"] == rid]
        if not items:
            continue
        first = len(chapter_rows)
        for c in items:
            nidx = node_index[c["node"]]
            init_delta = delta_from_fields(c["initVis"]) if c.get("initVis") else NONE16
            chapter_map[c["node"]] = len(chapter_rows)
            chapter_rows.append(CHAPTER_FMT.pack(append_string(c["title"]), nidx, init_delta, 1, 0))
        route_defs.append((rid, rtitle, first, len(items), node_index[items[0]["node"]]))
    route_rows = []
    route_idx = {}
    for i, (rid, rtitle, first, count, entry) in enumerate(route_defs):
        route_idx[rid] = i
        route_rows.append(ROUTE_FMT.pack(append_string(rtitle), first, count, entry, 1))
    scene_to_chapter = {}
    for c in graph_ch:
        for nid in node_ids:
            if nodes[nid].get("chapter") == c["scene"] and c["scene"] not in scene_to_chapter:
                scene_to_chapter[c["scene"]] = chapter_map[c["node"]]

    # Endings
    ending_rows = []
    ending_map = {}
    for idx, e in enumerate(graph.get("endings", [])):
        ending_map[e["node"]] = idx
        ending_rows.append(ENDING_FMT.pack(append_string(e["title"]), append_string(""),
                                           node_index[e["node"]], route_rank.get(e["route"], 0), 0))

    # Gallery rows; global group ids for memory.
    gtab_rows = []
    ggroup_rows = []
    gitem_rows = []
    gallery_groups = []  # (tab_id, group_key, variants, global_group_idx)
    group_global = 0
    for ti, tab in enumerate(gallery.get("tabs", [])):
        fg = len(ggroup_rows)
        for grp in tab.get("groups", []):
            key = grp.get("key", "") or grp.get("title", "") or grp.get("id", "")
            fi = len(gitem_rows)
            for vi, v in enumerate(grp.get("variants", [])):
                img = img_index.get(v)
                if img is None:
                    raise SystemExit(f"missing gallery image {v}")
                gitem_rows.append(GALLERY_ITEM_FMT.pack(img, append_string("差分 %d" % (vi + 1))))
            ggroup_rows.append(GALLERY_GROUP_FMT.pack(append_string(key), fi, len(grp.get("variants", [])), ti, 0))
            gallery_groups.append((tab.get("id"), key, list(grp.get("variants", [])), group_global))
            group_global += 1
        gtab_rows.append(GALLERY_TAB_FMT.pack(append_string(tab.get("title", tab.get("id", ""))),
                                              fg, len(tab.get("groups", []))))
    assert len(gallery_groups) == 152
    # First explicit visual occurrence per gallery group image.
    first_occ = {}
    for nid in node_ids:
        fi = 0
        for fr in node_frames[nid]:
            imgs = []
            if fr.get("b"):
                imgs.append(fr["b"])
            for p in fr.get("p") or []:
                if p and p[0]:
                    imgs.append(p[0])
            for im in imgs:
                if im not in first_occ:
                    first_occ[im] = (nid, fi)
            fi += 1
    memory_rows = []
    for tab_id, key, variants, gi in gallery_groups:
        hit = None
        for v in variants:
            if v in first_occ:
                hit = first_occ[v]
                break
        if hit:
            node_idx = node_index[hit[0]]
            frame_idx = hit[1]
        else:
            node_idx = NONE16
            frame_idx = 0
        memory_rows.append(MEMORY_FMT.pack(append_string("R%03d" % gi), append_string(key),
                                           append_string(next((t.get("title", "") for t in gallery.get("tabs", []) if t.get("id") == tab_id), "")),
                                           node_idx, frame_idx, gi, 0))

    # Node/edge/choice/set/frame records.
    frame_records = []
    node_rows = []
    node_label_rows = []
    edge_rows = []
    expr_rows = []
    choice_rows = []
    set_rows = []
    for nid in node_ids:
        n = nodes[nid]
        # sets & completions
        set_first = len(set_rows)
        for s in n.get("sets") or []:
            var, op, val = parse_set_pair(s, flag_index)
            set_rows.append(SET_FMT.pack(var, op, 0, val & 0xFFFFFFFF))
        set_count = len(set_rows) - set_first
        comp_first = len(set_rows)
        for comp in n.get("complete") or []:
            set_rows.append(SET_FMT.pack(flag_index[comp], SET_SET, 0, 1))
        comp_count = len(set_rows) - comp_first
        # edges
        edge_first = len(edge_rows)
        for x in n.get("next") or []:
            to = x.get("to")
            to_idx = node_index.get(to, TARGET_END if to == "@end" else TARGET_MISSING)
            toks = parse_expr(x.get("when"), flag_index)
            ef = len(expr_rows)
            expr_rows.extend(EXPR_FMT.pack(op, 0, arg) for op, arg in toks)
            edge_rows.append(EDGE_FMT.pack(to_idx & 0xFFFF, 0, min(255, len(toks)), ef, 0,
                                           NONE16, 0, 0, 0, 0, NONE16, 0, 0, 0, 0))
        edge_count = len(edge_rows) - edge_first
        # choices
        choice_first = len(choice_rows)
        for c in n.get("choices") or []:
            to = c.get("to")
            to_idx = node_index.get(to, TARGET_END if to == "@end" else TARGET_MISSING)
            toks = parse_expr(c.get("when"), flag_index)
            ef = len(expr_rows)
            expr_rows.extend(EXPR_FMT.pack(op, 0, arg) for op, arg in toks)
            ev = [NONE16, NONE16]; eo = [0, 0]; ec = [0, 0]
            if c.get("effect"):
                var, op, val = parse_set_pair(c["effect"], flag_index)
                ev[0], eo[0], ec[0] = var, op, val
            choice_rows.append(CHOICE_FMT.pack(append_string(c.get("text", "")), to_idx & 0xFFFF,
                                               ef, min(255, len(toks)), 0, ev[0], eo[0], 0, ec[0], 0,
                                               ev[1], eo[1], 0, ec[1], 0))
        choice_count = len(choice_rows) - choice_first
        # frames
        text_base = len(codes)
        frame_first = len(frame_records)
        cur_frame = 0
        ops = set(int(x) for x in (n.get("ops") or []))
        for fr in node_frames[nid]:
            text = fr.get("t", "") or ""
            off = len(codes) - text_base
            codes.extend(code_of[c] for c in text)
            codes.append(0)
            delta = delta_from_fields(fr)
            sp = fr.get("s", "") or ""
            spk = speaker_pos.get(sp, 0)
            frame_records.append(FRAME_FMT.pack(off, len(text), delta, spk, 1 if cur_frame in ops else 0, 0))
            cur_frame += 1
        frame_count = len(frame_records) - frame_first
        chapter = scene_to_chapter.get(n.get("chapter"), NONE16)
        route_r = "common" if nid.startswith("seen500_") else n.get("route", "common")
        route_i = route_idx.get(route_r, 0)
        ending = ending_map.get(nid, NONE16)
        node_rows.append(NODE_FMT.pack(string_offsets[nid], frame_first, frame_count, text_base,
                                       edge_first, edge_count, choice_first, choice_count,
                                       set_first, set_count, comp_first, comp_count,
                                       chapter, route_i, ending, node_exit_delta[nid]))
        node_label_rows.append(NODE_LABEL_FMT.pack(append_string(n.get("title") or nid)))

    # Audio
    tracks = encode_audio(src, args.audio_rate)
    audio_rows = []
    for tr in tracks:
        off = len(blob)
        blob += tr["adpcm"]
        audio_rows.append(AUDIO_FMT.pack(off, len(tr["adpcm"]), tr["rate"], 1, tr["kind"]))

    # Pack sections
    chartab_bytes = bytearray(struct.pack("<" + "H" * len(chartab), *[ord(c) for c in chartab]))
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
    image_rows = bytearray()
    for im in image_records:
        image_rows += IMAGE_FMT.pack(im["off"], im["len"], im["mask_off"], im["mask_len"],
                                     im["w"], im["h"], im["kind"], im["flags"], im["bx"], im["by"])
    speaker_bytes = bytearray().join(struct.pack("<I", o) for o in speaker_offsets)
    visdelta_bytes = bytearray().join(VISDELTA_FMT.pack(bg, sp, dt) for bg, sp, dt in delta_list)
    op_rows = OP_FMT.pack(op_first_idx, op_count, op_fps, op_duration_ms)
    opcues = bytearray()
    for at, local_idx in op_cue_rows:
        opcues += OPCUE_FMT.pack(at, local_idx & 0xFFFF, 0)
    ui_rows = UI_FMT.pack(title_rels[0], title_rels[1], title_rels[2], title_rels[3], logo_img, 0, 0, 0)

    sections = {
        "CHARTAB": chartab_bytes,
        "TEXT": text_packed,
        "NODE": bytearray(b"".join(node_rows)),
        "FRAME": bytearray(b"".join(frame_records)),
        "VISDELTA": visdelta_bytes,
        "SPRITE": bytearray(),
        "EDGE": bytearray(b"".join(edge_rows)),
        "COND": bytearray(b"".join(expr_rows)),
        "CHOICE": bytearray(b"".join(choice_rows)),
        "SET": bytearray(b"".join(set_rows)),
        "FLAG": bytearray(b"".join(flag_rows)),
        "CHAPTER": bytearray(b"".join(chapter_rows)),
        "ROUTE": bytearray(b"".join(route_rows)),
        "ENDING": bytearray(b"".join(ending_rows)),
        "GALLERY_TAB": bytearray(b"".join(gtab_rows)),
        "GALLERY_GROUP": bytearray(b"".join(ggroup_rows)),
        "GALLERY_ITEM": bytearray(b"".join(gitem_rows)),
        "MEMORY": bytearray(b"".join(memory_rows)),
        "SPEAKER": bytearray(speaker_bytes),
        "IMAGE": bytearray(image_rows),
        "BLOB": bytearray(blob),
        "AUDIO": bytearray(b"".join(audio_rows)),
        "UI": bytearray(ui_rows),
        "OP": bytearray(op_rows),
        "OPCUE": bytearray(opcues),
        "NODE_LABEL": bytearray(b"".join(node_label_rows)),
    }
    meta_vals = [
        len(node_ids), len(frame_records), len(delta_list), 0, len(edge_rows), len(expr_rows),
        len(choice_rows), len(set_rows), len(flag_names), len(chapter_rows), len(route_rows),
        len(ending_rows), len(gtab_rows), len(ggroup_rows), len(gitem_rows), len(memory_rows),
        len(speakers), len(image_records), len(codes), len(chartab), len(audio_rows),
        node_index[graph.get("initial", "seen050_000000")], art_w, art_h, 0, 0,
    ]
    sections["META"] = bytearray(META_FMT.pack(*meta_vals))
    counts = {n: len(sections[n]) for n in SEC_NAMES}
    offset = HEADER.size + SECTION.size * SEC_COUNT
    payloads = []
    for name in SEC_NAMES:
        offset = (offset + 3) & ~3
        payload = bytes(sections.get(name, b""))
        count = {
            "META": 1, "CHARTAB": len(chartab), "TEXT": len(codes), "NODE": len(node_ids),
            "FRAME": len(frame_records), "VISDELTA": len(delta_list), "SPRITE": 0,
            "EDGE": len(edge_rows), "COND": len(expr_rows), "CHOICE": len(choice_rows),
            "SET": len(set_rows), "FLAG": len(flag_names), "CHAPTER": len(chapter_rows),
            "ROUTE": len(route_rows), "ENDING": len(ending_rows), "GALLERY_TAB": len(gtab_rows),
            "GALLERY_GROUP": len(ggroup_rows), "GALLERY_ITEM": len(gitem_rows),
            "MEMORY": len(memory_rows), "SPEAKER": len(speakers), "IMAGE": len(image_records),
            "BLOB": 0, "AUDIO": len(audio_rows), "UI": 1, "OP": 1,
            "OPCUE": len(op_cue_rows), "NODE_LABEL": len(node_ids),
        }[name]
        payloads.append((SEC[name], offset, count, len(payload), payload))
        offset += len(payload)
    total = offset
    out = bytearray(total)
    HEADER.pack_into(out, 0, MAGIC, VERSION, total, SEC_COUNT, 0)
    for i, (typ, off, count, size, payload) in enumerate(payloads):
        SECTION.pack_into(out, HEADER.size + i * SECTION.size, typ, 0, off, count, size)
        out[off:off + size] = payload
    args.out.parent.mkdir(parents=True, exist_ok=True)
    args.out.write_bytes(out)

    manifest = dict(
        total_bytes=total, sha256=hashlib.sha256(out).hexdigest(),
        profile=dict(art_w=art_w, art_h=art_h, scene_q=scene_q, sprite_q=sprite_q, alpha_bits=alpha_bits,
                     title_q=title_q, op_q=op_q, op_fps=op_fps, audio_rate=args.audio_rate),
        counts=counts, section_sizes={k: len(v) for k, v in sections.items()},
        image_total_bytes=len(blob), image_count_by_kind={str(k): v for k, v in image_count_by_kind.items()},
        image_bytes_by_kind={str(k): v for k, v in image_bytes_by_kind.items()},
        nodes=len(node_ids), frames=len(frame_records), choices=len(choice_rows), edges=len(edge_rows),
        exprs=len(expr_rows), flags=len(flag_names), flag_names=flag_names, global_flags=sorted(GLOBALS),
        chapters=len(chapter_rows), routes=len(route_rows), route_titles=[r[1] for r in route_defs],
        route_defs=[dict(id=rid, title=rtitle, first=first, count=count, entry_node_id=node_ids[entry])
                    for rid, rtitle, first, count, entry in route_defs],
        endings=len(ending_rows), gallery_tabs=len(gtab_rows), gallery_groups=len(ggroup_rows),
        gallery_items=len(gitem_rows), memories=len(memory_rows), speakers=len(speakers),
        text_codes=len(codes), chartab=len(chartab), visdeltas=len(delta_list),
        op_frames=op_count, op_cues=len(op_cue_rows), op_duration_ms=op_duration_ms,
        op_source=dict(source_frames=799, source_cues=len(src_cues), source_cues_sha256=hashlib.sha256(json.dumps(src_cues, separators=(",", ":")).encode()).hexdigest(),
                       resample_fps=op_fps, resample_ticks=len(sample_times), unique_frames=op_count,
                       first_image=op_first_idx),
        audio_tracks=[{k: v for k, v in tr.items() if k != "adpcm"} | {"bytes": len(tr["adpcm"])} for tr in tracks],
        ui_image=dict(title=title_rels[0], logo=logo_img),
        chapter_entries=[dict(node=node_ids[int(c[2])], init_delta=int(c[1])) for c in chapter_rows] if False else [],
        materials=dict(scene_files=len(scene_files), sprite_files=len(sprite_paths)),
        extra_preview_node="seen120_156474",
    )
    # gallery groups missing first occurrence count properly
    miss_groups = 0
    for tab_id, key, variants, gi in gallery_groups:
        if not any(v in first_occ for v in variants):
            miss_groups += 1
    manifest["first_occ_missing_groups"] = miss_groups
    if args.manifest:
        args.manifest.parent.mkdir(parents=True, exist_ok=True)
        args.manifest.write_text(json.dumps(manifest, ensure_ascii=False, indent=1), encoding="utf-8")
    print(json.dumps({k: manifest[k] for k in ("total_bytes", "sha256", "nodes", "frames", "choices", "edges", "gallery_items", "memories", "op_frames", "op_cues", "audio_tracks", "section_sizes")}, ensure_ascii=False))


if __name__ == "__main__":
    main()
