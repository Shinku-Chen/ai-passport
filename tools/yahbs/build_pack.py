#!/usr/bin/env python3
"""Assemble the AI Passport pack for "Your account has been suspended".

The pack is a bounded, random-access container: no JSON/HTML is parsed on the
device, every label/choice/scene target is resolved here, and every asset is
verified and hashed while it is encoded.  The builder refuses unknown commands
or missing assets instead of dropping them.
"""
from __future__ import annotations

import argparse
import hashlib
import itertools
import json
import struct
import sys
import time
from pathlib import Path

import numpy as np

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(Path(__file__).resolve().parent))

from media import (BG_H, BG_W, FIG_H, FIG_W, STRIP_H, encode_audio,  # noqa: E402
                   encode_background, encode_figure, rgb565, verify_background,
                   verify_figure, write_json)
from webgal_parse import (DEFAULT_BG_FADE_MS, DEFAULT_FIG_FADE_MS,  # noqa: E402
                         load_scripts, parse_when, validate)

MAGIC = b"YHBS"
VERSION = 1
HEADER_SIZE = 64

OP = {"end": 0, "say": 1, "bg": 2, "fig": 3, "bgm": 4, "se": 5, "stopse": 6,
      "intro": 7, "choose": 8, "setvar": 9, "jump": 10, "scene": 11,
      "unlock": 12, "pixi": 13}
KIND = {"bg": 1, "figure": 2, "bgm": 3, "se": 4, "cg": 5, "title": 6,
        "logo": 7, "thumb": 8}
F_NEXT, F_HOLD, F_USERFWD, F_COND, F_LOOP = 1, 2, 4, 8, 32
C_GATE, C_SCENE = 1, 2
SEC = {"strings": 1, "instr": 2, "scenes": 3, "labels": 4, "choices": 5,
       "assets": 6, "media": 7, "meta": 8, "cgs": 9, "vars": 10}

INSTR = struct.Struct("<BBHIIIII")      # 24 bytes
SCENE = struct.Struct("<IIII")          # 16
LABEL = struct.Struct("<III")           # 12
CHOICE = struct.Struct("<IIII")         # 16
ASSET = struct.Struct("<IIII8HIHBBHH")    # 44 + 20 zero padding = 64
CG = struct.Struct("<III")              # 12
SEC_HDR = struct.Struct("<IIII")        # 16
STRIP = struct.Struct("<IHIHBBH")      # 16
# ASSET fields: name, data_off, data_len, crc32,
# w,h,src_w,src_h,anchor_x,anchor_y,strip_h,strip_count,
# samples, pre_skip, kind, flags, rate, bitrate, reserved, reserved2
assert ASSET.size == 44, ASSET.size


class Pack:
    def __init__(self):
        self.strings = bytearray(b"\x00")
        self._str = {"": 0}
        self.media = bytearray()
        self.assets = []      # dicts
        self.instrs = []      # dicts
        self.scenes = []
        self.labels = []
        self.choices = []
        self.options = []
        self.cgs = []
        self.vars = []
        self.meta = []

    def s(self, text: str) -> int:
        if text in self._str:
            return self._str[text]
        off = len(self.strings)
        self.strings += text.encode("utf-8") + b"\x00"
        self._str[text] = off
        return off

    def asset(self, name: str) -> int | None:
        for i, a in enumerate(self.assets):
            if a["name"] == name:
                return i
        return None


def resolve_assets(scenes) -> tuple[list[str], list[str], list[str], list[str]]:
    bgs, figs, bgms, ses = set(), set(), set(), set()
    for sentences in scenes.values():
        for s in sentences:
            if s.op == "changeBg":
                bgs.add(s.content)
            elif s.op == "changeFigure" and s.content != "none":
                figs.add(s.content)
            elif s.op == "bgm" and s.content not in ("", "none"):
                bgms.add(s.content)
            elif s.op == "playEffect" and s.content not in ("", "none"):
                ses.add(s.content)
            elif s.op == "unlockCg":
                bgs.add(s.content)
    bgs.add("title.webp")
    bgms.add("title.mp3")
    return sorted(bgs), sorted(figs), sorted(bgms), sorted(ses)


