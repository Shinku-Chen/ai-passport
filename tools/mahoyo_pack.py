#!/usr/bin/env python3
"""Build the Mahoyo content pack (format 2) for the AI Passport port.

Format 2 differences from the first candidate:
  * TEXT is a bounded-block deflate stream (8 KB, string-aligned blocks) with a
    12-byte-per-block index, inflated at runtime by the ROM tinfl low-level API.
  * Portrait / face atlases are palette images (I8 + RGBA palette) deflated,
    so the firmware needs no PNG decoder.
  * Audio is re-encoded to mono 24 kbps Opus, stored as raw 20 ms packets with a
    length index (no Ogg container at runtime), plus the exact sample count.
  * Stage art defaults to 224x126 JPEG q20 with shared immutable JPEG segments.
    This port omits OP video only; both full music tracks remain present.

Everything else (nodes, edges, options, frames, chapters, gallery) is unchanged
from format 1 and keeps the same semantics.
"""

import argparse
import hashlib
import io
import json
import os
import re
import struct
import sys
import zlib

STAGE_W = int(os.environ.get("MAHOYO_STAGE_W", 224))
STAGE_H = int(os.environ.get("MAHOYO_STAGE_H", 126))
SRC_STAGE_W, SRC_STAGE_H = 432, 243
NO_OP = os.environ.get("MAHOYO_NO_OP", "1") == "1"
TEXT_BLOCK = 8192
AUDIO_RATE = 48000
AUDIO_FRAME = 960          # 20 ms
AUDIO_BITRATE = 24000

SECTIONS = ["META", "NODE", "EDGE", "OPT", "FRAM", "TEXT", "STRS", "CHAP", "GALL",
            "BGTB", "IMGS", "PORT", "PIMG", "FACE", "FIMG", "ART", "SPR",
            "SPCZ", "OPFR", "OPBL", "AUDT", "AUDI", "AUDP", "UI__", "JPS1"]
SECTION_IDS = {"main": 1, "teatime": 2, "extra": 3, "wik": 4}
FLAG_NAMES = {"f20": 0, "f21": 1, "f22": 2}


PROFILE_MEASURE = os.environ.get("MAHOYO_PROFILE_MEASURE") == "1"
_MEASURE = {"images": 0, "base": 0, "payload": 0,
            "p224q20": 0, "p224q16": 0, "p192q20": 0, "p224q12": 0,
            "p224q10": 0, "p224q8": 0, "p192q14": 0}
_BUCKET = {}


def _bucket(size, quality, base, payload, alts):
    key = "%dx%d q%d" % (size[0], size[1], quality)
    b = _BUCKET.setdefault(key, {"n": 0, "base": 0, "payload": 0, "a224q20": 0,
                                 "a224q16": 0, "a192q20": 0})
    b["n"] += 1
    b["base"] += base
    b["payload"] += payload
    for k, v in alts.items():
        b[k] += v


def _marker_spans(data):
    """返回可共享的头部字节数（APP/DQT/DHT/SOF）与总长。"""
    shared = 0
    i = 2
    while i + 4 <= len(data):
        if data[i] != 0xFF:
            break
        m = data[i + 1]
        if m == 0xD9:
            break
        if m == 0xDA:          # SOS 及其后为熵编码数据
            break
        ln = (data[i + 2] << 8) | data[i + 3]
        if m in (0xE0, 0xE1, 0xE2, 0xDB, 0xC4, 0xC0, 0xC2):
            shared += ln + 2
        i += 2 + ln
    return shared


def measure_jpeg(raw, size, quality, data):
    from PIL import Image
    _MEASURE["images"] += 1
    _MEASURE["base"] += len(data)
    _MEASURE["payload"] += len(data) - _marker_spans(data)
    alts = {}
    for key, dim, q in (("p224q20", (224, 126), 20), ("p224q16", (224, 126), 16),
                        ("p192q20", (192, 108), 20), ("p224q12", (224, 126), 12),
                        ("p224q10", (224, 126), 10), ("p224q8", (224, 126), 8),
                        ("p192q14", (192, 108), 14)):
        im = Image.open(io.BytesIO(raw)).convert("RGB").resize(dim, Image.LANCZOS)
        b = io.BytesIO()
        im.save(b, "JPEG", quality=q, subsampling=2, optimize=True)
        d = b.getvalue()
        v = len(d) - _marker_spans(d)
        _MEASURE[key] += v
        alts["a" + key[1:]] = v
    _bucket(size, quality, len(data), len(data) - _marker_spans(data), alts)


import atexit


def _report():
    if not PROFILE_MEASURE:
        return
    print("PROFILE-MEASURE", json.dumps(_MEASURE))
    print("PROFILE-BUCKETS", json.dumps(_BUCKET))


atexit.register(_report)

class Pool:
    def __init__(self):
        self.buf = bytearray(b"\0")
        self.index = {"": 0}

    def add(self, text):
        if text is None:
            return 0xFFFFFFFF
        text = str(text)
        if text in self.index:
            return self.index[text]
        off = len(self.buf)
        self.index[text] = off
        self.buf += text.encode("utf-8") + b"\0"
        return off


def load_graph(src):
    path = os.path.join(src, "src", "common", "graph.js")
    txt = open(path, encoding="utf-8").read()
    m = re.search(r"export const graph =\s*(\{.*\});\s*$", txt, re.S)
    if not m:
        raise SystemExit("graph.js: cannot locate `export const graph`")
    return json.loads(m.group(1))


def expand_chunk(packed):
    out = []
    cur_bg = ""
    cur_sp = []
    for f in packed:
        if not isinstance(f, dict):
            raise SystemExit("unexpected story frame")
        if "b" in f:
            cur_bg = f["b"]
        if "p" in f:
            cur_sp = f["p"]
        out.append((f.get("t") or "", cur_bg, cur_sp))
    return out


def resolve(src_root, web_path):
    return os.path.join(src_root, "src", web_path.lstrip("/"))


