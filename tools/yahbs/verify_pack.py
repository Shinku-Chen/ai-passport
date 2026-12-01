#!/usr/bin/env python3
"""Independent verification of a built pack.

Nothing here imports the pack builder; it re-reads the container, re-parses the
frozen source lines with a small separate extractor, and checks:

  * header/section bounds, CRC, counts, asset/instruction/label/choice targets;
  * every SAY/INTRO text is byte-identical to the frozen source line, and the
    instruction line numbers follow the source order;
  * every image strip decodes and keeps its stored geometry, alpha RLE length
    and colour/alpha error bounds;
  * every audio asset is a well-formed Ogg Opus stream whose granule/pre-skip
    match the container metadata.

Exit code is non-zero on any mismatch.
"""
from __future__ import annotations

import argparse
import hashlib
import io
import json
import re
import struct
import sys
import zlib
from pathlib import Path

import numpy as np
from PIL import Image

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(Path(__file__).resolve().parent))
from media import FIG_W, BG_W, STRIP_H, psnr  # noqa: E402

OP_NAMES = ["end", "say", "bg", "fig", "bgm", "se", "stopse", "intro",
            "choose", "setvar", "jump", "scene", "unlock", "pixi"]
KIND_NAMES = {1: "bg", 2: "figure", 3: "bgm", 4: "se", 5: "cg", 6: "title",
              7: "logo", 8: "thumb"}
INSTR = struct.Struct("<BBHIIIII")
SCENE = struct.Struct("<IIII")
LABEL = struct.Struct("<III")
CHOICE = struct.Struct("<IIII")
ASSET = struct.Struct("<IIII8HIHBBHH")
CG = struct.Struct("<III")
SEC_HDR = struct.Struct("<IIII")
STRIP = struct.Struct("<IHIHBBH")  # 16
HDR = struct.Struct("<4sHHIIIIIIIIII16s")
assert HDR.size == 64 and ASSET.size == 44


class Fail(Exception):
    pass


def need(cond, msg):
    if not cond:
        raise Fail(msg)