def add_image_asset(pack: Pack, name: str, enc: dict, kind: str) -> int:
    if kind in ("bg", "cg", "title"):
        strips = enc["strips"]
        strip_h = STRIP_H
    else:
        strips = enc["strips"]
        strip_h = STRIP_H
    table_size = 8 + STRIP.size * len(strips)
    blob = bytearray(struct.pack("<HBBHH", 0x5453, strip_h, len(strips),
                                 enc["stored_w"], enc["stored_h"]))
    data_start = len(blob) + STRIP.size * len(strips)
    body = bytearray()
    records = []
    for st in strips:
        c_off = data_start + len(body)
        body += st["jpeg"]
        while len(body) % 4:
            body += b"\x00"
        a_off = 0
        a_len = 0
        if "alpha_rle" in st:
            a_off = data_start + len(body)
            body += st["alpha_rle"]
            a_len = len(st["alpha_rle"])
            while len(body) % 4:
                body += b"\x00"
        records.append(STRIP.pack(c_off, len(st["jpeg"]), a_off, a_len, st["rows"], 0, 0))
    blob += b"".join(records) + body
    crc = 0
    import zlib
    crc = zlib.crc32(blob) & 0xFFFFFFFF
    data_off = len(pack.media)
    while data_off % 4:
        pack.media += b"\x00"
        data_off += 1
    pack.media += blob
    asset = {
        "name": name, "name_off": pack.s(name), "data_off": data_off,
        "data_len": len(blob), "crc": crc,
        "stored_w": enc["stored_w"], "stored_h": enc["stored_h"],
        "src_w": enc["src_w"], "src_h": enc["src_h"],
        "anchor_x": 0, "anchor_y": 0, "strip_h": strip_h,
        "strip_count": len(strips), "samples": 0, "pre_skip": 0,
        "kind": KIND[kind], "flags": 0, "rate": 0, "bitrate": 0,
    }
    pack.assets.append(asset)
    return len(pack.assets) - 1


def add_audio_asset(pack: Pack, name: str, enc: dict, kind: str, loop: bool) -> int:
    import zlib
    data_off = len(pack.media)
    pack.media += enc["ogg"]
    while len(pack.media) % 4:
        pack.media += b"\x00"
    asset = {
        "name": name, "name_off": pack.s(name), "data_off": data_off,
        "data_len": len(enc["ogg"]),
        "crc": zlib.crc32(enc["ogg"]) & 0xFFFFFFFF,
        "stored_w": 0, "stored_h": 0, "src_w": 0, "src_h": 0,
        "anchor_x": 0, "anchor_y": 0, "strip_h": 0, "strip_count": 0,
        "samples": enc["total_samples"], "pre_skip": enc["pre_skip"],
        "kind": KIND[kind], "flags": F_LOOP if loop else 0,
        "rate": enc["rate"], "bitrate": enc["bitrate"],
    }
    pack.assets.append(asset)
    return len(pack.assets) - 1


def add_raw_thumb(pack: Pack, name: str, thumb: bytes) -> int:
    import zlib
    off = len(pack.media)
    pack.media += thumb
    asset = {
        "name": name, "name_off": pack.s(name), "data_off": off,
        "data_len": len(thumb),
        "crc": zlib.crc32(thumb) & 0xFFFFFFFF,
        "stored_w": 64, "stored_h": 36, "src_w": 0, "src_h": 0,
        "anchor_x": 0, "anchor_y": 0, "strip_h": 0, "strip_count": 0,
        "samples": 0, "pre_skip": 0, "kind": KIND["thumb"], "flags": 0,
        "rate": 0, "bitrate": 0,
    }
    pack.assets.append(asset)
    return len(pack.assets) - 1


