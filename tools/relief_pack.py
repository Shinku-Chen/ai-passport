#!/usr/bin/env python3
"""Re:LieF RW5 (pinned 503c43c) -> AI Passport reader packs.

Reads only the pinned source checkout. Does not execute upstream tools, does not
network, and does not write into the source. The near-scope pack contains the
prologue through the first branch plus chapter 1's next scene; all 91 chapter
records and both gallery modes are retained as metadata, with unpacked nodes and
CG variants explicitly marked NONE so the reader can show a source-backed GATE
instead of inventing content.
"""
from __future__ import annotations
import argparse, array, hashlib, io, json, math, re, struct, subprocess, sys, zlib
from pathlib import Path
from PIL import Image

sys.stdout.reconfigure(encoding="utf-8", errors="replace")
NONE = 0xffffffff
SCOPE_END = 0xfffe
COND = {"==": 1, "!=": 2, "<": 3, "<=": 4, ">": 5, ">=": 6}
AND = 7
NOT = 8
VERSION = 3
SCRIPT_MAGIC = b"RELSC3\0\0"
IMAGE_MAGIC = b"RELIM3\0\0"
EXPECTED_COMMIT = "503c43c7e3a16dc60640fd6c9a097c6ff3965600"
NEAR_NODES = ("1_0", "1_1", "1_2", "1_2_choice_1", "1_2_choice_2",
              "1_2_choice_after", "1_3", "2_6_選択合流")
ROUTE_LABEL = {"common": "共通", "hinako": "日向子", "ruka": "流花",
               "momo": "萌萌", "ai": "艾/真结局", "memories": "回想"}


def crc(data: bytes) -> int:
    return zlib.crc32(data) & NONE


def p32(*v: int) -> bytes:
    return struct.pack("<" + "I" * len(v), *(x & NONE for x in v))