def scale_x(v):
    return int(round(v * STAGE_W / SRC_STAGE_W))


def scale_y(v):
    return int(round(v * STAGE_H / SRC_STAGE_H))


def parse_when(when):
    if not when:
        return (0, 0, 0, 0)
    expr = str(when[0] or "").strip()
    negate = bool(when[1])
    terms = [t.strip() for t in expr.split("&&") if t.strip()]
    if len(terms) != 1:
        raise SystemExit("multi-term condition unsupported: %r" % (when,))
    m = re.match(r"^(\w+)\s*(==|!=|>=|<=|>|<)\s*(-?\d+)$", terms[0])
    if not m:
        raise SystemExit("unparsable condition: %r" % (when,))
    name, tok, val = m.group(1), m.group(2), int(m.group(3))
    op = {"==": 0, "!=": 1, ">=": 2, "<=": 3, ">": 4, "<": 5}[tok]
    return (2 if negate else 1, FLAG_NAMES[name], op, val)


def parse_effect(effect):
    if not effect:
        return (0, 0, 0)
    key = str(effect[0])
    val = int(effect[1])
    if key.endswith("_add"):
        key = key[:-4]
        kind = 2
    else:
        kind = 1
    return (kind, FLAG_NAMES[key], val)


def ogg_packets(raw):
    i = 0
    pending = b""
    while i + 27 <= len(raw):
        if raw[i:i + 4] != b"OggS":
            break
        segs = raw[i + 26]
        j = i + 27
        seg = raw[j:j + segs]
        j += segs
        body = raw[j:j + sum(seg)]
        i = j + sum(seg)
        pos = 0
        for s in seg:
            pending += body[pos:pos + s]
            pos += s
            if s < 255:
                yield pending
                pending = b""
    if pending:
        yield pending


def opus_dll():
    import pyogg
    import ctypes
    lib = ctypes.CDLL(os.path.join(os.path.dirname(pyogg.__file__), "opus.dll"))
    lib.opus_decoder_create.restype = ctypes.c_void_p
    lib.opus_decoder_create.argtypes = [ctypes.c_int32, ctypes.c_int,
                                        ctypes.POINTER(ctypes.c_int)]
    lib.opus_decoder_destroy.argtypes = [ctypes.c_void_p]
    lib.opus_decode_float.restype = ctypes.c_int
    lib.opus_decode_float.argtypes = [ctypes.c_void_p, ctypes.c_char_p, ctypes.c_int32,
                                      ctypes.POINTER(ctypes.c_float), ctypes.c_int,
                                      ctypes.c_int]
    lib.opus_encoder_create.restype = ctypes.c_void_p
    lib.opus_encoder_create.argtypes = [ctypes.c_int32, ctypes.c_int, ctypes.c_int,
                                        ctypes.POINTER(ctypes.c_int)]
    lib.opus_encoder_destroy.argtypes = [ctypes.c_void_p]
    lib.opus_encoder_ctl.restype = ctypes.c_int
    # ctl 是 varargs：既接受 int 也接受指针，不能固定 argtypes。
    lib.opus_encode_float.restype = ctypes.c_int
    lib.opus_encode_float.argtypes = [ctypes.c_void_p, ctypes.POINTER(ctypes.c_float),
                                      ctypes.c_int, ctypes.c_char_p, ctypes.c_int32]
    return lib


def transcode_mono(raw):
    """Ogg Opus (stereo 48k) -> (mono float list, exact source sample count)."""
    import numpy as np
    lib = opus_dll()
    packets = list(ogg_packets(raw))
    head = packets[0]
    channels = head[9]
    pre_skip = struct.unpack("<H", head[10:12])[0]
    last_granule = 0
    # 复用页遍历取 granule
    i = 0
    while i + 27 <= len(raw):
        if raw[i:i + 4] != b"OggS":
            break
        g = struct.unpack("<q", raw[i + 6:i + 14])[0]
        segs = raw[i + 26]
        j = i + 27 + segs
        body = sum(raw[i + 27:i + 27 + segs])
        i = j + body
        if g > 0:
            last_granule = g
    err = __import__("ctypes").c_int()
    dec = lib.opus_decoder_create(48000, channels, __import__("ctypes").byref(err))
    out = (__import__("ctypes").c_float * (5760 * channels))()
    chunks = []
    for pkt in packets:
        if pkt[:8] in (b"OpusHead", b"OpusTags"):
            continue
        n = lib.opus_decode_float(dec, pkt, len(pkt), out, 5760, 0)
        if n < 0:
            raise SystemExit("source opus decode failed %d" % n)
        arr = np.ctypeslib.as_array(out)[:n * channels].reshape(-1, channels)
        chunks.append(arr.mean(axis=1).astype(np.float32))
    lib.opus_decoder_destroy(dec)
    pcm = np.concatenate(chunks)
    playable = last_granule - pre_skip
    if playable > len(pcm):
        raise SystemExit("source shorter than granule")
    return pcm[pre_skip:pre_skip + playable], playable


def encode_mono(pcm):
    """Mono float -> (packets, pre_skip).

    编码器有 lookahead 延迟：先取 OPUS_GET_LOOKAHEAD，再在末尾补等量静音，
    播放在解码侧丢弃 pre_skip 个样本，这样输出的样本数与内容既同长又不丢尾巴。
    """
    import ctypes
    import numpy as np
    lib = opus_dll()
    err = ctypes.c_int()
    enc = lib.opus_encoder_create(AUDIO_RATE, 1, 2049, ctypes.byref(err))
    lib.opus_encoder_ctl(ctypes.c_void_p(enc), ctypes.c_int(4002), ctypes.c_int(AUDIO_BITRATE))
    lookahead = ctypes.c_int(0)
    lib.opus_encoder_ctl(ctypes.c_void_p(enc), ctypes.c_int(4027), ctypes.byref(lookahead))
    pcm = np.concatenate([pcm, np.zeros(max(0, lookahead.value), dtype=np.float32)])
    packets = []
    buf = ctypes.create_string_buffer(8000)
    frame = np.zeros(AUDIO_FRAME, dtype=np.float32)
    total = len(pcm)
    for i in range(0, total, AUDIO_FRAME):
        chunk = pcm[i:i + AUDIO_FRAME]
        frame[:] = 0
        frame[:len(chunk)] = chunk
        n = lib.opus_encode_float(enc, frame.ctypes.data_as(ctypes.POINTER(ctypes.c_float)),
                                  AUDIO_FRAME, buf, 8000)
        if n < 0:
            raise SystemExit("opus encode failed %d" % n)
        packets.append(bytes(buf.raw[:n]))
    lib.opus_encoder_destroy(enc)
    return packets, int(lookahead.value)