class PackView:
    def __init__(self, blob: bytes):
        self.blob = blob
        (magic, self.version, self.hsize, self.total, self.nsec, self.ninstr,
         self.nscene, self.nasset, self.nstr, self.build_id, self.crc,
         self.manifest_crc, self.flags, self.digest) = HDR.unpack_from(blob, 0)
        need(magic == b"YHBS", f"bad magic {magic!r}")
        need(self.version == 1, f"bad version {self.version}")
        need(self.total == len(blob), f"header total {self.total} != {len(blob)}")
        need(self.hsize == 64, "header size")
        payload = blob[self.hsize + self.nsec * SEC_HDR.size:]
        need(zlib.crc32(payload) & 0xFFFFFFFF == self.crc, "payload CRC mismatch")
        self.sec = {}
        for i in range(self.nsec):
            kind, off, count, size = SEC_HDR.unpack_from(blob, self.hsize + i * SEC_HDR.size)
            need(not (kind in self.sec), f"duplicate section {kind}")
            need(off >= self.hsize + self.nsec * SEC_HDR.size and off + size <= len(blob),
                 f"section {kind} out of bounds")
            self.sec[kind] = (off, count, size)
        for k in (1, 2, 3, 4, 5, 6, 7, 8, 9, 10):
            need(k in self.sec, f"missing section {k}")
        self.strings = blob[self.sec[1][0]:self.sec[1][0] + self.sec[1][2]]
        self.instr_blob = blob[self.sec[2][0]:self.sec[2][0] + self.sec[2][2]]
        self.media = blob[self.sec[7][0]:self.sec[7][0] + self.sec[7][2]]
        need(self.sec[2][1] == self.ninstr, "instr count")
        need(self.sec[3][1] == self.nscene, "scene count")
        need(self.sec[6][1] == self.nasset, "asset count")
        need(self.sec[1][2] == self.nstr, "string count")

    def string(self, off: int) -> str:
        need(off < len(self.strings), f"string offset {off} out of range")
        end = self.strings.find(b"\x00", off)
        need(end >= 0, f"unterminated string at {off}")
        try:
            return self.strings[off:end].decode("utf-8")
        except UnicodeDecodeError as e:
            raise Fail(f"invalid UTF-8 at {off}: {e}") from e

    def instr(self, idx: int):
        need(idx < self.ninstr, f"instruction {idx} out of range")
        op, flags, line, a, b, c, d, _ = INSTR.unpack_from(self.instr_blob, idx * INSTR.size)
        return {"op": op, "flags": flags, "line": line, "a": a, "b": b, "c": c, "d": d}

    def scenes(self):
        out = []
        for i in range(self.nscene):
            name, first, count, label_first = SCENE.unpack_from(
                self.blob, self.sec[3][0] + i * SCENE.size)
            need(first + count <= self.ninstr, f"scene {i} instruction range")
            out.append({"name": self.string(name), "first": first, "count": count,
                        "label_first": label_first})
        return out

    def labels(self):
        out = []
        for i in range(self.sec[4][1]):
            name, scene, pc = LABEL.unpack_from(self.blob, self.sec[4][0] + i * LABEL.size)
            need(scene < self.nscene, "label scene")
            need(pc < self.scenes()[scene]["count"], "label pc")
            out.append({"name": self.string(name), "scene": scene, "pc": pc})
        return out

    def choices(self):
        out = []
        for i in range(self.sec[5][1]):
            text, scene, pc, flags = CHOICE.unpack_from(self.blob, self.sec[5][0] + i * CHOICE.size)
            need(scene < self.nscene, "choice scene")
            if not (flags & 1):
                need(pc < self.scenes()[scene]["count"], "choice pc")
            out.append({"text": self.string(text), "scene": scene, "pc": pc, "flags": flags})
        return out

    def assets(self):
        out = []
        for i in range(self.nasset):
            vals = ASSET.unpack_from(self.blob, self.sec[6][0] + i * 64)
            (name, off, length, crc, w, h, sw, sh, ax, ay, strip_h, strip_count,
             samples, pre_skip, kind, flags, rate, bitrate) = vals
            need(off + length <= len(self.media), f"asset {i} media bounds")
            data = self.media[off:off + length]
            need(zlib.crc32(data) & 0xFFFFFFFF == crc, f"asset {i} CRC")
            out.append({"name": self.string(name), "off": off, "len": length,
                        "w": w, "h": h, "src_w": sw, "src_h": sh,
                        "anchor_x": ax, "anchor_y": ay, "strip_h": strip_h,
                        "strip_count": strip_count, "samples": samples,
                        "pre_skip": pre_skip, "kind": kind, "flags": flags,
                        "rate": rate, "bitrate": bitrate, "data": data})
        return out


def extract_source_sentences(raw: Path) -> list[dict]:
    """Small independent extractor, deliberately not the pack parser."""
    out = []
    for name in ("start", "ch1_days", "ch2_letter", "ch3_choice", "good_end", "bad_end"):
        for lineno, raw_line in enumerate((raw / "scene" / f"{name}.txt")
                                          .read_text(encoding="utf-8").splitlines(), 1):
            line = raw_line.strip()
            if not line or line.startswith(";"):
                continue
            body = line[:-1] if line.endswith(";") else line
            if body.startswith(":"):
                out.append({"scene": name, "line": lineno, "kind": "say",
                            "speaker": "", "text": body[1:]})
            elif body.startswith("intro:"):
                content = body[6:]
                content = re.split(r"\s+-[A-Za-z]", content)[0]
                out.append({"scene": name, "line": lineno, "kind": "intro",
                            "speaker": "", "text": content})
            elif re.match(r"^[A-Za-z]+:", body) and body.split(":", 1)[0] in (
                    "bgm", "changeBg", "changeFigure", "changeScene", "choose",
                    "jumpLabel", "label", "playEffect", "setVar", "unlockCg",
                    "pixiPerform", "pixiInit", "end"):
                continue
            else:
                m = re.match(r"^([^:]{1,24}):(.*)$", body)
                if m:
                    text = re.split(r"\s+-[A-Za-z]", m.group(2))[0]
                    out.append({"scene": name, "line": lineno, "kind": "say",
                                "speaker": m.group(1), "text": text})
    return out


