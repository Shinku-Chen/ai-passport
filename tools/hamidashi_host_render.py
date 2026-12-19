#!/usr/bin/env python3
"""Host renderer for final HMPK01 Hamidashi packs (320x240 1:1 frames).

Reads the production pack directly (IMAGE/BLOB/PICTURE/SPRITE/12-bit TEXT) and
reproduces the device geometry: 320x180 stage at the top, 60px dialogue panel,
speaker plate outside the panel, no page indicator, top-aligned 320x180 CG.
"""
from __future__ import annotations

import argparse
import io
import json
import struct
from pathlib import Path
from PIL import Image, ImageDraw, ImageFont

ROOT = Path(__file__).resolve().parent.parent
HEADER = struct.Struct("<8sIIHH")
SECTION = struct.Struct("<HHIII")
META_FMT = struct.Struct("<22I")
NODE_FMT = struct.Struct("<IIHI" + "H" * 11 + "BB")
FRAME_FMT = struct.Struct("<IHHHBB")
SPRITE_FMT = struct.Struct("<HHhhhhHHBBH")
PICTURE_FMT = struct.Struct("<HBB5H")
IMAGE_FMT = struct.Struct("<IIIIHHBBH")
UI_FMT = struct.Struct("<8H")
OP_FMT = struct.Struct("<IHHI")
OPCUE_FMT = struct.Struct("<IHH")
GALLERY_TAB_FMT = struct.Struct("<IHH")
GALLERY_GROUP_FMT = struct.Struct("<IHHBB")
GALLERY_ITEM_FMT = struct.Struct("<HI")
NODE_LABEL_FMT = struct.Struct("<I")

SEC_NAMES = [
    "META", "CHARTAB", "TEXT", "NODE", "FRAME", "PICTURE", "SPRITE",
    "EDGE", "COND", "CHOICE", "SET", "FLAG", "CHAPTER", "ROUTE",
    "ENDING", "GALLERY_TAB", "GALLERY_GROUP", "GALLERY_ITEM",
    "MEMORY", "SPEAKER", "IMAGE", "BLOB", "AUDIO", "UI", "OP", "OPCUE",
    "NODE_LABEL",
]
SEC_BY_ID = {i: n for i, n in enumerate(SEC_NAMES)}
SCREEN_W, SCREEN_H = 320, 240
STAGE_H = 180
PANEL_Y = 180
PANEL_H = 60
PANEL_RGB = (16, 44, 66)
PANEL_ALPHA = 210
TEXT_RGB = (0xF4, 0xF7, 0xFF)
ACCENT_RGB = (0x9B, 0xDA, 0xED)
DIM_RGB = (0x6F, 0x84, 0x96)
SPEAKER_BG = (0x0A, 0x18, 0x24, 200)


def read_varint(data, pos):
    value = 0
    shift = 0
    while True:
        b = data[pos]
        pos += 1
        value |= (b & 0x7F) << shift
        if not (b & 0x80):
            return value, pos
        shift += 7


def fixed_coord(d, src, dst):
    value = ((2 * d + 1) * src * 128) // (2 * dst)
    value = max(0, value - 64)
    return min(value, (src - 1) * 128)