class Media:
    def __init__(self, jpeg_quality, op_quality, palette_colors):
        self.jpeg_quality = jpeg_quality
        self.jpeg_overrides = {}
        self.jpeg_quality_counts = {}
        self.op_quality = op_quality
        self.palette_colors = palette_colors
        self.portrait_overrides = {}
        self.override_safe_top = 0
        self.override_count = 0
        self.keep_heads_below_header = False
        self.top_adjustments = 0
        self.max_top_adjustment = 0
        # Offline-only masks from the exact quantized alpha written into MIR.
        # No runtime buffers, new pack fields or guessed transparent margins.
        self.index_alpha = {}
        self.port_alpha = []
        self.face_alpha = []
        self.bg_records = []
        self.bg_blob = bytearray()
        self.bg_index = {}
        self.port_records = []
        self.port_blob = bytearray()
        self.port_index = {}
        self.face_records = []
        self.face_blob = bytearray()
        self.face_index = {}
        self.op_records = []
        self.op_blob = bytearray()
        self.audio_records = []
        self.audio_index = bytearray()
        self.audio_packets = bytearray()
        self.ui_records = []
        self.ui_blob = bytearray()
        self.ui_index = {}

    def _jpeg(self, raw, size, quality):
        from PIL import Image
        im = Image.open(io.BytesIO(raw)).convert("RGB").resize(size, Image.LANCZOS)
        buf = io.BytesIO()
        im.save(buf, "JPEG", quality=quality, subsampling=2, optimize=True)
        data = buf.getvalue()
        if PROFILE_MEASURE:
            measure_jpeg(raw, size, quality, data)
        return data

    def bg(self, path):
        if path in self.bg_index:
            return self.bg_index[path]
        raw = open(path, "rb").read()
        quality = self.jpeg_overrides.get(os.path.normcase(os.path.normpath(path)), self.jpeg_quality)
        self.jpeg_quality_counts[quality] = self.jpeg_quality_counts.get(quality, 0) + 1
        data = self._jpeg(raw, (STAGE_W, STAGE_H), quality)
        off = len(self.bg_blob)
        self.bg_blob += data
        idx = len(self.bg_records)
        self.bg_records.append((off, len(data), STAGE_W, STAGE_H, zlib.crc32(data)))
        self.bg_index[path] = idx
        return idx

    def index_image(self, path, tw, th):
        """MIR: palette RGB plus per-pixel alpha residual; one byte/pixel.

        The palette alpha byte is a quantized predictor, never a mean opacity.
        8 colors leave 5 alpha bits (max error 4/255); endpoints are exact.
        """
        from PIL import Image
        import numpy as np
        pc = self.palette_colors
        if pc not in (8, 16):
            raise ValueError("MIR requires 8 or 16 palette colors")
        ib = 3 if pc == 8 else 4
        levels = (1 << (8 - ib)) - 1
        im = Image.open(path).convert("RGBA").resize((tw, th), Image.Resampling.LANCZOS)
        quant = im.quantize(colors=pc, method=Image.Quantize.FASTOCTREE)
        idx = np.asarray(quant, dtype=np.uint8)
        a = np.asarray(im.getchannel("A"), dtype=np.int32)
        aq = (a * levels + 127) // 255
        self.index_alpha[(path, tw, th)] = aq > 0
        rgb = np.array(quant.getpalette("RGB"), dtype=np.uint8).reshape(-1, 3)[:pc]
        if len(rgb) < pc:
            rgb = np.pad(rgb, ((0, pc - len(rgb)), (0, 0)))
        predictor = np.zeros(pc, dtype=np.uint8)
        for i in range(pc):
            predictor[i] = np.argmax(np.bincount(aq[idx == i].ravel(), minlength=levels + 1))
        codes = ((((aq - predictor[idx]) & levels) << ib) | idx).astype(np.uint8)
        raw = (b"MIR" + struct.pack("<BHH", pc, tw, th)
               + np.concatenate([rgb, predictor[:, None]], axis=1).tobytes() + codes.tobytes())
        return zlib.compress(raw, 9)

    def portrait(self, path):
        if path in self.port_index:
            return self.port_index[path]
        from PIL import Image
        im = Image.open(path)
        w, h = im.size
        tw, th = max(1, scale_x(w)), max(1, scale_y(h))
        data = self.index_image(path, tw, th)
        off = len(self.port_blob)
        self.port_blob += data
        idx = len(self.port_records)
        self.port_records.append((off, len(data), tw, th))
        self.port_alpha.append(self.index_alpha[(path, tw, th)])
        self.port_index[path] = idx
        return idx

    def face(self, path):
        if path in self.face_index:
            return self.face_index[path]
        from PIL import Image
        im = Image.open(path)
        w, h = im.size
        tw, th = max(1, scale_x(w)), max(1, scale_y(h))
        data = self.index_image(path, tw, th)
        off = len(self.face_blob)
        self.face_blob += data
        idx = len(self.face_records)
        self.face_records.append((off, len(data), tw, th))
        self.face_alpha.append(self.index_alpha[(path, tw, th)])
        self.face_index[path] = idx
        return idx

    def op(self, path):
        raw = open(path, "rb").read()
        ow = int(os.environ.get("MAHOYO_OP_W", 128))
        oh = int(os.environ.get("MAHOYO_OP_H", 72))
        data = self._jpeg(raw, (ow, oh), self.op_quality)
        off = len(self.op_blob)
        self.op_blob += data
        idx = len(self.op_records)
        self.op_records.append((off, len(data)))
        return idx

    def audio(self, path, ms, samples):
        raw = open(path, "rb").read()
        pcm, playable = transcode_mono(raw)
        # 以源 granule - pre_skip 为准（ms 只是元数据）；不再用毫秒反推样本。
        samples = playable
        packets, pre_skip = encode_mono(pcm)
        off = len(self.audio_packets)
        idx_off = len(self.audio_index)
        for p in packets:
            self.audio_index += struct.pack("<H", len(p))
            self.audio_packets += p
        self.audio_records.append((off, len(self.audio_packets) - off, idx_off,
                                   len(packets), len(pcm), pre_skip))
        return len(packets)

    def ui(self, path, size=(STAGE_W, STAGE_H)):
        if path in self.ui_index:
            return self.ui_index[path]
        raw = open(path, "rb").read()
        quality = self.jpeg_overrides.get(os.path.normcase(os.path.normpath(path)), self.jpeg_quality)
        self.jpeg_quality_counts[quality] = self.jpeg_quality_counts.get(quality, 0) + 1
        data = self._jpeg(raw, size, quality)
        off = len(self.ui_blob)
        self.ui_blob += data
        idx = len(self.ui_records)
        self.ui_records.append((off, len(data), 0, 0))
        self.ui_index[path] = idx
        return idx