def build(raw: Path, out: Path, profile: dict, ffmpeg: str) -> dict:
    scenes = load_scripts(raw / "scene")
    info = validate(scenes)
    labels = info["labels"]
    # Labels in the parser are indexed over every sentence; the pack skips
    # label sentences, so resolve targets to non-label instruction indices.
    label_pc: dict[str, dict[str, int]] = {}
    for scene_name, sentences in scenes.items():
        n = 0
        table = label_pc.setdefault(scene_name, {})
        for sentence in sentences:
            if sentence.op == "label":
                table[sentence.content] = n
            else:
                n += 1
    bgs, figs, bgms, ses = resolve_assets(scenes)

    pack = Pack()
    asset_ids: dict[str, int] = {}
    quality = profile["jpeg_quality"]
    report = {"images": {}, "audio": {}, "flow": {}}

    src_bg = raw / "background"
    for name in bgs:
        enc = encode_background(src_bg / name, quality)
        kind = "cg" if name.startswith("cg_") else ("title" if name == "title.webp" else "bg")
        aid = add_image_asset(pack, name, enc, kind)
        asset_ids[name] = aid
        v = verify_background(enc)
        report["images"][name] = {
            "kind": kind, "bytes": sum(len(s["jpeg"]) for s in enc["strips"]),
            "stored": [enc["stored_w"], enc["stored_h"]],
            "src": [enc["src_w"], enc["src_h"]], "scale": enc["scale"],
            "crop": enc["crop"], "strips": len(enc["strips"]),
            "colour": v, "sha256_src": hashlib.sha256((src_bg / name).read_bytes()).hexdigest(),
        }
        if name.startswith("cg_"):
            thumb = add_raw_thumb(pack, "thumb:" + name, enc["thumb565"])
            report["images"][name]["thumb_asset"] = thumb

    # Title logo: crop the 784x164 mark out of its 2560x1440 canvas.  The mark
    # sits on an opaque near-black field, so it is kept as a small RGB565 block
    # and drawn on the title screen's dark strip (no invented alpha keying).
    from PIL import Image
    im = Image.open(src_bg / "logo.webp")
    a = np.asarray(im)
    m = a.astype(np.int16).sum(axis=2) > 40
    ys, xs = np.where(m)
    x0, x1 = max(0, int(xs.min()) - 8), min(im.width, int(xs.max()) + 8)
    y0, y1 = max(0, int(ys.min()) - 8), min(im.height, int(ys.max()) + 8)
    crop = im.crop((x0, y0, x1, y1)).convert("RGB")
    crop.thumbnail((160, 40), Image.LANCZOS)
    raw565 = rgb565(np.asarray(crop)).astype("<u2").tobytes()
    logo_id = add_raw_thumb(pack, "logo:mark", raw565)
    pack.assets[logo_id]["stored_w"] = crop.width
    pack.assets[logo_id]["stored_h"] = crop.height
    report["images"]["logo:mark"] = {"bytes": len(raw565),
                                     "stored": [crop.width, crop.height],
                                     "crop": [x0, y0, x1 - x0, y1 - y0],
                                     "sha256_src": hashlib.sha256((src_bg / "logo.webp").read_bytes()).hexdigest()}
    asset_ids["logo:mark"] = logo_id

    src_fig = raw / "figure"
    for name in figs:
        enc = encode_figure(src_fig / name, quality)
        aid = add_image_asset(pack, name, enc, "figure")
        asset_ids[name] = aid
        v = verify_figure(enc)
        report["images"][name] = {
            "kind": "figure", "bytes": sum(len(s["jpeg"]) + len(s["alpha_rle"]) for s in enc["strips"]),
            "stored": [enc["stored_w"], enc["stored_h"]], "src": [enc["src_w"], enc["src_h"]],
            "scale": enc["scale"], "alpha_bbox": enc["alpha_bbox"],
            "strips": len(enc["strips"]),
            "colour": {"psnr_db": v["psnr_db"]}, "alpha": {
                "max_err": v["alpha_max_err"], "mean_err": v["alpha_mean_err"],
                "opaque_pixels": v["opaque_pixels"]},
            "sha256_src": hashlib.sha256((src_fig / name).read_bytes()).hexdigest(),
        }

    src_bgm, src_se = raw / "bgm", raw / "vocal"
    for name in bgms:
        enc = encode_audio(src_bgm / name, out.parent / "audio" / (name + ".ogg"),
                           profile["bgm_bitrate"], profile["audio_rate"], ffmpeg, loop=True)
        asset_ids[name] = add_audio_asset(pack, name, enc, "bgm", loop=True)
        report["audio"][name] = {k: enc[k] for k in
                                 ("rate", "pre_skip", "total_48k", "total_samples",
                                  "loop", "bitrate", "bytes", "sha256")}
    for name in ses:
        loop = bool([s for sentences in scenes.values() for s in sentences
                     if s.op == "playEffect" and s.content == name and "id" in s.args])
        enc = encode_audio(src_se / name, out.parent / "audio" / (name + ".ogg"),
                           profile["se_bitrate"], profile["audio_rate"], ffmpeg, loop=loop)
        asset_ids[name] = add_audio_asset(pack, name, enc, "se", loop=loop)
        report["audio"][name] = {k: enc[k] for k in
                                 ("rate", "pre_skip", "total_48k", "total_samples",
                                  "loop", "bitrate", "bytes", "sha256")}

    # ---- variables
    var_names = sorted({s.content.split("=", 1)[0] for sentences in scenes.values()
                        for s in sentences if s.op == "setVar"})
    for v in var_names:
        pack.vars.append(pack.s(v))
    var_id = {v: i for i, v in enumerate(var_names)}

    # ---- choice table (resolved)
    for ch in info["choices"]:
        first = len(pack.options)
        for opt in ch["options"]:
            flags, tgt_scene, tgt_pc = 0, 0, 0
            if "gate" in opt:
                flags |= C_GATE
            elif "target_scene" in opt:
                flags |= C_SCENE
                tgt_scene = list(scenes).index(opt["target_scene"])
            else:
                tgt_scene = list(scenes).index(ch["scene"])
                tgt_pc = label_pc[ch["scene"]][opt["target_label"]]
            pack.options.append({"text": pack.s(opt["text"]), "scene": tgt_scene,
                                 "pc": tgt_pc, "flags": flags, "raw": opt})
        pack.choices.append({"first": first, "count": len(ch["options"]),
                             "scene": ch["scene"], "line": ch["line"]})

    # ---- instructions with resolved targets
    choice_by_line = {(c["scene"], c["line"]): i for i, c in enumerate(pack.choices)}
    for scene_id, (scene, sentences) in enumerate(scenes.items()):
        pack.scenes.append({"name": pack.s(scene), "first": len(pack.instrs),
                            "count": sum(1 for x in sentences if x.op != "label"),
                            "label_first": len(pack.labels), "scene": scene})
        for s in sentences:
            d = {"op": OP["say"], "flags": 0, "line": s.line,
                 "a": 0, "b": 0, "c": 0, "d": 0, "scene": scene_id, "src": s}
            if s.op == "say":
                d["op"] = OP["say"]
                d["a"] = pack.s(s.args.get("speaker", ""))
                d["b"] = pack.s(s.content)
                d["c"] = len(s.content.encode("utf-8"))
            elif s.op == "changeBg":
                d["op"] = OP["bg"]
                d["a"] = asset_ids[s.content]
                d["d"] = int(s.args.get("duration", DEFAULT_BG_FADE_MS))
                if "next" in s.args:
                    d["flags"] |= F_NEXT
            elif s.op == "changeFigure":
                d["op"] = OP["fig"]
                slot = 1
                if "left" in s.args:
                    slot = 0
                elif "right" in s.args:
                    slot = 2
                d["a"] = slot
                d["b"] = 0xFFFFFFFF if s.content == "none" else asset_ids[s.content]
                d["d"] = int(s.args.get("duration", DEFAULT_FIG_FADE_MS))
                if "next" in s.args:
                    d["flags"] |= F_NEXT
            elif s.op == "bgm":
                d["op"] = OP["bgm"]
                d["a"] = 0xFFFFFFFF if s.content in ("", "none") else asset_ids[s.content]
                d["c"] = int(s.args.get("volume", 100))
                d["d"] = int(s.args.get("enter", 0))
            elif s.op == "playEffect":
                if s.content == "none":
                    d["op"] = OP["stopse"]
                    d["b"] = pack.s(s.args.get("id", ""))
                else:
                    d["op"] = OP["se"]
                    d["a"] = asset_ids[s.content]
                    d["c"] = int(s.args.get("volume", 100))
                    d["b"] = pack.s(s.args.get("id", ""))
                    if "id" in s.args:
                        d["flags"] |= F_LOOP
            elif s.op == "intro":
                d["op"] = OP["intro"]
                d["a"] = pack.s(s.content)
                fs = {"small": 0, "medium": 1, "large": 2}[s.args.get("fontSize", "medium")]
                d["c"] = fs
                if "hold" in s.args:
                    d["flags"] |= F_HOLD
                if "userForward" in s.args:
                    d["flags"] |= F_USERFWD
            elif s.op == "choose":
                d["op"] = OP["choose"]
                ci = choice_by_line[(scene, s.line)]
                d["a"] = pack.choices[ci]["first"]
                d["b"] = pack.choices[ci]["count"]
            elif s.op == "setVar":
                name, _, value = s.content.partition("=")
                d["op"] = OP["setvar"]
                d["a"] = var_id[name]
                d["b"] = pack.s(value)
            elif s.op == "jumpLabel":
                d["op"] = OP["jump"]
                d["a"] = label_pc[scene][s.content]
                d["b"] = scene_id
                if "when" in s.args:
                    v, op, val = parse_when(s.args["when"])
                    d["flags"] |= F_COND
                    d["c"] = var_id[v]
                    d["d"] = pack.s(val)
                    d["cond"] = (v, op, val)
            elif s.op == "label":
                pack.labels.append({"name": pack.s(s.content), "scene": scene_id,
                                    "pc": label_pc[scene][s.content]})
                continue
            elif s.op == "changeScene":
                d["op"] = OP["scene"]
                target = s.content[:-4] if s.content.endswith(".txt") else s.content
                d["a"] = list(scenes).index(target)
            elif s.op == "unlockCg":
                d["op"] = OP["unlock"]
                d["a"] = asset_ids[s.content]
                d["b"] = pack.s(s.args.get("name", s.content))
                d["c"] = pack.s(s.args.get("series", "default"))
                if not any(c["asset"] == asset_ids[s.content] for c in pack.cgs):
                    pack.cgs.append({"asset": asset_ids[s.content],
                                     "name": pack.s(s.args.get("name", s.content)),
                                     "series": pack.s(s.args.get("series", "default"))})
            elif s.op == "pixiInit":
                d["op"] = OP["pixi"]
                d["a"] = 0
            elif s.op == "pixiPerform":
                d["op"] = OP["pixi"]
                d["a"] = 1
            elif s.op == "end":
                d["op"] = OP["end"]
            else:  # pragma: no cover - validate() already rejects
                raise ValueError(f"unhandled {s.op}")
            pack.instrs.append(d)

    # label pc values were recorded relative to the scene start above
    for lab in pack.labels:
        sc = pack.scenes[lab["scene"]]
        assert 0 <= lab["pc"] < sc["count"]
    for ins in pack.instrs:
        if ins["op"] == OP["jump"]:
            sc = pack.scenes[ins["scene"]]
            assert 0 <= ins["a"] < sc["count"], (ins, sc)
        if ins["op"] == OP["choose"]:
            for k in range(ins["b"]):
                o = pack.options[ins["a"] + k]
                assert 0 <= o["pc"] < pack.scenes[o["scene"]]["count"] or o["flags"] & C_GATE

    # ---- meta
    src_manifest = ROOT / "source" / "source-manifest.json"
    src_digest = hashlib.sha256(src_manifest.read_bytes()).hexdigest()
    build_id = int.from_bytes(hashlib.sha256(
        (src_digest + profile["name"]).encode()).digest()[:4], "little")
    pack.meta = [pack.s(x) for x in (
        "Your account has been suspended",
        "yahbs-claude-2026",
        "title.mp3",
        src_digest,
        f"{build_id:08x}",
        profile["name"],
        "Story/art © the original authors; the site stated no license. "
        "Engine semantics: OpenWebGAL/WebGAL. Font: Noto Sans SC (OFL-1.1).",
    )]

    # ---- serialise
    strings = bytes(pack.strings)
    instr_blob = b"".join(INSTR.pack(i["op"], i["flags"], i["line"], i["a"], i["b"],
                                    i["c"], i["d"], 0) for i in pack.instrs)
    scene_blob = b"".join(SCENE.pack(s["name"], s["first"], s["count"], s["label_first"])
                          for s in pack.scenes)
    label_blob = b"".join(LABEL.pack(l["name"], l["scene"], l["pc"]) for l in pack.labels)
    choice_blob = b"".join(CHOICE.pack(o["text"], o["scene"], o["pc"], o["flags"])
                           for o in pack.options)
    asset_blob = b"".join(ASSET.pack(
        a["name_off"], a["data_off"], a["data_len"], a["crc"],
        a["stored_w"], a["stored_h"], a["src_w"], a["src_h"],
        a["anchor_x"], a["anchor_y"], a["strip_h"], a["strip_count"],
        a["samples"], a["pre_skip"], a["kind"], a["flags"],
        a["rate"], a["bitrate"]) + b"\x00" * 20 for a in pack.assets)
    cg_blob = b"".join(CG.pack(c["asset"], c["name"], c["series"]) for c in pack.cgs)
    var_blob = b"".join(struct.pack("<I", v) for v in pack.vars)
    meta_blob = b"".join(struct.pack("<I", v) for v in pack.meta)
    media = bytes(pack.media)

    sections = [
        (SEC["strings"], strings, len(pack._str)),
        (SEC["instr"], instr_blob, len(pack.instrs)),
        (SEC["scenes"], scene_blob, len(pack.scenes)),
        (SEC["labels"], label_blob, len(pack.labels)),
        (SEC["choices"], choice_blob, len(pack.options)),
        (SEC["assets"], asset_blob, len(pack.assets)),
        (SEC["media"], media, len(media)),
        (SEC["meta"], meta_blob, len(pack.meta)),
        (SEC["cgs"], cg_blob, len(pack.cgs)),
        (SEC["vars"], var_blob, len(pack.vars)),
    ]
    offset = HEADER_SIZE + SEC_HDR.size * len(sections)
    directory = bytearray()
    payload = bytearray()
    for kind, blob, count in sections:
        off = offset + len(payload)
        directory += SEC_HDR.pack(kind, off, count, len(blob))
        payload += blob
        while len(payload) % 4:
            payload += b"\x00"
    total = HEADER_SIZE + len(directory) + len(payload)
    import zlib
    crc = zlib.crc32(payload) & 0xFFFFFFFF
    header = bytearray(HEADER_SIZE)
    struct.pack_into("<4sHHIIIIIIIIII16s", header, 0, MAGIC, VERSION, HEADER_SIZE,
                     total, len(sections), len(pack.instrs), len(pack.scenes),
                     len(pack.assets), len(strings), build_id, crc,
                     zlib.crc32(src_manifest.read_bytes()) & 0xFFFFFFFF, 0,
                     hashlib.sha256(src_manifest.read_bytes()).digest()[:16])
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_bytes(bytes(header) + bytes(directory) + bytes(payload))
    pack_sha = hashlib.sha256(out.read_bytes()).hexdigest()

    # ---- flow closure: 12 simplified-Chinese paths
    flow = enumerate_flow(scenes, info, labels)
    report.update({
        "pack": {"path": str(out), "bytes": total, "sha256": pack_sha,
                 "build_id": f"{build_id:08x}", "source_digest": src_digest,
                 "profile": profile, "sections": [
                     {"kind": s[0], "bytes": len(s[1]), "count": s[2]} for s in sections],
                 "media_bytes": len(media)},
        "counts": {"instructions": len(pack.instrs), "scenes": len(pack.scenes),
                   "labels": len(pack.labels), "choices": len(pack.choices),
                   "options": len(pack.options), "assets": len(pack.assets),
                   "cgs": len(pack.cgs), "vars": var_names},
        "flow": flow,
        "text": text_stats(scenes),
    })
    return report