class Pack:
    def __init__(self, path):
        self.raw = Path(path).read_bytes()
        magic, version, total, sec_count, flags = HEADER.unpack_from(self.raw, 0)
        if magic != b"HMPK01\0\0" or version != 1 or total != len(self.raw):
            raise SystemExit("not an HMPK01 v1 pack")
        self.sections = {}
        for i in range(sec_count):
            typ, sflags, off, count, size = SECTION.unpack_from(
                self.raw, HEADER.size + i * SECTION.size)
            name = SEC_BY_ID.get(typ)
            if name:
                self.sections[name] = (count, self.raw[off:off + size])
        self.meta = META_FMT.unpack_from(self.sections["META"][1], 0)
        (self.node_count, self.frame_count, self.picture_count, self.sprite_count,
         self.edge_count, self.cond_count, self.choice_count, self.set_count,
         self.flag_count, self.chapter_count, self.route_count, self.ending_count,
         self.gtab_count, self.ggroup_count, self.gitem_count, self.memory_count,
         self.speaker_count, self.image_count, self.text_codes,
         self.chartab_count, self.audio_count, self.initial_node) = self.meta
        self.chartab = list(struct.unpack(
            "<" + "H" * self.chartab_count,
            self.sections["CHARTAB"][1][:2 * self.chartab_count])) if self.chartab_count else []
        self.text_bytes = self.sections["TEXT"][1]
        self.nodes = [NODE_FMT.unpack_from(self.sections["NODE"][1], i * NODE_FMT.size)
                      for i in range(self.node_count)]
        self.node_labels = [NODE_LABEL_FMT.unpack_from(
            self.sections["NODE_LABEL"][1], i * NODE_LABEL_FMT.size)[0]
            for i in range(self.node_count)] if "NODE_LABEL" in self.sections else []
        self.frames = [FRAME_FMT.unpack_from(self.sections["FRAME"][1], i * FRAME_FMT.size)
                       for i in range(self.frame_count)]
        self.pictures = [PICTURE_FMT.unpack_from(self.sections["PICTURE"][1], i * PICTURE_FMT.size)
                         for i in range(self.picture_count)]
        self.sprites = [SPRITE_FMT.unpack_from(self.sections["SPRITE"][1], i * SPRITE_FMT.size)
                        for i in range(self.sprite_count)]
        self.images = [IMAGE_FMT.unpack_from(self.sections["IMAGE"][1], i * IMAGE_FMT.size)
                       for i in range(self.image_count)]
        self.blob = self.sections["BLOB"][1]
        self.ui = UI_FMT.unpack_from(self.sections["UI"][1], 0)
        self.op = OP_FMT.unpack_from(self.sections["OP"][1], 0)
        self.tabs = [GALLERY_TAB_FMT.unpack_from(self.sections["GALLERY_TAB"][1], i * GALLERY_TAB_FMT.size)
                     for i in range(self.gtab_count)]
        self.groups = [GALLERY_GROUP_FMT.unpack_from(self.sections["GALLERY_GROUP"][1], i * GALLERY_GROUP_FMT.size)
                       for i in range(self.ggroup_count)]
        self.items = [GALLERY_ITEM_FMT.unpack_from(self.sections["GALLERY_ITEM"][1], i * GALLERY_ITEM_FMT.size)
                      for i in range(self.gitem_count)]
        self.node_by_id = {self.decode_string(n[0]): idx for idx, n in enumerate(self.nodes)}
        self._img_cache = {}
        self._text_cache = {}

    def code_at(self, index):
        if index <= 0 or index >= self.text_codes:
            return 0
        b = self.text_bytes
        if index & 1:
            base = (index - 1) * 3 // 2
            return ((b[base + 1] & 0x0F) << 8) | b[base + 2]
        base = index * 3 // 2
        return (b[base] << 4) | (b[base + 1] >> 4)

    def decode_string(self, off):
        chars = []
        i = off
        while 0 < i < self.text_codes:
            code = self.code_at(i)
            if code == 0:
                break
            chars.append(chr(self.chartab[code - 1]))
            i += 1
        return "".join(chars)

    def decode_text(self, off, length):
        chars = []
        for i in range(length):
            code = self.code_at(off + i)
            if 0 < code <= len(self.chartab):
                chars.append(chr(self.chartab[code - 1]))
        return "".join(chars)

    def node_label(self, node_idx):
        if node_idx < len(self.node_labels):
            return self.decode_string(self.node_labels[node_idx])
        return ""

    def frame_text(self, node_idx, frame_idx):
        n = self.nodes[node_idx]
        f = self.frames[n[1] + frame_idx]
        return self.decode_text(n[3] + f[0], f[1])

    def frame_speaker(self, node_idx, frame_idx):
        n = self.nodes[node_idx]
        f = self.frames[n[1] + frame_idx]
        if f[3] == 0:
            return ""
        sp = self.sections["SPEAKER"][1]
        off = struct.unpack_from("<I", sp, f[3] * 4)[0]
        return self.decode_string(off)

    def decode_image(self, image_idx):
        if image_idx in self._img_cache:
            return self._img_cache[image_idx]
        off, length, mask_off, mask_len, w, h, kind, flags, pad = self.images[image_idx]
        jpeg = self.blob[off:off + length]
        with Image.open(io.BytesIO(jpeg)) as im:
            im = im.convert("RGB")
        alpha = None
        alpha_bits = 0
        if mask_len:
            mbytes = self.blob[mask_off:mask_off + mask_len]
            pos = 0
            if flags & 1:
                alpha_bits = (flags >> 1) & 7
                if alpha_bits < 2 or alpha_bits > 8:
                    raise SystemExit(f"unsupported alpha bits: {alpha_bits}")
                maxv = (1 << alpha_bits) - 1
                alpha = bytearray(w * h)
                for y in range(h):
                    runs, pos = read_varint(mbytes, pos)
                    if runs == 0 or runs > w:
                        raise SystemExit("invalid alpha runs")
                    lengths = []
                    for _ in range(runs):
                        run, pos = read_varint(mbytes, pos)
                        if run == 0:
                            raise SystemExit("invalid alpha run length")
                        lengths.append(run)
                    if sum(lengths) != w:
                        raise SystemExit("alpha row width mismatch")
                    val_bytes = (runs * alpha_bits + 7) // 8
                    if pos + val_bytes > len(mbytes):
                        raise SystemExit("alpha values truncated")
                    vals = mbytes[pos:pos + val_bytes]
                    pos += val_bytes
                    bitpos = 0
                    x = 0
                    for run in lengths:
                        value = 0
                        for _ in range(alpha_bits):
                            byte = vals[bitpos >> 3]
                            bit = (byte >> (7 - (bitpos & 7))) & 1
                            value = (value << 1) | bit
                            bitpos += 1
                        a = (value * 255 + maxv // 2) // maxv
                        start = y * w + x
                        alpha[start:start + run] = bytes([a]) * run
                        x += run
                if pos != len(mbytes):
                    raise SystemExit("alpha mask trailing bytes")
            else:
                stride = (w + 7) // 8
                bits = bytearray(stride * h)
                for y in range(h):
                    runs, pos = read_varint(mbytes, pos)
                    x = 0
                    opaque = False
                    for _ in range(runs):
                        run, pos = read_varint(mbytes, pos)
                        if opaque:
                            for xx in range(x, min(w, x + run)):
                                bits[y * stride + (xx >> 3)] |= (0x80 >> (xx & 7))
                        x += run
                        opaque = not opaque
                alpha = bits
        result = (im, alpha, alpha_bits, w, h, kind)
        self._img_cache[image_idx] = result
        return result

    def draw_image(self, canvas, image_idx, dst_x, dst_y, dst_w, dst_h, clip_h=STAGE_H):
        if image_idx == 0xFFFF or image_idx is None:
            return
        im, alpha, alpha_bits, sw, sh, kind = self.decode_image(image_idx)
        px = im.load()
        if sw <= 0 or sh <= 0 or dst_w <= 0 or dst_h <= 0:
            return
        cp = canvas.load()
        if alpha_bits:
            for dy in range(dst_h):
                cy = dst_y + dy
                if cy < 0 or cy >= clip_h or cy >= SCREEN_H:
                    continue
                yf = fixed_coord(dy, sh, dst_h)
                y0 = yf >> 7
                y1 = min(y0 + 1, sh - 1)
                fy = yf & 127
                wy0 = 128 - fy
                wy1 = fy
                row0 = y0 * sw
                row1 = y1 * sw
                for dx in range(dst_w):
                    cx = dst_x + dx
                    if cx < 0 or cx >= SCREEN_W:
                        continue
                    xf = fixed_coord(dx, sw, dst_w)
                    x0 = xf >> 7
                    x1 = min(x0 + 1, sw - 1)
                    fx = xf & 127
                    w00 = (128 - fx) * wy0
                    w01 = fx * wy0
                    w10 = (128 - fx) * wy1
                    w11 = fx * wy1
                    a = (alpha[row0 + x0] * w00 + alpha[row0 + x1] * w01 +
                         alpha[row1 + x0] * w10 + alpha[row1 + x1] * w11 + 8192) >> 14
                    if a == 0:
                        continue
                    p00 = px[x0, y0]
                    p01 = px[x1, y0]
                    p10 = px[x0, y1]
                    p11 = px[x1, y1]
                    pr = (p00[0] * w00 + p01[0] * w01 + p10[0] * w10 + p11[0] * w11 + 8192) >> 14
                    pg = (p00[1] * w00 + p01[1] * w01 + p10[1] * w10 + p11[1] * w11 + 8192) >> 14
                    pb = (p00[2] * w00 + p01[2] * w01 + p10[2] * w10 + p11[2] * w11 + 8192) >> 14
                    dr, dg, db = cp[cx, cy]
                    inv = 255 - a
                    cp[cx, cy] = (
                        min(255, pr + (dr * inv + 127) // 255),
                        min(255, pg + (dg * inv + 127) // 255),
                        min(255, pb + (db * inv + 127) // 255),
                    )
            return
        stride = (sw + 7) // 8
        for dy in range(dst_h):
            cy = dst_y + dy
            if cy < 0 or cy >= clip_h or cy >= SCREEN_H:
                continue
            sy = min(sh - 1, (dy * sh) // dst_h)
            for dx in range(dst_w):
                cx = dst_x + dx
                if cx < 0 or cx >= SCREEN_W:
                    continue
                sx = min(sw - 1, (dx * sw) // dst_w)
                if alpha is not None:
                    if not (alpha[sy * stride + (sx >> 3)] & (0x80 >> (sx & 7))):
                        continue
                cp[cx, cy] = px[sx, sy]

    def paste_cover_top(self, canvas, image_idx):
        if image_idx == 0xFFFF:
            return
        im, _, _, sw, sh, _ = self.decode_image(image_idx)
        dw = SCREEN_W
        dh = max(1, int(round(sw and (sh * SCREEN_W / sw))))
        if dh < STAGE_H:
            dh = STAGE_H
        if sw == SCREEN_W and sh == STAGE_H:
            canvas.paste(im, (0, 0))
        else:
            # match air_image cover-to-320x180 behaviour
            iw, ih = sw, sh
            if iw * STAGE_H > ih * SCREEN_W:
                dw = SCREEN_W
                dh = max(1, ih * SCREEN_W // iw)
            else:
                dh = STAGE_H
                dw = max(1, iw * STAGE_H // ih)
            resized = im.resize((dw, dh), Image.Resampling.NEAREST)
            canvas.paste(resized, ((SCREEN_W - dw) // 2, 0))


def blend_panel(canvas):
    """Fill y=180..239 with the default dialogue panel colour at alpha 210."""
    px = canvas.load()
    for y in range(PANEL_Y, SCREEN_H):
        for x in range(SCREEN_W):
            r, g, b = px[x, y]
            pr = (PANEL_RGB[0] * PANEL_ALPHA) // 255
            pg = (PANEL_RGB[1] * PANEL_ALPHA) // 255
            pb = (PANEL_RGB[2] * PANEL_ALPHA) // 255
            px[x, y] = (pr, pg, pb)


CLOSERS = set("、。，．！？：；」』）】》〉…ー〜～")
def wrap_text_c(text, font, budget=288):
    lines = []
    cur = ""
    width = 0.0
    for ch in text:
        if ch == "\n":
            lines.append(cur)
            cur = ""
            width = 0.0
            continue
        adv = font.getlength(ch)
        if width + adv > budget and width > 0:
            if ch in CLOSERS:
                cur += ch
                lines.append(cur)
                cur = ""
                width = 0.0
            else:
                lines.append(cur)
                cur = ch
                width = adv
        else:
            cur += ch
            width += adv
    if cur:
        lines.append(cur)
    return lines


def render_body(pack, node_idx, frame_idx, font_path, with_chapter=False):
    n = pack.nodes[node_idx]
    f = pack.frames[n[1] + frame_idx]
    pic = pack.pictures[f[2]]
    canvas = Image.new("RGB", (SCREEN_W, SCREEN_H), (0, 0, 0))
    pack.paste_cover_top(canvas, pic[0])
    for sid in pic[3:3 + pic[1]]:
        if sid == 0xFFFF:
            continue
        body_img, face_img, bx, by, fx, fy, fw, fh, opacity, sflags, spad = pack.sprites[sid]
        if opacity == 0:
            continue
        if body_img != 0xFFFF:
            _, _, _, sw, sh, _ = pack.decode_image(body_img)
            pack.draw_image(canvas, body_img, bx, by, sw, sh, STAGE_H)
        if face_img != 0xFFFF:
            pack.draw_image(canvas, face_img, fx, fy, fw, fh, STAGE_H)
    blend_panel(canvas)
    draw = ImageDraw.Draw(canvas, "RGBA")
    font = ImageFont.truetype(str(font_path), 16, layout_engine=ImageFont.Layout.BASIC)
    speaker = pack.frame_speaker(node_idx, frame_idx)
    if speaker:
        sw = int(round(font.getlength(speaker)))
        draw.rounded_rectangle([6, 158, 6 + sw + 12, 180], radius=6, fill=SPEAKER_BG)
        draw.text((12, 160), speaker, font=font, fill=ACCENT_RGB + (255,))
    text = pack.frame_text(node_idx, frame_idx)
    lines = wrap_text_c(text, font, 288)[:3]
    for i, line in enumerate(lines):
        draw.text((8, 182 + i * 19), line, font=font, fill=TEXT_RGB + (255,))
    if with_chapter:
        label = pack.node_label(node_idx)
        if label:
            draw.text((6, 4), label, font=font, fill=ACCENT_RGB + (255,))
    return canvas


def render_gallery_cg(pack, group_local, variant, font_path):
    tab = pack.tabs[0]
    g = pack.groups[tab[1] + group_local]
    item = pack.items[g[1] + variant]
    canvas = Image.new("RGB", (SCREEN_W, SCREEN_H), (0, 0, 0))
    pack.paste_cover_top(canvas, item[0])
    blend_panel(canvas)
    draw = ImageDraw.Draw(canvas, "RGBA")
    font = ImageFont.truetype(str(font_path), 16, layout_engine=ImageFont.Layout.BASIC)
    label = pack.decode_string(g[0])
    caption = f"{label} · 差分 {variant + 1}/{g[2]}"
    draw.text((8, 182), caption, font=font, fill=TEXT_RGB + (255,))
    draw.text((8, 204), "上/下 切换 · OK 返回", font=font, fill=DIM_RGB + (255,))
    return canvas


def render_op(pack, local_idx, font_path=None):
    first, count, fps, duration = pack.op
    canvas = Image.new("RGB", (SCREEN_W, SCREEN_H), (0, 0, 0))
    if count:
        idx = min(max(0, local_idx), count - 1)
        im, _, _, sw, sh, _ = pack.decode_image(first + idx)
        top = 30
        if sw == SCREEN_W and sh == STAGE_H:
            canvas.paste(im, (0, top))
        else:
            resized = im.resize((SCREEN_W, STAGE_H), Image.Resampling.NEAREST)
            canvas.paste(resized, (0, top))
    return canvas