def split_jpeg(data):
    """Split without changing any byte, keeping optimized DHT tables distinct."""
    data = bytes(data)
    if data[:2] != b"\xff\xd8" or data[-2:] != b"\xff\xd9":
        raise ValueError("invalid JPEG envelope")
    at = 2
    prefix = bytearray(data[:2])
    chunks = []
    while at + 4 <= len(data):
        if data[at] != 255:
            raise ValueError("invalid JPEG marker")
        marker = data[at + 1]
        if marker == 0xda:
            if prefix:
                chunks.append(bytes(prefix))
            chunks.append(data[at:])
            break
        n = int.from_bytes(data[at + 2:at + 4], "big")
        end = at + 2 + n
        if n < 2 or end > len(data):
            raise ValueError("invalid JPEG segment length")
        seg = data[at:end]
        if marker == 0xc4:
            if prefix:
                chunks.append(bytes(prefix))
                prefix.clear()
            chunks.append(seg)
        elif chunks:
            chunks.append(seg)
        else:
            prefix.extend(seg)
        at = end
    if not chunks or len(chunks) > 16 or b"".join(chunks) != data:
        raise ValueError("unsupported JPEG segments")
    return chunks


def share_jpegs(sec):
    """JPS1 pool: 8B header, {24-bit offset,16-bit length}, immutable chunks.

    BGTB retains full reconstructed length/CRC. IMGS stores only u16 references.
    UI kind 1 adds its own reconstructed CRC ahead of the references.
    """
    chunks, lookup = [], {}
    def record(data):
        ids = []
        for chunk in split_jpeg(data):
            if chunk not in lookup:
                if len(chunks) >= 65535 or len(chunk) > 65535:
                    raise ValueError("JPEG pool exceeds bounded format")
                lookup[chunk] = len(chunks)
                chunks.append(chunk)
            ids.append(lookup[chunk])
        return struct.pack("<H", len(ids)) + struct.pack("<" + "H" * len(ids), *ids)
    old = sec["IMGS"]
    bt = bytearray(sec["BGTB"])
    refs = bytearray()
    for i in range(struct.unpack_from("<H", bt)[0]):
        off, n = struct.unpack_from("<II", bt, 2 + i * 16)
        data = old[off:off + n]
        if len(data) != n:
            raise ValueError("JPEG record out of bounds")
        struct.pack_into("<I", bt, 2 + i * 16, len(refs))
        refs += record(data)
    sec["BGTB"], sec["IMGS"] = bytes(bt), bytes(refs)
    old = sec["UI__"]
    count = struct.unpack_from("<H", old)[0]
    base = 2 + count * 12
    table, refs = bytearray(old[:base]), bytearray()
    for i in range(count):
        off, n = struct.unpack_from("<II", old, 2 + 12 * i)
        data = old[base + off:base + off + n]
        if len(data) != n:
            raise ValueError("UI JPEG record out of bounds")
        struct.pack_into("<IIHH", table, 2 + 12 * i, len(refs), n, 1, 0)
        refs += struct.pack("<I", zlib.crc32(data)) + record(data)
    sec["UI__"] = bytes(table + refs)
    payload, table = bytearray(), bytearray(b"JPS1" + struct.pack("<HH", len(chunks), 0))
    for chunk in chunks:
        if len(payload) >= 1 << 24:
            raise ValueError("JPEG payload exceeds 24-bit offset")
        table += len(payload).to_bytes(3, "little") + struct.pack("<H", len(chunk))
        payload += chunk
    sec["JPS1"] = bytes(table + payload)
    meta = bytearray(sec["META"])
    struct.pack_into("<H", meta, 12, struct.unpack_from("<H", meta, 12)[0] | 2)
    sec["META"] = bytes(meta)