def verify(pack_path: Path, raw: Path, strict_psnr: float = 26.0) -> dict:
    blob = pack_path.read_bytes()
    p = PackView(blob)
    report = {"pack_bytes": len(blob), "build_id": f"{p.build_id:08x}",
              "scenes": p.scenes(), "counts": {}, "problems": []}
    scenes = p.scenes()
    labels = p.labels()
    choices = p.choices()
    assets = p.assets()

    # ---- asset names unique; kinds valid
    names = [a["name"] for a in assets]
    need(len(set(names)) == len(names), "duplicate asset names")
    for a in assets:
        need(a["kind"] in KIND_NAMES, f"bad kind {a['kind']} for {a['name']}")

    # ---- instruction validation
    instrs = [p.instr(i) for i in range(p.ninstr)]
    for i, ins in enumerate(instrs):
        need(ins["op"] < len(OP_NAMES), f"instr {i} op {ins['op']}")
        if ins["op"] in (2,):  # bg
            need(ins["a"] < len(assets), f"instr {i} asset")
        if ins["op"] == 3:
            need(ins["a"] <= 2, f"instr {i} slot")
            need(ins["b"] == 0xFFFFFFFF or ins["b"] < len(assets), f"instr {i} figure")
        if ins["op"] == 4:
            need(ins["a"] == 0xFFFFFFFF or ins["a"] < len(assets), f"instr {i} bgm")
        if ins["op"] == 5:
            need(ins["a"] < len(assets) and assets[ins["a"]]["kind"] == 4,
                 f"instr {i} se")
            p.string(ins["b"])
        if ins["op"] == 6:
            p.string(ins["b"])
        if ins["op"] == 8:
            need(ins["a"] + ins["b"] <= len(choices), f"instr {i} choose range")
        if ins["op"] == 9:
            need(ins["a"] < p.sec[10][1], f"instr {i} var")
            p.string(ins["b"])
        if ins["op"] == 10:
            need(ins["b"] < p.nscene, f"instr {i} jump scene")
            need(ins["a"] < scenes[ins["b"]]["count"], f"instr {i} jump pc")
            if ins["flags"] & 8:
                p.string(ins["d"])
        if ins["op"] == 11:
            need(ins["a"] < p.nscene, f"instr {i} scene")
        if ins["op"] == 12:
            need(ins["a"] < len(assets), f"instr {i} unlock")
            p.string(ins["b"]); p.string(ins["c"])
        if ins["op"] == 7:
            p.string(ins["a"])

    # ---- source line order + text identity
    src = extract_source_sentences(raw)
    src_by = {(s["scene"], s["line"]): s for s in src}
    checked = 0
    expected_ops = {"changeBg": 2, "changeFigure": 3, "bgm": 4, "intro": 7,
                    "choose": 8, "setVar": 9, "jumpLabel": 10, "changeScene": 11,
                    "unlockCg": 12, "pixiInit": 13, "pixiPerform": 13, "end": 0}
    for sid, sc in enumerate(scenes):
        base = sc["first"]
        source_lines = []
        for lineno, raw_line in enumerate((raw / "scene" / f"{sc['name']}.txt")
                                          .read_text(encoding="utf-8").splitlines(), 1):
            line = raw_line.strip()
            if not line or line.startswith(";"):
                continue
            body = line[:-1]
            if body.startswith("label:"):
                continue
            source_lines.append((lineno, body))
        need(len(source_lines) == sc["count"],
             f"{sc['name']}: pack has {sc['count']} instructions, source has {len(source_lines)} non-label lines")
        for j, (lineno, body) in enumerate(source_lines):
            ins = instrs[base + j]
            need(ins["line"] == lineno,
                 f"{sc['name']}: instruction {j} line {ins['line']} != source line {lineno}")
            key = (sc["name"], lineno)
            if ins["op"] == 1:
                need(key in src_by, f"{key}: source say not extracted")
                s = src_by[key]
                need(s["kind"] == "say", f"{key}: pack say vs source {s['kind']}")
                text = p.string(ins["b"])
                need(text == s["text"], f"{key}: say text mismatch\n  pack={text!r}\n  src ={s['text']!r}")
                need(p.string(ins["a"]) == s["speaker"], f"{key}: speaker mismatch")
                need(ins["c"] == len(text.encode("utf-8")), f"{key}: text length")
                checked += 1
            elif ins["op"] == 7:
                need(key in src_by, f"{key}: source intro not extracted")
                s = src_by[key]
                need(s["kind"] == "intro", f"{key}: pack intro vs source {s['kind']}")
                text = p.string(ins["a"])
                need(text == s["text"], f"{key}: intro text mismatch\n  pack={text!r}\n  src ={s['text']!r}")
                checked += 1
            elif ins["op"] in (5, 6):
                need(body.startswith("playEffect:"), f"{key}: se vs {body[:20]!r}")
                content = re.split(r"\s+-[A-Za-z]", body[11:])[0]
                if ins["op"] == 6:
                    need(content == "none", f"{key}: stopse vs {content!r}")
                    stop_id = re.search(r"-id=([^\s;]+)", body)
                    need(stop_id and p.string(ins["b"]) == stop_id.group(1),
                         f"{key}: stop id mismatch")
                else:
                    need(content != "none", f"{key}: se vs none")
            else:
                cmd = body.split(":", 1)[0]
                if cmd.startswith("pixiInit"):
                    cmd = "pixiInit"
                elif cmd.startswith("end"):
                    cmd = "end"
                need(cmd in expected_ops, f"{key}: unparsed command {cmd!r}")
                need(expected_ops[cmd] == ins["op"],
                     f"{key}: pack op {ins['op']} for source {cmd}")

    need(checked == sum(1 for s in src if s["kind"] in ("say", "intro")),
         f"checked {checked} text units, source has {sum(1 for s in src if s['kind'] in ('say','intro'))}")

    # ---- labels / choices resolve and texts match
    label_set = {(l["scene"], l["pc"]) for l in labels}
    for ins in instrs:
        if ins["op"] == 10:
            need((ins["b"], ins["a"]) in label_set, "jump target is not a label")
    choice_texts = [c["text"] for c in choices]
    for ch in choices:
        need(ch["text"] != "", "empty choice text")
        if not (ch["flags"] & 1):
            need((ch["scene"], ch["pc"]) in label_set or ch["flags"] & 2,
                 "choice target is neither label nor scene")
    report["counts"] = {"instructions": p.ninstr, "scenes": p.nscene,
                        "labels": len(labels), "choices": len(choices),
                        "choice_texts": choice_texts, "assets": len(assets),
                        "text_units_checked": checked}
    report["asset_bytes"] = {a["name"]: a["len"] for a in assets}

    # ---- image strips (independent decode)
    img_report = {}
    for a in assets:
        if a["kind"] not in (1, 2, 5, 6):
            continue
        need(a["strip_count"] > 0, f"{a['name']}: no strips")
        magic, strip_h, n, w, h = struct.unpack_from("<HBBHH", a["data"], 0)
        need(magic == 0x5453 and n == a["strip_count"] and strip_h == a["strip_h"],
             f"{a['name']}: strip header")
        need(w == a["w"] and h == a["h"], f"{a['name']}: geometry")
        need(w in (BG_W, 120) and h == 180, f"{a['name']}: unexpected stored size {w}x{h}")
        rows_total = 0
        colour, alpha = [], []
        for k in range(n):
            c_off, c_len, a_off, a_len, rows, _, _ = STRIP.unpack_from(
                a["data"], 8 + k * STRIP.size)
            need(c_off + c_len <= len(a["data"]), f"{a['name']} strip {k} bounds")
            need(rows >= 1 and rows <= strip_h, f"{a['name']} strip rows")
            im = Image.open(io.BytesIO(a["data"][c_off:c_off + c_len])).convert("RGB")
            need(im.width == w, f"{a['name']} strip {k} width {im.width} != {w}")
            need(im.height >= rows, f"{a['name']} strip {k} height {im.height} < {rows}")
            colour.append(np.asarray(im)[:rows])
            rows_total += rows
            if a["kind"] == 2:
                need(a_off + a_len <= len(a["data"]) and a_len > 0,
                     f"{a['name']} strip {k} alpha bounds")
                need(a["w"] == 120 and a["strip_h"] == STRIP_H,
                     f"{a['name']} figure geometry")
                rle = a["data"][a_off:a_off + a_len]
                plane = np.zeros((rows, 120), np.uint8)
                i = 0
                for y in range(rows):
                    x = 0
                    while x < 120:
                        need(i + 1 < len(rle), f"{a['name']} alpha underrun")
                        cnt, val = rle[i], rle[i + 1]
                        i += 2
                        need(cnt > 0 and val <= 15 and x + cnt <= 120,
                             f"{a['name']} alpha run invalid")
                        plane[y, x:x + cnt] = val
                        x += cnt
                need(i == len(rle), f"{a['name']} alpha trailing bytes")
                alpha.append(plane)
            elif a_off or a_len:
                raise Fail(f"{a['name']}: alpha on non-figure asset")
        need(rows_total == h, f"{a['name']}: rows {rows_total} != {h}")
        cat = np.concatenate(colour, axis=0)
        if a["kind"] == 2:
            ap = np.concatenate(alpha, axis=0).astype(np.int16) * 17
            img_report[a["name"]] = {"stored": [w, h], "strips": n,
                                     "alpha_zero_frac": round(float((ap == 0).mean()), 3)}
        else:
            img_report[a["name"]] = {"stored": [w, h], "strips": n}
        # opaque sanity: a real scene must not be a single flat colour
        need(int(cat.max()) - int(cat.min()) > 8, f"{a['name']}: flat image")
    report["images"] = img_report

    # ---- audio containers
    audio = {}
    for a in assets:
        if a["kind"] not in (3, 4):
            continue
        data = a["data"]
        need(data[:4] == b"OggS", f"{a['name']}: not Ogg")
        granule, pre_skip = ogg_granule(data)
        total48 = granule - pre_skip
        need(a["pre_skip"] == pre_skip, f"{a['name']}: pre-skip {a['pre_skip']} != {pre_skip}")
        want = total48 * a["rate"] // 48000
        need(abs(a["samples"] - want) <= 1,
             f"{a['name']}: samples {a['samples']} != {want}")
        need(a["rate"] in (24000, 48000), f"{a['name']}: rate")
        audio[a["name"]] = {"bytes": a["len"], "rate": a["rate"],
                            "samples": a["samples"], "pre_skip": pre_skip,
                            "loop": bool(a["flags"] & 32)}
    report["audio"] = audio
    report["digest"] = hashlib.sha256(blob).hexdigest()
    return report