def text_stats(scenes) -> dict:
    import unicodedata
    chars = set()
    say_bytes = 0
    lines = 0
    for sentences in scenes.values():
        for s in sentences:
            if s.op in ("say", "intro"):
                text = s.content
                chars |= {c for c in text if c not in "\r\n\t"}
                say_bytes += len(text.encode("utf-8"))
                lines += 1
    return {"chars": len(chars), "bytes": say_bytes, "dialog_units": lines,
            "cjk": sum(1 for c in chars if unicodedata.east_asian_width(c) in "WF")}


def enumerate_flow(scenes, info, labels) -> dict:
    """Run the same opcode semantics over every Simplified-Chinese choice path."""
    def run(picks):
        vars = {"night": "none", "skin": "none"}
        scene, pc = "start", 0
        picks = iter(picks)
        visited = set()
        says = 0
        for _ in range(20000):
            ins = scenes[scene][pc]
            visited.add((scene, pc))
            when = ins.args.get("when")
            if when:
                v, op, val = parse_when(when)
                if not ((vars.get(v) == val) if op == "==" else (vars.get(v) != val)):
                    pc += 1
                    continue
            if ins.op == "say":
                says += 1; pc += 1
            elif ins.op == "label":
                pc += 1
            elif ins.op == "setVar":
                k, _, v = ins.content.partition("="); vars[k] = v; pc += 1
            elif ins.op == "jumpLabel":
                pc = labels[scene][ins.content]
            elif ins.op == "changeScene":
                scene = ins.content[:-4] if ins.content.endswith(".txt") else ins.content
                pc = 0
            elif ins.op == "choose":
                opts = ins.content.split("|")
                i = next(picks)
                text, target = opts[i].rsplit(":", 1)
                if target.startswith(("en/", "zh_TW/")):
                    raise AssertionError("port must not enter translated scenes")
                if target.endswith(".txt"):
                    scene = target[:-4]; pc = 0
                else:
                    pc = labels[scene][target]
            elif ins.op == "end":
                return scene, says, visited, dict(vars)
            else:
                pc += 1
        raise AssertionError("flow did not terminate")

    outcomes = {}
    reached = set()
    for skin, night, ending in itertools.product(range(3), range(2), range(2)):
        scene, says, visited, vars = run([0, skin, night, ending])
        reached |= visited
        key = f"skin{skin}-night{night}-end{ending}"
        outcomes[key] = {"scene": scene, "says": says, "vars": vars}
    total = sum(len(v) for v in scenes.values())
    unreachable = []
    for scene, sentences in scenes.items():
        for pc, ins in enumerate(sentences):
            if (scene, pc) not in reached:
                unreachable.append({"scene": scene, "pc": pc, "line": ins.line,
                                    "op": ins.op, "content": ins.content})
    # good_end has an unconditional `jumpLabel:beach_end` fallback after three
    # exhaustive -when jumps; no Simplified-Chinese path can reach it.
    expected = [u for u in unreachable if u["scene"] == "good_end"
                and u["op"] == "jumpLabel" and u["content"] == "beach_end"]
    return {"paths": outcomes, "outcomes": {
                "good_end": sum(1 for o in outcomes.values() if o["scene"] == "good_end"),
                "bad_end": sum(1 for o in outcomes.values() if o["scene"] == "bad_end")},
            "instructions": total, "reached_instructions": len(reached),
            "unreachable": unreachable,
            "unreachable_is_known_fallback": len(expected) == len(unreachable) and len(expected) <= 1,
            "all_reached": len(reached) == total}


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--out", default=str(ROOT / "build" / "yahbs.pack"))
    ap.add_argument("--report", default=str(ROOT / "build" / "pack_report.json"))
    ap.add_argument("--jpeg-quality", type=int, default=85)
    ap.add_argument("--audio-rate", type=int, default=24000)
    ap.add_argument("--bgm-bitrate", type=int, default=32000)
    ap.add_argument("--se-bitrate", type=int, default=32000)
    ap.add_argument("--name", default="std")
    ap.add_argument("--ffmpeg", required=True)
    args = ap.parse_args()
    profile = {"name": f"{args.name}-q{args.jpeg_quality}-a{args.audio_rate // 1000}k"
                        f"-b{args.bgm_bitrate // 1000}k",
               "jpeg_quality": args.jpeg_quality, "audio_rate": args.audio_rate,
               "bgm_bitrate": args.bgm_bitrate, "se_bitrate": args.se_bitrate}
    t0 = time.time()
    report = build(ROOT / "source" / "raw", Path(args.out), profile, args.ffmpeg)
    report["elapsed_s"] = round(time.time() - t0, 1)
    write_json(Path(args.report), report)
    p = report["pack"]
    print(f"pack {p['bytes']} B sha256={p['sha256']} id={p['build_id']} "
          f"instr={report['counts']['instructions']} assets={report['counts']['assets']}")
    print(f"flow {report['flow']['outcomes']} all_reached={report['flow']['all_reached']}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