def build(args):
    src = args.source
    graph = load_graph(src)
    # 已审阅的无正文控制帧：CTD 行号在范围内但该行为空（转换器会回退成 raw ref）。
    # 保留帧计数，写入 GAL_FRAME_CONTROL 哨兵，由 VM 自动越过。
    control_path = os.path.join(os.path.dirname(__file__), "mahoyo_control_frames.json")
    control_rows = json.load(open(control_path, encoding="utf-8-sig")) if os.path.exists(control_path) else []
    control_by_pos = {(r["node"], int(r["index"])): r for r in control_rows}
    control_seen = set()
    common = os.path.join(src, "src", "common")
    story_dir = os.path.join(common, "story")
    media = Media(args.jpeg_quality, args.op_quality, args.palette_colors)
    quality_path = os.path.join(os.path.dirname(__file__), 'mahoyo_quality_profile.json')
    quality_profile = None
    compress = lambda raw: zlib.compress(raw, 9)
    if os.path.exists(quality_path):
        from mahoyo_storage import Deflater, optimize_indexed, compact_audio
        quality_profile = json.load(open(quality_path, encoding='utf-8'))
        if quality_profile['stage'] != [STAGE_W, STAGE_H] or args.palette_colors != 16:
            raise ValueError('Quality profile dimensions/palette mismatch')
        if quality_profile['upstream_pin'] != args.source_commit:
            raise ValueError('Quality profile upstream pin mismatch')
        deflater = Deflater(os.path.join(args.out, '.compression-cache'))
        compress = deflater.compress
        media.jpeg_overrides = {
            os.path.normcase(os.path.normpath(resolve(src, path))): q
            for path, q in quality_profile['jpeg_qualities'].items()
        }
    override_path = os.path.join(os.path.dirname(__file__), "mahoyo_portrait_overrides.json")
    override_config = json.load(open(override_path, encoding="utf-8"))
    portrait_map = json.load(open(os.path.join(src, "converted", "portrait-map.json"), encoding="utf-8"))
    for original, config in override_config["overrides"].items():
        replacement_id = config["replacement_id"]
        aliases = [k.split("_") for k, v in portrait_map.items() if v["src"] == original]
        actual_characters = {k[0] for k in aliases}
        actual_outfits = {k[2] for k in aliases}
        if not aliases or actual_characters != {config["character"]}:
            raise ValueError("portrait substitution source character mismatch")
        if set(config.get("source_outfits", [config["outfit"]])) != actual_outfits:
            raise ValueError("portrait substitution source outfit aliases mismatch")
        parts = replacement_id.split("_")
        if parts[0] != config["character"]:
            raise ValueError("portrait substitution target character mismatch")
        if parts[2] not in actual_outfits:
            allowed_kin28 = {
                "/common/portraits/p_69721a7f72be.png",
                "/common/portraits/p_32e428a7d120.png",
                "/common/portraits/p_a4412c3a393f.png",
            }
            if not (original in allowed_kin28 and config.get("allow_outfit_change")
                    and actual_characters == {"kin"} and actual_outfits == {"28"}
                    and replacement_id == "kin_l_12_01_00" and config.get("approval")):
                raise ValueError("portrait substitution unapproved outfit change")
        replacement = portrait_map[replacement_id]
        if replacement.get("patch"):
            raise ValueError("substitution must use the reviewed baked complete source image")
        if replacement["src"] in override_config["overrides"]:
            raise ValueError("portrait substitution points back into incomplete source set")
        for path, field in [(original, "source_sha256"), (replacement["src"], "replacement_sha256")]:
            if field in config:
                with open(resolve(src, path), "rb") as f:
                    if hashlib.sha256(f.read()).hexdigest() != config[field]:
                        raise ValueError("portrait substitution source SHA mismatch")
        media.portrait_overrides[original] = replacement
    media.override_safe_top = int(override_config["safe_top_source"])
    if not 0 <= media.override_safe_top < SRC_STAGE_H:
        raise ValueError("invalid portrait safe top")
    media.keep_heads_below_header = bool(override_config.get("keep_heads_below_header", False))


    strs = Pool()
    text = bytearray()
    frame_rows, node_rows, edge_rows, opt_rows = [], [], [], []
    art_sets, art_list, spr_rows = {}, [], []
    node_ids = list(graph["nodes"].keys())
    node_index = {nid: i for i, nid in enumerate(node_ids)}

    for nid in node_ids:
        n = graph["nodes"][nid]
        first_frame = len(frame_rows)
        chunks = n.get("chunks") or []
        node_frame = 0
        for ci in range(len(chunks)):
            path = os.path.join(story_dir, "%s_%d.txt" % (nid, ci))
            packed = json.loads(open(path, encoding="utf-8").read())
            if len(packed) != chunks[ci]:
                raise SystemExit("chunk length mismatch at %s" % path)
            for t, bg, sprites in expand_chunk(packed):
                control = control_by_pos.get((nid, node_frame))
                if control is not None:
                    if t != control["text"]:
                        raise SystemExit("control text drift at %s[%d]: %r != %r" %
                                         (nid, node_frame, t, control["text"]))
                    control_seen.add((nid, node_frame))
                    toff = 0xFFFFFFFF
                else:
                    if ("$" in t and re.search(r"\$\d{6}", t)) or "ダミー" in t:
                        raise SystemExit("unclassified unresolved control at %s[%d]: %r" %
                                         (nid, node_frame, t))
                    toff = len(text)
                    text += t.encode("utf-8") + b"\0"
                bg_idx = media.bg(resolve(src, bg)) if bg else 0xFFFF
                art_idx = 0xFFFF
                if sprites:
                    key = json.dumps(sprites, ensure_ascii=False, sort_keys=True)
                    art_idx = art_sets.get(key)
                    if art_idx is None:
                        art_idx = len(art_list)
                        art_sets[key] = art_idx
                        built = [build_sprite(src, s, media) for s in sprites]
                        art_list.append(built)
                        spr_rows.extend(built)
                frame_rows.append((toff, bg_idx, art_idx))
                node_frame += 1
        first_edge = len(edge_rows)
        for e in n.get("next") or []:
            kind, flag, op, val = parse_when(e.get("when"))
            to = 0xFFFF if e["to"] == "@end" else node_index[e["to"]]
            edge_rows.append((to, kind, flag, op, val))
        first_opt = len(opt_rows)
        for c in n.get("choices") or []:
            wk, wf, wo, wv = parse_when(c.get("when"))
            ek, ef, ev = parse_effect(c.get("effect"))
            opt_rows.append((strs.add(c.get("text")), node_index[c["to"]], ek, ef, ev,
                             wk, wf, wo, wv))
        node_rows.append({
            "first_frame": first_frame, "frame_count": len(frame_rows) - first_frame,
            "first_edge": first_edge, "edge_count": len(edge_rows) - first_edge,
            "opt_count": len(opt_rows) - first_opt,
            "section": n.get("section", ""),
            "op": 0 if NO_OP else (1 if n.get("op") else 0),
            "chapter": strs.add(n.get("chapter", "")), "title": strs.add(n.get("title", "")),
            "first_opt": first_opt,
        })

    # ---- 文本压缩：8 KB 字符串边界块 + 12 B/块索引 ----
    old_text = bytes(text)
    unique = sorted(set(old_text.split(b"\0")[:-1]))
    offsets = {}
    text = bytearray()
    for value in unique:
        offsets[value] = len(text)
        text += value + b"\0"
    frame_rows = [(0xFFFFFFFF if off == 0xFFFFFFFF else
                   offsets[old_text[off:old_text.index(b"\0", off)]], bg, art)
                  for off, bg, art in frame_rows]
    blocks = []
    pos = 0
    while pos < len(text):
        limit = min(pos + TEXT_BLOCK, len(text))
        if limit < len(text):
            # 块必须在 8 KB 容量内结束：只能取 [pos, limit) 里最后一个字符串边界。
            # 若一条字符串本身就超过容量，显式失败，绝不让 raw_len 越限。
            cut = text.rfind(b"\0", pos, limit)
            if cut < pos:
                raise SystemExit(
                    "text block: single string longer than %d bytes at offset %d"
                    % (TEXT_BLOCK, pos))
            end = cut + 1
        else:
            end = limit
        chunk = bytes(text[pos:end])
        if len(chunk) > TEXT_BLOCK:
            raise SystemExit("text block too large at offset %d: %d" % (pos, len(chunk)))
        blocks.append((pos, len(chunk), compress(chunk)))
        pos = end
    text_sec = bytearray()
    text_sec += struct.pack("<H", len(blocks))
    payload = bytearray()
    for raw_off, raw_len, comp in blocks:
        text_sec += struct.pack("<IIHH", raw_off, len(payload), len(comp), raw_len)
        payload += comp
    text_sec += payload

    missing_controls = set(control_by_pos) - control_seen
    if missing_controls:
        raise SystemExit("control frames not found: %s" % sorted(missing_controls))
    sec = {}
    wik_starts = [node_index[x] for x in
                  ("wik_titlein", "wik_chap2start", "wik_chap3start", "wik_chap4start")]
    meta_flags = 1 if NO_OP else 0
    sec["META"] = struct.pack("<HHHHHHH", node_index[graph["initial"]],
                              node_index[graph["wikInitial"]],
                              wik_starts[0], wik_starts[1], wik_starts[2], wik_starts[3],
                              meta_flags)
    buf = bytearray(struct.pack("<H", len(node_rows)))
    for r in node_rows:
        buf += struct.pack("<IHHBBBBHHII", r["first_frame"], r["frame_count"],
                           r["first_edge"], r["edge_count"], r["opt_count"],
                           SECTION_IDS.get(r["section"], 0), r["op"], 0,
                           r["first_opt"], r["chapter"], r["title"])
    sec["NODE"] = buf
    buf = bytearray(struct.pack("<H", len(edge_rows)))
    for to, kind, flag, op, val in edge_rows:
        buf += struct.pack("<HBBiBBxx", to, kind, flag, val, op, 0)
    sec["EDGE"] = buf
    buf = bytearray(struct.pack("<H", len(opt_rows)))
    for (toff, to, ek, ef, ev, wk, wf, wo, wv) in opt_rows:
        buf += struct.pack("<IHBBiBBBi", toff, to, ek, ef, ev, wk, wf, wo, wv)
    sec["OPT"] = buf
    buf = bytearray(struct.pack("<I", len(frame_rows)))
    for toff, bg, art in frame_rows:
        buf += struct.pack("<IHH", toff, bg, art)
    sec["FRAM"] = buf
    sec["TEXT"] = bytes(text_sec)

    chapters = graph["chapters"]
    buf = bytearray(struct.pack("<H", len(chapters)))
    for c in chapters:
        buf += struct.pack("<HBBII", node_index[c["id"]],
                           SECTION_IDS.get(c.get("section"), 0), 0,
                           strs.add(c.get("title", "")), strs.add(c.get("chapter", "")))
    sec["CHAP"] = buf

    gallery = json.loads(open(os.path.join(common, "gallery.txt"), encoding="utf-8").read())
    buf = bytearray(struct.pack("<H", len(gallery)))
    for g in gallery:
        buf += struct.pack("<HHI", media.bg(resolve(src, g["src"])), 0,
                           strs.add(g.get("title") or g.get("id")))
    sec["GALL"] = buf
    # STRS 必须在所有 strs.add 之后序列化，否则章节/CG 的偏移会落在段外。
    sec["STRS"] = bytes(strs.buf)

    # ---- OP / UI / audio ----
    op_root = os.path.join(common, "opening")
    op_files = sorted(os.path.join(r, f) for r, _, fs in os.walk(op_root) for f in fs)
    if not NO_OP:
        for p in op_files:
            media.op(p)
        buf = bytearray(struct.pack("<H", len(media.op_records)))
        for off, ln in media.op_records:
            buf += struct.pack("<II", off, ln)
        sec["OPFR"] = buf
        sec["OPBL"] = bytes(media.op_blob)

    for name in ("title-bg-dawn.jpg", "title-bg.jpg"):
        p2 = os.path.join(common, "ui", name)
        if os.path.exists(p2):
            media.ui(p2)
    buf = bytearray(struct.pack("<H", len(media.ui_records)))
    for off, ln, kind, _ in media.ui_records:
        buf += struct.pack("<IIHH", off, ln, kind, 0)
    sec["UI__"] = buf + bytes(media.ui_blob)

    tracks = [("title-bgm.opus", 304481), ("opening-bgm.opus", 199161)]
    audio_rows = []
    for name, ms in tracks:
        samples = int(round(ms * 48.0))    # ms * 48 samples per ms
        media.audio(os.path.join(common, name), ms, samples)
    # AUDT v1: u16 version, u16 count, 28 B/record。版本号让旧/新格式无法误读。
    buf = bytearray(struct.pack("<HH", 1, len(media.audio_records)))
    for off, ln, idx_off, packets, samples, pre_skip in media.audio_records:
        buf += struct.pack("<IIIIIII", off, ln, idx_off, packets, samples, 48000, pre_skip)
    sec["AUDT"] = buf
    sec["AUDI"] = bytes(media.audio_index)
    sec["AUDP"] = bytes(media.audio_packets)

    # ---- 媒体表 ----
    buf = bytearray(struct.pack("<H", len(media.bg_records)))
    for off, ln, w, h, crc in media.bg_records:
        buf += struct.pack("<IIHHI", off, ln, w, h, crc)
    sec["BGTB"] = buf
    sec["IMGS"] = bytes(media.bg_blob)

    buf = bytearray(struct.pack("<H", len(media.port_records)))
    for off, ln, w, h in media.port_records:
        buf += struct.pack("<IIHH", off, ln, w, h)
    sec["PORT"] = buf
    sec["PIMG"] = bytes(media.port_blob)

    buf = bytearray(struct.pack("<H", len(media.face_records)))
    for off, ln, w, h in media.face_records:
        buf += struct.pack("<IIHH", off, ln, w, h)
    sec["FACE"] = buf
    sec["FIMG"] = bytes(media.face_blob)

    buf = bytearray(struct.pack("<H", len(art_list)))
    first = 0
    for built in art_list:
        buf += struct.pack("<HH", first, len(built))
        first += len(built)
    sec["ART"] = buf
    buf = bytearray(struct.pack("<H", len(spr_rows)))
    for sp in spr_rows:
        buf += pack_sprite(sp)
    sprite_raw = bytes(buf[2:])
    block_records = 512
    sprite_blocks = [sprite_raw[i:i + block_records * 26]
              for i in range(0, len(sprite_raw), block_records * 26)]
    table = bytearray(struct.pack("<HHHH", len(spr_rows), len(sprite_blocks), block_records, 0))
    payload = bytearray()
    for raw in sprite_blocks:
        comp = compress(raw)
        table += struct.pack("<IHHI", len(payload), len(comp), len(raw) // 26, zlib.crc32(raw))
        payload += comp
    sec["SPCZ"] = bytes(table + payload)

    storage_stats = {}
    if quality_profile:
        methods = {os.path.normcase(os.path.normpath(resolve(src, path))): mode
                   for path, mode in quality_profile['palette_methods'].items()}
        actual_methods = {path: methods.get(os.path.normcase(os.path.normpath(path)), 'base')
                          for path in list(media.port_index)+list(media.face_index)}
        storage_stats['indexed'] = optimize_indexed(sec, media, actual_methods, compress, STAGE_W, STAGE_H)
        if quality_profile.get('compact_audio'):
            storage_stats['audio'] = compact_audio(sec)
    share_jpegs(sec)
    write_pack(args.out, sec, {
        "format": 2, "source_commit": args.source_commit,
        "stage": [STAGE_W, STAGE_H], "jpeg_quality": args.jpeg_quality,
        "op_quality": args.op_quality, "palette_colors": args.palette_colors,
        "indexed_format": "MIR/MIV16" if quality_profile else "MIR", "jpeg_storage": "JPS1", "sprite_storage": "SPCZ",
        "jpeg_quality_counts": media.jpeg_quality_counts,
        "text_pool": "sorted-unique-lossless",
        "text_block": TEXT_BLOCK, "text_blocks": len(blocks),
        "audio_bitrate": AUDIO_BITRATE,
        "nodes": len(node_rows), "frames": len(frame_rows), "options": len(opt_rows),
        "edges": len(edge_rows), "chapters": len(chapters), "gallery": len(gallery),
        "text_raw": len(text), "text_packed": len(text_sec),
        "bg_images": len(media.bg_records), "op_frames": len(media.op_records), "no_op": NO_OP,
        "portraits": len(media.port_records), "faces": len(media.face_records),
        "audio_packets": [r[3] for r in media.audio_records],
        "audio_samples": [r[4] for r in media.audio_records],
        "audio_pre_skip": [r[5] for r in media.audio_records],
        "art_sets": len(art_list), "sprites": len(spr_rows),
        "portrait_substitutions": media.override_count, "portrait_override_policy": override_config,
        "portrait_top_adjustments": media.top_adjustments,
        "portrait_max_top_adjustment": media.max_top_adjustment,
        "quality_profile": quality_profile, "offline_storage": storage_stats,
    })
    # Offline provenance for independent pack/coordinate checks; never in Flash.
    with open(os.path.join(args.out, "mahoyo.media-map.json"), "w", encoding="utf-8") as f:
        json.dump({"portraits": sorted(media.port_index, key=media.port_index.get),
                   "faces": sorted(media.face_index, key=media.face_index.get)}, f, indent=2)


def build_sprite(src, s, media):
    if isinstance(s, dict):
        path = s["src"]
        w, h = scale_x(s.get("width", 0)), scale_y(s.get("height", 0))
        left = scale_x(s.get("left", 0))
        top = scale_y(s.get("top", SRC_STAGE_H - s.get("height", 0)))
        op = int(round(float(s.get("opacity", 1)) * 255))
        patch = 0
        pw = ph = pl = pt = il = it = 0
        fi = 0xFFFF
    else:
        path = s[0]
        w, h, left = scale_x(s[1]), scale_y(s[2]), scale_x(s[3])
        op_raw = s[4] if len(s) > 4 and s[4] is not None else 1
        op = int(round(float(op_raw) * 255))
        top = scale_y(SRC_STAGE_H - s[2])
        if len(s) > 5 and s[5]:
            patch = 1
            pw, ph = scale_x(s[6]), scale_y(s[7])
            pl, pt = scale_x(s[8]), scale_y(s[9])
            il, it = scale_x(s[10]), scale_y(s[11])
            fi = media.face(resolve(src, s[5]))
        else:
            patch = 0
            pw = ph = pl = pt = il = it = 0
            fi = 0xFFFF
    pi = media.portrait(resolve(src, path))
    out = {"src": pi, "w": w, "h": h, "left": left, "top": top, "opacity": op,
           "patch": patch, "patch_w": pw, "patch_h": ph, "patch_left": pl,
           "patch_top": pt, "img_left": il, "img_top": it, "face": fi}
    replacement = media.portrait_overrides.get(path)
    if replacement:
        # Keep the original body/atlas registered above; only the displayed binding changes.
        new_w, new_h = scale_x(replacement["width"]), scale_y(replacement["height"])
        new_left = max(0, min(STAGE_W - new_w, left + (w - new_w) // 2))
        new_index = media.portrait(resolve(src, replacement["src"]))
        import numpy as np
        rows = np.flatnonzero(media.port_alpha[new_index].any(axis=1))
        if not len(rows):
            raise ValueError("reviewed replacement is fully transparent")
        # Keep short, pre-cropped bust images attached to the lower stage edge;
        # tall bodies may extend below it, with the visible head below the bar.
        new_top = max(scale_y(media.override_safe_top) - int(rows[0]),
                      STAGE_H - 1 - int(rows[-1]))
        out.update(src=new_index, w=new_w, h=new_h,
                   left=new_left, top=new_top, patch=0,
                   patch_w=0, patch_h=0, patch_left=0, patch_top=0,
                   img_left=0, img_top=0, face=0xFFFF)
        media.override_count += 1
    if media.keep_heads_below_header and out["opacity"]:
        shift = portrait_top_shift(out, media, scale_y(media.override_safe_top))
        if shift:
            # patch_top is a stage destination; img_top selects the atlas source.
            # Translate the whole character, never the atlas selection or backdrop.
            out["top"] += shift
            if out["patch"]:
                out["patch_top"] += shift
            media.top_adjustments += 1
            media.max_top_adjustment = max(media.max_top_adjustment, shift)
    return out


def portrait_top_shift(sp, media, safe_top):
    """Offline bounds of the visible body AND selected face viewport, in pixels."""
    import numpy as np
    alpha = media.port_alpha[sp["src"]]
    rows = np.flatnonzero(alpha.any(axis=1))
    first = sp["top"] + int(rows[0]) if len(rows) else STAGE_H
    if sp["patch"] and sp["face"] != 0xFFFF:
        face = media.face_alpha[sp["face"]]
        sx, sy = -sp["img_left"], -sp["img_top"]
        # Intersection is in the face viewport's local destination coordinates.
        x0, y0 = max(0, -sx), max(0, -sy)
        x1 = min(sp["patch_w"], face.shape[1] - sx)
        y1 = min(sp["patch_h"], face.shape[0] - sy)
        if x1 > x0 and y1 > y0:
            rows = np.flatnonzero(face[sy+y0:sy+y1, sx+x0:sx+x1].any(axis=1))
            if len(rows):
                first = min(first, sp["patch_top"] + y0 + int(rows[0]))
    return max(0, safe_top - first)


def pack_sprite(s):
    return struct.pack("<HHHhhBBHHhhhhH", s["src"], s["w"], s["h"], s["left"], s["top"],
                       s["opacity"], s["patch"], s["patch_w"], s["patch_h"],
                       s["patch_left"], s["patch_top"], s["img_left"], s["img_top"],
                       s["face"])


def write_pack(out_dir, sections, manifest):
    os.makedirs(out_dir, exist_ok=True)
    order = [t for t in SECTIONS if t in sections]
    hdr = 32
    dir_len = 16 * len(order)
    off = hdr + dir_len
    offsets = {}
    body = bytearray()
    for tag in order:
        data = sections[tag]
        pad = (-len(body)) % 4
        body += b"\0" * pad
        offsets[tag] = off + len(body)
        body += data
    total = off + len(body)
    profile = manifest.get('quality_profile')
    if profile and total > profile.get('max_pack_bytes', 0x676000):
        raise ValueError('Quality profile exceeds the declared assets budget')
    blob = bytearray(total)
    body_crc = zlib.crc32(bytes(body))
    struct.pack_into("<4sHHBBHIIII", blob, 0, b"MHYO", 2, hdr + dir_len, len(order), 0, 0,
                     total, body_crc, 0, 0)
    pos = hdr
    for tag in order:
        data = sections[tag]
        struct.pack_into("<4sIII", blob, pos, tag.encode("ascii"), offsets[tag], len(data),
                         zlib.crc32(data))
        pos += 16
    blob[off:] = body
    path = os.path.join(out_dir, "mahoyo.pack")
    open(path, "wb").write(blob)
    manifest.update({"pack_bytes": total, "pack_sha256": hashlib.sha256(blob).hexdigest(),
                     "body_crc32": body_crc,
                     "sections": {t: {"off": offsets[t], "len": len(sections[t])}
                                  for t in order}})
    json.dump(manifest, open(os.path.join(out_dir, "mahoyo.pack.json"), "w"), indent=1)
    print(json.dumps({k: v for k, v in manifest.items() if k != "sections"}, indent=1))
    for t in order:
        print("  %s %8d B" % (t, len(sections[t])))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--source", required=True)
    ap.add_argument("--out", required=True)
    ap.add_argument("--jpeg-quality", type=int, default=20)
    ap.add_argument("--op-quality", type=int, default=10)
    ap.add_argument("--palette-colors", type=int, default=16)
    ap.add_argument("--source-commit", default="")
    build(ap.parse_args())


if __name__ == "__main__":
    main()