def sha(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def js_graph(path: Path) -> dict:
    text = path.read_text("utf-8")
    body = text.split("=", 1)[1].strip().rstrip(";")
    return json.loads(body)


class Strings:
    def __init__(self) -> None:
        self.data = bytearray(b"\0")
        self.offsets = {"": 0}
        self.chars: set[str] = set()

    def add(self, s: str) -> int:
        s = str(s or "")
        self.chars.update(s)
        if s not in self.offsets:
            self.offsets[s] = len(self.data)
            self.data.extend(s.encode("utf-8") + b"\0")
        return self.offsets[s]


class Media:
    def __init__(self, src: Path) -> None:
        self.src = src
        self.images: list[dict] = []
        self.keys: dict[tuple, int] = {}
        self.meta: list[dict] = []
        self.ops: list[tuple[int, int, int]] = []
        self.audio: list[tuple[int, int, bytes, int, int, int]] = []

    def image(self, path: str, crop=None, sprite: bool = False) -> int:
        if not path:
            return NONE
        key = (path, tuple(crop) if crop else None, sprite)
        if key in self.keys:
            return self.keys[key]
        f = self.src / "src" / path.lstrip("/")
        if not f.is_file():
            raise ValueError(f"Missing image: {path}")
        if sprite:
            rec = self._indexed(f, crop)
        else:
            data = f.read_bytes()
            with Image.open(io.BytesIO(data)) as im:
                w, h = im.size
                if im.format != "JPEG":
                    raise ValueError(f"Non-JPEG background/CG: {path} ({im.format})")
            if not (data.startswith(b"\xff\xd8") and data.endswith(b"\xff\xd9")):
                raise ValueError(f"JPEG markers invalid: {path}")
            rec = {"kind": 0, "w": w, "h": h, "data": data, "crc": crc(data)}
        rec["bytes"] = (len(rec["data"]) if rec["kind"] == 0
                        else len(rec["palette"]) + 12 + 8 * len(rec["blocks"])
                        + sum(map(len, rec["blocks"])))
        idx = len(self.images)
        self.keys[key] = idx
        self.images.append(rec)
        self.meta.append({"id": idx, "source": path, "crop": crop,
                          "sprite": sprite, "size": [rec["w"], rec["h"]]})
        return idx

    def _indexed(self, f: Path, crop) -> dict:
        with Image.open(f) as im:
            im = im.convert("RGBA")
            if crop:
                im = im.crop(crop)
            w, h = im.size
            colors = im.getcolors(maxcolors=1 << 24)
            if not colors or len(colors) > 256:
                raise ValueError(f"Indexed image exceeds 256 colours: {f}")
            palette = sorted((c for _, c in colors), key=lambda c: (c[3], c[0], c[1], c[2], c))
            index = {c: i for i, c in enumerate(palette)}
            raw = bytes(index[c] for c in im.getdata())
        blocks = [zlib.compress(raw[y * w:min(h, y + 8) * w], 9)
                  for y in range(0, h, 8)]
        pal = b"".join(bytes(c) for c in palette)
        return {"kind": 1, "w": w, "h": h, "palette": pal, "blocks": blocks,
                "crc": crc(raw)}

    def add_op(self, frame_count: int, duration_ms: int) -> dict:
        frames = []
        for i in range(frame_count):
            path = f"/common/opening/{i // 48:02d}/{i % 48:02d}.jpg"
            frames.append(self.image(path))
        step = 200
        for i, image in enumerate(frames):
            start = i * step
            end = (i + 1) * step if i + 1 < len(frames) else duration_ms
            if end <= start:
                raise ValueError("OP duration too short for frame count")
            self.ops.append((image, start, end - start))
        return {"sourceFrames": frame_count, "outputFrames": len(frames),
                "sourceFps": 5, "targetFps": 5, "durationMs": duration_ms}

    def add_audio(self, strings: Strings, mode: str = "ima") -> list[dict]:
        report = []
        if mode == "opus":
            # Preserve the exact source Ogg Opus bytes. Durations are taken from
            # the pinned stream's measured granule duration (same values used by
            # the development IMA report).
            durations = {"title": 174953, "opening": 112710}
            for name in ("title", "opening"):
                source = self.src / f"src/common/{name}-bgm.opus"
                data = source.read_bytes()
                self.audio.append((2, strings.add(name), data, durations[name], 48000, 2))
                report.append({"name": name, "sourceBytes": source.stat().st_size,
                               "durationMs": durations[name], "packedBytes": len(data),
                               "rate": 48000, "channels": 2,
                               "codec": "Ogg Opus source bytes (fixed-point decoder)"})
            return report
        try:
            import imageio_ffmpeg
            ffmpeg = imageio_ffmpeg.get_ffmpeg_exe()
        except ImportError:
            ffmpeg = "ffmpeg"
        for name in ("title", "opening"):
            source = self.src / f"src/common/{name}-bgm.opus"
            r = subprocess.run([ffmpeg, "-v", "error", "-i", str(source), "-f", "s16le",
                                "-ac", "1", "-ar", "16000", "-"], capture_output=True, check=True)
            samples = array.array("h")
            samples.frombytes(r.stdout)
            if sys.byteorder != "little":
                samples.byteswap()
            data = ima_encode(samples)
            duration = round(len(samples) * 1000 / 16000)
            self.audio.append((1, strings.add(name), data, duration, 16000, 1))
            report.append({"name": name, "sourceBytes": source.stat().st_size,
                           "durationMs": duration, "packedBytes": len(data),
                           "rate": 16000, "codec": "IMA ADPCM mono (development)"})
        return report

    def serialize(self, title_images: list[int], title_logo: int) -> bytes:
        image_off = 128
        op_off = image_off + 32 * len(self.images)
        audio_off = op_off + 12 * len(self.ops)
        blob = bytearray(audio_off + 32 * len(self.audio))
        records = []
        for im in self.images:
            off = len(blob)
            if im["kind"] == 0:
                blob.extend(im["data"])
            else:
                blocks = im["blocks"]
                palette = im["palette"]
                blob.extend(p32(len(palette) // 4, 8, len(blocks)))
                blob.extend(palette)
                table = len(blob)
                blob.extend(b"\0" * (8 * len(blocks)))
                for i, b in enumerate(blocks):
                    struct.pack_into("<II", blob, table + i * 8, len(blob), len(b))
                    blob.extend(b)
            records.append((im["kind"], im["w"], im["h"], off, len(blob) - off,
                            crc(blob[off:]), 0, 0))
        for i, r in enumerate(records):
            struct.pack_into("<8I", blob, image_off + i * 32, *r)
        for i, r in enumerate(self.ops):
            struct.pack_into("<3I", blob, op_off + i * 12, *r)
        for i, (kind, name, data, dur, rate, ch) in enumerate(self.audio):
            off = len(blob)
            blob.extend(data)
            struct.pack_into("<8I", blob, audio_off + i * 32, kind, name, off,
                             len(data), dur, rate, ch, crc(data))
        fields = [VERSION, len(blob), 0, len(self.images), image_off,
                  len(self.ops), op_off, len(self.audio), audio_off,
                  *title_images, title_logo]
        blob[:8] = IMAGE_MAGIC
        struct.pack_into("<" + "I" * len(fields), blob, 8, *fields)
        struct.pack_into("<I", blob, 16, crc(blob))
        return bytes(blob)


IMA_STEPS = (7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37,
             41, 45, 50, 55, 60, 66, 73, 80, 88, 97, 107, 118, 130, 143, 157, 173,
             190, 209, 230, 253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658,
             724, 796, 876, 963, 1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066,
             2272, 2499, 2749, 3024, 3327, 3660, 4026, 4428, 4871, 5358, 5894,
             6484, 7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899, 15289,
             16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767)
IMA_INDEX = (-1, -1, -1, -1, 2, 4, 6, 8)


def ima_encode(samples) -> bytes:
    result = bytearray()
    idx = 0
    for pos in range(0, len(samples), 256):
        chunk = list(samples[pos:pos + 256])
        chunk.extend([chunk[-1]] * (256 - len(chunk)))
        pred = chunk[0]
        result.extend(struct.pack("<hBB", pred, idx, 0))
        nibbles = []
        for val in chunk[1:]:
            step = IMA_STEPS[idx]
            delta = val - pred
            code = 8 if delta < 0 else 0
            delta = abs(delta)
            diff = step >> 3
            for bit, threshold in ((4, step), (2, step >> 1), (1, step >> 2)):
                if delta >= threshold:
                    code |= bit
                    delta -= threshold
                    diff += threshold
            pred = max(-32768, min(32767, pred + (-diff if code & 8 else diff)))
            idx = max(0, min(88, idx + IMA_INDEX[code & 7]))
            nibbles.append(code)
        nibbles.append(0)
        result.extend(nibbles[i] | nibbles[i + 1] << 4 for i in range(0, 256, 2))
    return bytes(result)


def parse_when(w) -> list[tuple[int, int, int]]:
    if not w:
        return []
    expr = str(w[0]).strip()
    invert = bool(w[1]) if len(w) > 1 else False
    out: list[tuple[int, int, int]] = []
    clauses = [c.strip() for c in expr.split("&&") if c.strip()]
    for clause in clauses:
        m = re.match(r"^(\w+)\s*(==|!=)\s*(-?\d+)$", clause)
        if not m:
            raise ValueError(f"Unsupported condition clause: {clause!r}")
        out.append((COND[m.group(2)], m.group(1), int(m.group(3))))
    if len(clauses) > 1:
        out.append((AND, 0, len(clauses)))
    if invert:
        out.append((NOT, 0, 0))
    return out


def pack(source: Path, out: Path, scope: str, audio_mode: str = "ima", layer_dedupe: bool = False) -> dict:
    src = source
    graph = js_graph(src / "src/common/graph.js")
    manifest = json.loads((src / "src/manifest.json").read_text("utf-8"))
    strings = Strings()
    media = Media(src)
    try:
        commit = subprocess.check_output(["git", "-C", str(src), "rev-parse", "HEAD"],
                                         text=True).strip()
    except subprocess.CalledProcessError as e:
        raise SystemExit("Source must be a pinned Git checkout") from e
    if commit != EXPECTED_COMMIT:
        raise SystemExit(f"Source commit drift: {commit} != {EXPECTED_COMMIT}")

    nodes_all = list(graph["nodes"])
    node_ids = {n: i for i, n in enumerate(nodes_all)}
    if scope == "near":
        packed_nodes = [n for n in nodes_all if n in NEAR_NODES]
    elif scope == "all":
        packed_nodes = list(nodes_all)
    else:
        raise SystemExit("scope must be near or all")
    packed_set = set(packed_nodes)
    packed_index = {nid: i for i, nid in enumerate(packed_nodes)}

    # Variables: every key used by conditions, choice effects, or completion.
    keys: set[str] = {"trueClear", "adultMode"}
    for n in graph["nodes"].values():
        for e in list(n.get("next", [])) + list(n.get("choices", [])):
            for clause in str((e.get("when") or [""])[0]).split("&&"):
                m = re.match(r"^\s*(\w+)", clause)
                if m:
                    keys.add(m.group(1))
            if e.get("effect"):
                keys.add(e["effect"][0])
        for k in n.get("complete", []):
            keys.add(k)
    var_names = sorted(keys)
    if len(var_names) > 128:
        raise SystemExit("Too many state variables")
    var_index = {k: i for i, k in enumerate(var_names)}
    persistent = {k for k in var_names if k in ("hinako", "ruka", "momo", "ai")}

    def var(k: str) -> int:
        return var_index[k]

    conds: list[tuple[int, int, int]] = []
    effects: list[tuple[int, int, int]] = []
    edges: list[tuple[int, int, int, int, int, int]] = []
    frames: list[tuple] = []
    visuals: list[tuple[int, int]] = []
    layers: list[tuple[int, int, int, int, int, int]] = []
    visual_map: dict[str, int] = {}
    blocks: list[bytes] = []
    block = bytearray()
    text_raw = 0
    text_max = 0
    text_chars = 0

    def add_condition(w) -> None:
        for op, key, val in parse_when(w):
            conds.append((op, 0 if op in (AND, NOT) else var(key), val))

    def add_effect(k: str, value: int) -> None:
        effects.append((0, var(k), int(value)))

    def add_edge(e: dict, choice: bool) -> None:
        cf = len(conds)
        add_condition(e.get("when"))
        ef = len(effects)
        if choice and e.get("effect"):
            add_effect(e["effect"][0], int(e["effect"][1]))
        target = NONE if e.get("to") == "@end" else packed_index.get(e["to"], SCOPE_END)
        edges.append((target, cf, len(conds) - cf, ef, len(effects) - ef,
                      strings.add(e.get("text", ""))))

    def flush() -> None:
        if block:
            blocks.append(bytes(block))
            block.clear()

    def add_text(t: str) -> tuple[int, int, int]:
        nonlocal text_raw, text_max, text_chars
        b = t.encode("utf-8")
        strings.chars.update(t)
        text_raw += len(b)
        text_chars += len(t)
        text_max = max(text_max, len(b))
        if len(b) + 1 > 2048:
            raise ValueError("Single frame exceeds 2048 UTF-8 bytes")
        if len(block) + len(b) + 1 > 8192:
            flush()
        r = (len(blocks), len(block), len(b))
        block.extend(b + b"\0")
        return r

    def visual(bg: str, sp: list) -> int:
        key = json.dumps([bg, sp], ensure_ascii=False, separators=(",", ":"))
        if key in visual_map:
            return visual_map[key]
        first = len(layers)
        if bg:
            layers.append((media.image(bg), 0, 0, 320, 180, 255))
        seen_slots = {}
        order = []
        for a in sp:
            if isinstance(a, list):
                slot = str(a[5] if len(a) > 5 and a[5] is not None else len(order) + 1)
                if slot not in seen_slots:
                    order.append(slot)
                seen_slots[slot] = a
            else:
                slot = str(a.get("slot", len(order) + 1))
                if slot not in seen_slots:
                    order.append(slot)
                seen_slots[slot] = a
        for slot in order:
            a = seen_slots[slot]
            if isinstance(a, list):
                body = a[0]
                w = int(a[1])
                h = int(a[2]) if len(a) > 2 and a[2] else 243
                left = int(a[3]) if len(a) > 3 else 0
                top = int(a[4]) if len(a) > 4 else 0
                opacity = float(a[6]) if len(a) > 6 and a[6] is not None else 1.0
                patch = a[7] if len(a) > 7 else None
                patch_w = int(a[8]) if len(a) > 8 else 0
                patch_h = int(a[9]) if len(a) > 9 else 0
                patch_left = int(a[10]) if len(a) > 10 else 0
                patch_top = int(a[11]) if len(a) > 11 else 0
                atlas_w = int(a[12]) if len(a) > 12 else 0
                atlas_h = int(a[13]) if len(a) > 13 else 0
                image_left = int(a[14]) if len(a) > 14 else 0
                image_top = int(a[15]) if len(a) > 15 else 0
            else:
                body = a.get("src", "")
                w = int(a.get("width", 0))
                h = int(a.get("height", 243))
                left = int(a.get("left", 0))
                top = int(a.get("top", 0))
                opacity = float(a.get("opacity", 1.0))
                patch = a.get("patch")
                patch_w = int(a.get("patchWidth", 0))
                patch_h = int(a.get("patchHeight", 0))
                patch_left = int(a.get("patchLeft", 0))
                patch_top = int(a.get("patchTop", 0))
                atlas_w = int(a.get("patchAtlasWidth", 0))
                atlas_h = int(a.get("patchAtlasHeight", 0))
                image_left = int(a.get("patchImageLeft", 0))
                image_top = int(a.get("patchImageTop", 0))
            dw = max(1, round(w * 320 / 432))
            dh = max(1, round(h * 180 / 243))
            dx = round(left * 320 / 432)
            dy = round(top * 180 / 243)
            alpha = max(0, min(255, round(opacity * 255)))
            layers.append((media.image(body, sprite=True), dx, dy, dw, dh, alpha))
            if patch and patch_w and patch_h and atlas_w and atlas_h:
                with Image.open(src / "src" / patch.lstrip("/")) as im:
                    iw, ih = im.size
                px = -image_left
                py = -image_top
                crop = (round(px * iw / atlas_w), round(py * ih / atlas_h),
                        round((px + patch_w) * iw / atlas_w),
                        round((py + patch_h) * ih / atlas_h))
                pw = max(1, round(patch_w * 320 / 432))
                ph = max(1, round(patch_h * 180 / 243))
                layers.append((media.image(patch, crop=crop, sprite=True),
                               round(patch_left * 320 / 432),
                               round(patch_top * 180 / 243), pw, ph, alpha))
        idx = len(visuals)
        visuals.append((first, len(layers) - first))
        visual_map[key] = idx
        return idx

    chapters = []
    chapter_index = {}
    for i, ch in enumerate(graph["chapters"]):
        nid = ch["node"]
        label = ROUTE_LABEL.get(ch.get("route", ""), ch.get("route", ""))
        title = (("★ " if ch.get("adult") else "") + "[" + label + "] " + ch.get("title", ""))
        chapter_index[nid] = i
        chapters.append((strings.add(title), strings.add(ch.get("title", "")),
                         packed_index.get(nid, NONE)))
    for m in graph.get("memories", []):
        title = "[回想] " + m.get("title", "")
        chapters.append((strings.add(title), strings.add(m.get("title", "")),
                         packed_index.get(m["node"], NONE)))

    node_records = []
    for nid in packed_nodes:
        n = graph["nodes"][nid]
        first = len(frames)
        for chunk in n.get("chunks", []):
            rows = json.loads((src / "src/common/story" / chunk["file"].lstrip("/")).read_text("utf-8"))
            bg = ""
            sp = []
            for f in rows:
                if f.get("kind") == "op":
                    frames.append((1, NONE, NONE, 0, 0, 0))
                    continue
                if "art" in f:
                    bg = f["art"].get("background", "")
                    sp = f["art"].get("sprites", [])
                else:
                    if f.get("b") is not None:
                        bg = f.get("b")
                    if f.get("p") is not None:
                        sp = f.get("p")
                speaker = f.get("s", "")
                tx = f.get("t", "")
                tb, to, tl = add_text(tx)
                frames.append((0, visual(bg, sp), tb, to, tl, strings.add(speaker)))
        if len(frames) - first != n["count"]:
            raise ValueError(f"{nid}: source count {n['count']} != {len(frames) - first}")
        ef = len(effects)
        for end in n.get("complete", []):
            add_effect(end, 1)
        ec = len(effects) - ef
        nf = len(edges)
        for e in n.get("next", []):
            add_edge(e, False)
        nc = len(edges) - nf
        cf = len(edges)
        for e in n.get("choices", []):
            add_edge(e, True)
        node_records.append((first, n["count"], ef, ec, nf, nc, cf, len(edges) - cf,
                             strings.add(n.get("title", "")),
                             chapter_index.get(nid, NONE), strings.add(nid),
                             strings.add(n.get("chapter", ""))))
    flush()

    endings = [
        ("日向子线 尾声", "hinako", "到达日向子线结局"),
        ("流花线 尾声", "ruka", "到达流花线结局"),
        ("萌萌线 尾声", "momo", "到达萌萌线结局"),
        ("艾/真结局 尾声", "ai", "到达艾线与真结局"),
    ]
    ending_records = []
    for name, key, desc in endings:
        if key not in var_index:
            raise ValueError(f"ending key missing: {key}")
        ending_records.append((strings.add(name), var(key), strings.add(desc)))

    # Gallery: retain both source modes, but only variants whose original image
    # is in the packed near-scope set. Unpacked variants are omitted and counted.
    gallery_raw = json.loads((src / "src/common/gallery.txt").read_text("utf-8"))
    gallery = []
    gallery_groups = 0
    gallery_r18_groups = 0
    gallery_source_variants = 0
    gallery_packed_variants = 0
    gallery_modes = {}
    for mode in ("r18", "allage"):
        tabs = (gallery_raw.get(mode) or {}).get("tabs", [])
        mode_groups = 0
        mode_packed = 0
        for tab in tabs:
            for group in tab.get("groups", []):
                variants = group.get("variants", [])
                gallery_source_variants += len(variants)
                packed = []
                for v in variants:
                    if isinstance(v, dict):
                        v = v.get("src", "")
                    if not v:
                        continue
                    if (v, None, False) not in media.keys and scope == "all":
                        # Full pack: gallery-only CG/BG media must be retained even
                        # when no story visual references it. Near scope keeps the
                        # original "packed image set only" behavior.
                        try:
                            media.image(v)
                        except Exception as exc:
                            print(f"GATE gallery image missing: {v}: {exc}", file=sys.stderr)
                    if (v, None, False) in media.keys:
                        packed.append(v)
                if packed:
                    mode_groups += 1
                    gallery_groups += 1
                    if mode == "r18":
                        gallery_r18_groups += 1
                    for v in packed:
                        gallery.append((strings.add(f"{mode}:{group.get('id', '')}"),
                                        media.keys[(v, None, False)], gallery_groups - 1))
                        mode_packed += 1
                        gallery_packed_variants += 1
        gallery_modes[mode] = {"tabs": len(tabs), "groupsPacked": mode_groups,
                               "variantsPacked": mode_packed}

    title_bg = media.image("/common/ui/title-bg.jpg")
    title_images = [title_bg, NONE, NONE]
    title_logo = NONE

    op_report = media.add_op(563, 113130)
    audio_report = media.add_audio(strings, audio_mode)

    variables = [(strings.add(k), 1 if k in persistent else 0) for k in var_names]
    lookup = var_index
    script_version = 4 if layer_dedupe else 3
    unique_layers = []
    layer_map = []
    if layer_dedupe:
        layer_index = {}
        for layer in layers:
            key = tuple(layer)
            if key not in layer_index:
                layer_index[key] = len(unique_layers)
                unique_layers.append(layer)
            layer_map.append(layer_index[key])
    header = [script_version, 0, 0, strings.add("relief-near"), strings.add(manifest.get("name", "Re:LieF")),
              strings.add(commit), packed_index[graph["initial"]]]
    tables = [
        (node_records, 12), (frames, 6),
        ([(0, 0, len(b), crc(b)) for b in blocks], 4),
        (visuals, 2),
        (layer_map, 1) if layer_dedupe else (layers, 6),
        (variables, 2), (conds, 3), (effects, 3),
        (edges, 6), (chapters, 3), (ending_records, 3), (gallery, 3),
    ]
    blob = bytearray(256)
    for table, _ in tables:
        header.extend((len(table), len(blob)))
        for r in table:
            blob.extend(p32(*r))
    unique_layer_count = 0
    unique_layer_offset = 0
    if layer_dedupe:
        unique_layer_count = len(unique_layers)
        unique_layer_offset = len(blob)
        for layer in unique_layers:
            blob.extend(p32(*layer))
    header.extend((len(blob), len(strings.data)))
    header.extend((var_index["trueClear"], var_index.get("adultMode", NONE), 1,
                   gallery_groups, var_index.get("hinako", NONE),
                   var_index.get("ruka", NONE), var_index.get("momo", NONE),
                   gallery_r18_groups, len(nodes_all),
                   unique_layer_count, unique_layer_offset))
    header.extend([0] * 18)
    blob.extend(strings.data)
    block_table = header[12]
    for i, b in enumerate(blocks):
        compressed = zlib.compress(b, 9)
        struct.pack_into("<4I", blob, block_table + i * 16, len(blob), len(compressed), len(b), crc(b))
        blob.extend(compressed)
    blob[:8] = SCRIPT_MAGIC
    header[1] = len(blob)
    struct.pack_into("<" + "I" * len(header), blob, 8, *header)
    struct.pack_into("<I", blob, 16, crc(blob))

    image_blob = media.serialize(title_images, title_logo)
    out.mkdir(parents=True, exist_ok=True)
    (out / "relief_script.bin").write_bytes(blob)
    (out / "relief_images.bin").write_bytes(image_blob)
    (out / "relief_symbols.txt").write_text("".join(sorted(strings.chars - set("\r\n\t"))), encoding="utf-8")

    full_media = {
        "story_files": len(list((src / "src/common/story").rglob("*.txt"))),
        "bg_files": len(list((src / "src/common/images/bg").rglob("*.*"))),
        "cg_files": len(list((src / "src/common/images/cg").rglob("*.*"))),
        "fg_files": len(list((src / "src/common/images/fg").rglob("*.png"))),
        "face_files": len(list((src / "src/common/faces").rglob("*.png"))),
        "opening_files": len(list((src / "src/common/opening").rglob("*.jpg"))),
        "font_codepoints": None,
    }
    report = {
        "title": manifest.get("name", "Re:LieF"),
        "sourceRepo": "https://github.com/xuanyide01/relief-rw5",
        "sourceCommit": commit,
        "scope": scope,
        "packedNodes": packed_nodes,
        "unpackedNodes": [n for n in nodes_all if n not in packed_set],
        "nodeCount": len(nodes_all),
        "packedNodeCount": len(node_records),
        "chapterCount": len(chapters),
        "packedChapterCount": sum(1 for c in chapters if c[2] != NONE),
        "frameCount": len(frames),
        "packedTextFrames": sum(1 for f in frames if f[0] == 0),
        "packedOpFrames": sum(1 for f in frames if f[0] == 1),
        "textChars": text_chars,
        "textBytes": text_raw,
        "maxTextFrameBytes": text_max,
        "textBlocks": len(blocks),
        "visuals": len(visuals),
        "layers": len(layers),
        "images": len(media.images),
        "imageBytes": sum(im["bytes"] for im in media.images),
        "imageBytesByKind": {
            "jpeg": sum(im["bytes"] for im in media.images if im["kind"] == 0),
            "indexed": sum(im["bytes"] for im in media.images if im["kind"] == 1),
        },
        "audio": audio_report,
        "audioBytes": sum(len(a[2]) for a in media.audio),
        "opening": op_report,
        "gallery": {"modes": gallery_modes, "groupsPacked": gallery_groups,
                    "r18Groups": gallery_r18_groups,
                    "variantsPacked": gallery_packed_variants,
                    "sourceVariants": gallery_source_variants},
        "variables": [{"name": k, "persistent": k in persistent} for k in var_names],
        "scriptVersion": script_version,
        "layerDedupe": layer_dedupe,
        "uniqueLayers": len(unique_layers),
        "scriptBytes": len(blob),
        "imagePackageBytes": len(image_blob),
        "totalPackBytes": len(blob) + len(image_blob),
        "scriptSha256": sha(blob),
        "imageSha256": sha(image_blob),
        "fullSourceInventory": full_media,
        "imageSources": media.meta,
        "gates": [
            "near-scope node set only: " + ", ".join(n for n in nodes_all if n not in packed_set),
            "unpacked chapter records are present but node=NONE; UI must disable them",
            ("all source gallery variants packed"
             if scope == "all" and gallery_packed_variants == gallery_source_variants else
             "gallery variants outside the packed image set are omitted; full source counts are in gallery.sourceVariants"
             if scope != "all" else
             f"GATE: {gallery_source_variants - gallery_packed_variants} gallery variants missing"),
            ("audio is development IMA ADPCM 16 kHz mono, not a final bitrate/quality decision"
             if audio_mode == "ima" else
             "audio is the pinned source Ogg Opus bytes (48 kHz stereo) decoded at runtime; "
             "device CPU/heap timing is unverified"),
            "JPEG source bytes are preserved; 432x243 is sampled to 320x180 at display time; final quality decision pending",
            "OP JPEG source bytes are preserved; 224x126 is sampled to 320x180 at display time",
        ],
    }
    (out / "relief_pack_report.json").write_text(json.dumps(report, ensure_ascii=False, indent=2), encoding="utf-8")
    print(json.dumps({k: report[k] for k in ("sourceCommit", "scope", "packedNodeCount", "frameCount",
                                             "textChars", "images", "imageBytes", "audioBytes",
                                             "scriptBytes", "imagePackageBytes", "totalPackBytes",
                                             "packedChapterCount", "chapterCount")}, ensure_ascii=False))
    return report


def main() -> None:
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--source", type=Path, required=True)
    p.add_argument("--out", type=Path, required=True)
    p.add_argument("--scope", choices=("near", "all"), default="near")
    p.add_argument("--audio", choices=("ima", "opus"), default="ima")
    p.add_argument("--layer-dedupe", action="store_true",
                   help="v4 script: 4-byte layer map + unique layer table")
    a = p.parse_args()
    pack(a.source, a.out, a.scope, a.audio, a.layer_dedupe)


if __name__ == "__main__":
    main()