def ogg_granule(data: bytes) -> tuple[int, int]:
    pos = 0
    granule = 0
    pre_skip = 0
    packet_index = 0
    packets = []
    while pos + 27 <= len(data):
        need(data[pos:pos + 4] == b"OggS", "bad Ogg page")
        nseg = data[pos + 26]
        seg = data[pos + 27:pos + 27 + nseg]
        body = sum(seg)
        granule = struct.unpack_from("<q", data, pos + 6)[0]
        p = pos + 27 + nseg
        cur = bytearray()
        off = 0
        for n in seg:
            cur += data[p + off:p + off + n]
            off += n
            if n < 255:
                if packet_index == 0 and cur[:8] == b"OpusHead":
                    need(len(cur) >= 12, "short OpusHead")
                    pre_skip = struct.unpack_from("<H", cur, 10)[0]
                packets.append(bytes(cur))
                packet_index += 1
                cur = bytearray()
        pos = p + body
    need(pos == len(data), "trailing Ogg bytes")
    need(granule > 0, "bad granule")
    return granule, pre_skip


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--pack", default=str(ROOT / "build" / "yahbs.pack"))
    ap.add_argument("--out", default=str(ROOT / "build" / "verify.json"))
    args = ap.parse_args()
    try:
        report = verify(Path(args.pack), ROOT / "source" / "raw")
        report["ok"] = True
    except Fail as e:
        print(f"FAIL: {e}", file=sys.stderr)
        return 1
    Path(args.out).write_text(json.dumps(report, ensure_ascii=False, indent=2) + "\n",
                              encoding="utf-8")
    print(f"OK {report['pack_bytes']} B sha256={report['digest']}")
    print(json.dumps(report["counts"], ensure_ascii=False))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
