#!/usr/bin/env python3
"""Reconcile the Kanon KNPK01 pack against the upstream source graph/gallery/OP.

Read-only audit used for Stage 2 evidence: parses every pack section, rebuilds
the expected text/frame/delta/edge/choice/set/chapter/route/ending/gallery/memory
records from kanon-src, rebuilds the expected B192 image BLOB from source and
compares it byte-for-byte, and verifies the 5 fps/768-cue/670-frame OP schedule
against opening.js plus the Stage 1 reachability counts.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import re
import struct
import sys
from collections import Counter
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "tools"))
import kanon_pack as kp  # noqa: E402

NONE16 = 0xFFFF
VIS_KEEP = 0xFFFF
VIS_CLEAR = 0xFFFE
DATE_KEEP = 0xFFFFFFFF
COMP_OPS = {"==": kp.EXPR_EQ, "!=": kp.EXPR_NE, ">=": kp.EXPR_GE, ">": kp.EXPR_GT,
            "<=": kp.EXPR_LE, "<": kp.EXPR_LT}


def sha(b: bytes) -> str:
    return hashlib.sha256(b).hexdigest()


class Failure(Exception):
    pass


def check(cond, msg):
    if not cond:
        raise Failure(msg)


def load_source(src: Path):
    graph = json.loads((src / "graph.js").read_text(encoding="utf-8").split("=", 1)[1].strip().rstrip(";"))
    gallery = json.loads((src / "gallery.txt").read_text(encoding="utf-8"))
    nodes = graph["nodes"]
    node_ids = sorted(nodes.keys())
    node_frames = {}
    for nid in node_ids:
        frames = []
        for ch in nodes[nid].get("chunks", []):
            frames.extend(json.loads((src / "story" / ch["file"]).read_text(encoding="utf-8")))
        check(len(frames) == nodes[nid].get("count", 0), f"source frame count {nid}")
        node_frames[nid] = frames
    return graph, gallery, nodes, node_ids, node_frames


def parse_pack(path: Path):
    b = path.read_bytes()
    magic, ver, total, nsec, flags = kp.HEADER.unpack_from(b, 0)
    check(magic == kp.MAGIC and ver == kp.VERSION and total == len(b), "pack header")
    check(nsec == kp.SEC_COUNT, "pack section count")
    sections = {}
    for i, name in enumerate(kp.SEC_NAMES):
        typ, fl, off, count, size = kp.SECTION.unpack_from(b, kp.HEADER.size + i * kp.SECTION.size)
        check(typ == i and fl == 0 and off + size <= len(b), f"section {name} header")
        sections[name] = dict(off=off, count=count, size=size, data=b[off:off + size])
    meta_vals = kp.META_FMT.unpack_from(sections["META"]["data"], 0)
    keys = ["node_count","frame_count","picture_count","sprite_count","edge_count","cond_count",
            "choice_count","set_count","flag_count","chapter_count","route_count","ending_count",
            "gallery_tab_count","gallery_group_count","gallery_item_count","memory_count",
            "speaker_count","image_count","text_codes","chartab_count","audio_count","initial_node",
            "art_w","art_h","reserved0","reserved1"]
    meta = dict(zip(keys, meta_vals))
    chartab = struct.unpack_from("<" + "H" * meta["chartab_count"], sections["CHARTAB"]["data"], 0)
    packed = sections["TEXT"]["data"]
    n_codes = meta["text_codes"]
    check(len(packed) == (n_codes * 3 + 1) // 2, "TEXT packed size")
    codes_list = []
    for i in range(n_codes):
        if i & 1:
            base = (i - 1) * 3 // 2
            codes_list.append(((packed[base + 1] & 0x0F) << 8) | packed[base + 2])
        else:
            base = i * 3 // 2
            codes_list.append((packed[base] << 4) | ((packed[base + 1] >> 4) & 0x0F))
    codes = tuple(codes_list)

    def zstr(off, table=codes):
        out = []
        i = int(off)
        while i < len(table) and table[i] != 0:
            ci = table[i] - 1
            check(0 <= ci < len(chartab), f"chartab index at {i}")
            out.append(chr(chartab[ci]))
            i += 1
        check(i < len(table), f"unterminated text string at {off}")
        return "".join(out)

    def text_copy(off, n):
        return "".join(chr(chartab[c - 1]) for c in codes[off:off + n])

    def unpack_all(fmt, sec):
        sz = fmt.size
        data = sections[sec]["data"]
        cnt = sections[sec]["count"]
        check(len(data) == sz * cnt, f"section {sec} size/count")
        return [fmt.unpack_from(data, i * sz) for i in range(cnt)]

    # Raw records.
    pack = {"b": b, "meta": meta, "sections": sections, "zstr": zstr, "text_copy": text_copy, "codes": codes, "chartab": chartab}
    pack["nodes"] = unpack_all(kp.NODE_FMT, "NODE")
    pack["frames"] = unpack_all(kp.FRAME_FMT, "FRAME")
    pack["deltas"] = unpack_all(kp.VISDELTA_FMT, "VISDELTA")
    pack["edges"] = unpack_all(kp.EDGE_FMT, "EDGE")
    pack["conds"] = unpack_all(kp.EXPR_FMT, "COND")
    pack["choices"] = unpack_all(kp.CHOICE_FMT, "CHOICE")
    pack["sets"] = unpack_all(kp.SET_FMT, "SET")
    pack["flags"] = unpack_all(kp.FLAG_FMT, "FLAG")
    pack["chapters"] = unpack_all(kp.CHAPTER_FMT, "CHAPTER")
    pack["routes"] = unpack_all(kp.ROUTE_FMT, "ROUTE")
    pack["endings"] = unpack_all(kp.ENDING_FMT, "ENDING")
    pack["gtabs"] = unpack_all(kp.GALLERY_TAB_FMT, "GALLERY_TAB")
    pack["ggroups"] = unpack_all(kp.GALLERY_GROUP_FMT, "GALLERY_GROUP")
    pack["gitems"] = unpack_all(kp.GALLERY_ITEM_FMT, "GALLERY_ITEM")
    pack["memories"] = unpack_all(kp.MEMORY_FMT, "MEMORY")
    pack["images"] = unpack_all(kp.IMAGE_FMT, "IMAGE")
    pack["audios"] = unpack_all(kp.AUDIO_FMT, "AUDIO")
    pack["ui"] = kp.UI_FMT.unpack_from(sections["UI"]["data"], 0)
    pack["op"] = kp.OP_FMT.unpack_from(sections["OP"]["data"], 0)
    pack["opcues"] = unpack_all(kp.OPCUE_FMT, "OPCUE")
    pack["labels"] = unpack_all(kp.NODE_LABEL_FMT, "NODE_LABEL")
    pack["speakers"] = struct.unpack_from("<" + "I" * meta["speaker_count"], sections["SPEAKER"]["data"], 0)
    pack["speaker_str"] = [zstr(x) for x in pack["speakers"]]
    return pack


def expected_delta(pack, delta_idx, ov, img_index):
    """Compare a pack VISDELTA against a source visual delta object (or None)."""
    if delta_idx == NONE16:
        if not ov:
            return None
        exp_b = None
        exp_p = "keep"
        exp_d = None
        if "b" in ov and ov["b"]:
            exp_b = ov["b"]
        if "p" in ov:
            p = ov.get("p") or []
            check(len(p) <= 1, f"multi-sprite delta {ov}")
            exp_p = "clear" if len(p) == 0 else p[0][0]
        if "d" in ov and ov["d"] is not None:
            exp_d = ov["d"]
        if exp_b is None and exp_p == "keep" and exp_d is None:
            return None
        raise Failure(f"delta expected explicit but pack has NONE16: {ov}")
    bg, sprite, date_off = pack["deltas"][delta_idx]
    exp_b = VIS_KEEP
    exp_p = VIS_KEEP
    exp_d = DATE_KEEP
    if ov:
        if "b" in ov and ov["b"]:
            exp_b = img_index[ov["b"]]
        if "p" in ov:
            p = ov.get("p") or []
            check(len(p) <= 1, f"multi-sprite delta {ov}")
            exp_p = VIS_CLEAR if len(p) == 0 else img_index[p[0][0]]
        if "d" in ov and ov["d"] is not None:
            exp_d = ov["d"]
    check(bg == exp_b, f"delta bg mismatch: {bg} vs {exp_b} ({ov})")
    check(sprite == exp_p, f"delta sprite mismatch: {sprite} vs {exp_p} ({ov})")
    if exp_d == DATE_KEEP:
        check(date_off == DATE_KEEP, f"delta date mismatch: keep vs {date_off}")
    else:
        got = pack["zstr"](date_off)
        check(got == exp_d, f"delta date mismatch: {got!r} vs {exp_d!r}")
    return None


def parse_set_pair(pair, flag_index):
    k = pair[0]
    var = flag_index[k]
    if len(pair) >= 3:
        op = pair[1]
        val = pair[2]
        if op == "+=":
            return var, kp.SET_ADD, int(val)
        if op == "-=":
            return var, kp.SET_ADD, -int(val)
        if op == "=":
            if isinstance(val, str) and val.startswith("@"):
                return var, kp.SET_COPY, flag_index[val[1:]]
            return var, kp.SET_SET, int(val)
        raise Failure(f"unsupported set {pair}")
    val = pair[1]
    if isinstance(val, str) and val.startswith("@"):
        return var, kp.SET_COPY, flag_index[val[1:]]
    return var, kp.SET_SET, int(val)


def parse_expr_tokens(cond, flag_index):
    if not cond or not cond[0]:
        return []
    parts = [p.strip() for p in cond[0].split("&&")]
    toks = []
    for i, part in enumerate(parts):
        m = re.fullmatch(r"(\w+)\s*(==|!=|<=|>=|<|>)\s*(-?\d+)", part)
        check(m is not None, f"unsupported cond {cond}")
        if i:
            toks.append((kp.EXPR_AND, 0))
        toks.append((kp.EXPR_PUSH_VAR, flag_index[m.group(1)]))
        toks.append((kp.EXPR_PUSH_NUM, int(m.group(3))))
        toks.append((COMP_OPS[m.group(2)], 0))
    return toks


def expected_images(src: Path, art_w=192, art_h=108, scene_q=36, sprite_q=60, alpha_bits=4,
                    title_q=45, op_q=38, op_fps=5):
    """Rebuild the exact B192 image blob from source (same logic as kanon_pack.py)."""
    graph, gallery, nodes, node_ids, node_frames = load_source(src)
    blob = bytearray()
    recs = []
    img_index = {}
    bytes_by_kind = Counter()
    count_by_kind = Counter()
    scale = art_w / kp.REF_W

    def add_image(rel, kind, data, mask=b"", w=0, h=0, flags=0, bx=0, by=0):
        off = len(blob)
        blob.extend(data)
        mask_off = len(blob) if mask else 0
        blob.extend(mask)
        idx = len(recs)
        img_index[rel] = idx
        recs.append(dict(rel=rel, off=off, len=len(data), mask_off=mask_off, mask_len=len(mask),
                         w=w, h=h, kind=kind, flags=flags, bx=bx, by=by))
        bytes_by_kind[kind] += len(data) + len(mask)
        count_by_kind[kind] += 1
        return idx

    scene_files = []
    for sub in ("bg", "cg"):
        for p in sorted((src / "images" / sub).rglob("*.jpg")):
            scene_files.append((f"/common/images/{sub}/{p.relative_to(src / 'images' / sub).as_posix()}", p))
    for p in sorted((src / "images").glob("*.jpg")):
        scene_files.append((f"/common/images/{p.name}", p))
    check(len(scene_files) == 308, "source scene count")
    for rel, p in scene_files:
        with kp.Image.open(p) as im:
            im2 = kp.fit_stage(im, art_w, art_h)
            data = kp.jpeg_bytes(im2, scene_q, 2)
        add_image(rel, kp.IMG_SCENE, data, w=art_w, h=art_h)

    sprite_pos = {}
    for nid in node_ids:
        for fr in node_frames[nid]:
            for it in fr.get("p") or []:
                if not isinstance(it, list) or len(it) < 5:
                    continue
                key = (int(it[1]), int(it[2]), int(it[3]), int(it[4]))
                if it[0] in sprite_pos:
                    check(sprite_pos[it[0]] == key, f"sprite position not fixed {it[0]}")
                sprite_pos[it[0]] = key
    sprite_paths = sorted((src / "images/sp").rglob("*.png"))
    check(len(sprite_paths) == 380, "source sprite count")
    for p in sprite_paths:
        rel = f"/common/images/sp/{p.relative_to(src / 'images' / 'sp').as_posix()}"
        with kp.Image.open(p) as im:
            rgba = im.convert("RGBA")
            tw = max(1, round(rgba.width * scale))
            th = max(1, round(rgba.height * scale))
            rgba = rgba.resize((tw, th), kp.Image.Resampling.LANCZOS)
            alpha = rgba.getchannel("A")
            rgb = kp.bleed_mask_rgb(rgba, 128, 2)
            data = kp.jpeg_bytes(rgb, sprite_q, 0)
            mask = kp.rle_alpha(alpha, alpha_bits) if alpha.getextrema() != (255, 255) else b""
        w0, h0, left0, top0 = sprite_pos[rel]
        bx = round(left0 * scale)
        by = round(top0 * scale)
        flags = (1 | (alpha_bits << 1)) if mask else 0
        add_image(rel, kp.IMG_FACE, data, mask, w=tw, h=th, flags=flags, bx=bx, by=by)

    with kp.Image.open(src / "ui/title-bg.jpg") as im:
        data = kp.jpeg_bytes(kp.fit_stage(im, art_w, art_h), title_q, 2)
    tid = add_image("/common/ui/title-bg.jpg", kp.IMG_TITLE, data, w=art_w, h=art_h)
    check(tid == 688, "title index 688")
    with kp.Image.open(src / "logo.png") as im:
        logo = im.convert("RGB").resize((art_h, art_h), kp.Image.Resampling.LANCZOS)
        data = kp.jpeg_bytes(logo, title_q, 2)
    add_image("/common/logo.png", kp.IMG_TITLE, data, w=art_h, h=art_h)

    op_js = (src / "opening.js").read_text(encoding="utf-8")
    src_cues = json.loads(re.search(r"export const OPENING_CUES = (\[\[.*?\]\]);", op_js, re.S).group(1))
    op_duration_ms = 153570
    step = 1000 // op_fps
    sample_times = list(range(0, op_duration_ms + 1, step))

    def src_cue_kf(ms):
        lo, hi, ans = 0, len(src_cues) - 1, 0
        while lo <= hi:
            mid = (lo + hi) // 2
            if src_cues[mid][0] <= ms:
                ans = mid; lo = mid + 1
            else:
                hi = mid - 1
        return src_cues[ans][1]

    op_unique = []
    op_cues = []
    last_kf = -1
    local = -1
    for at in sample_times:
        kf = src_cue_kf(min(at, op_duration_ms - 1))
        if kf != last_kf:
            op_unique.append(kf); local += 1; last_kf = kf
        op_cues.append((at, local))
    op_first = len(recs)
    for kf in op_unique:
        p = src / "opening" / f"{kf // 48:02d}" / f"{kf % 48:02d}.jpg"
        with kp.Image.open(p) as im:
            data = kp.jpeg_bytes(kp.fit_stage(im, art_w, art_h), op_q, 2)
        add_image(f"/common/opening/{kf}", kp.IMG_OP, data, w=art_w, h=art_h)
    return dict(blob=bytes(blob), recs=recs, img_index=img_index, bytes_by_kind=bytes_by_kind,
                count_by_kind=count_by_kind, op_unique=op_unique, op_cues=op_cues,
                op_first=op_first, op_src_cues=src_cues, op_duration_ms=op_duration_ms,
                sprite_pos=sprite_pos)


def audit(pack_path: Path, src: Path, stage1: Path, out: Path):
    pack = parse_pack(pack_path)
    graph, gallery, nodes, node_ids, node_frames = load_source(src)
    m = pack["meta"]
    check(m["node_count"] == 1349 and m["frame_count"] == 37547 and m["choice_count"] == 330, "core counts")
    check(m["edge_count"] == 1974 and m["flag_count"] == 79, "edge/flag counts")
    check(m["chapter_count"] == 24 and m["route_count"] == 8 and m["ending_count"] == 11, "chapter/route/ending counts")
    check(m["art_w"] == 192 and m["art_h"] == 108, "B192 meta")
    check(m["gallery_tab_count"] == 7 and m["gallery_group_count"] == 152 and m["gallery_item_count"] == 306, "gallery counts")
    check(m["memory_count"] == 152 and m["image_count"] == 1360 and m["audio_count"] == 2, "memory/image/audio counts")

    # Decode pack strings for nodes/flags/etc.
    pack_node_ids = [pack["zstr"](n[0]) for n in pack["nodes"]]
    check(pack_node_ids == node_ids, "node order/ids match sorted source")
    node_index = {nid: i for i, nid in enumerate(node_ids)}
    pack_flag_names = [pack["zstr"](f[0]) for f in pack["flags"]]
    flag_set = set(kp.CLEAR_KEYS) | {"v_12001", "v_12002"}
    for n in nodes.values():
        for e in [*(n.get("next") or []), *(n.get("choices") or [])]:
            if e.get("when") and e["when"][0]:
                flag_set.update(re.findall(r"([A-Za-z_]\w*)\s*(?:==|!=|<=|>=|<|>)\s*-?\d+", e["when"][0]))
        for sp in n.get("sets") or []:
            flag_set.add(sp[0])
        for cname in n.get("complete") or []:
            flag_set.add(cname)
        for ch in n.get("choices") or []:
            if ch.get("effect"):
                flag_set.add(ch["effect"][0])
    flag_names_expected = sorted(flag_set)
    check(pack_flag_names == flag_names_expected, "flag name table matches source")
    flag_index = {name: i for i, name in enumerate(pack_flag_names)}
    check(set(pack_flag_names) == set(flag_names_expected), "flag names set")
    check(len(pack_flag_names) == 79, "79 flags")
    global_names = sorted(pack_flag_names[i] for i, f in enumerate(pack["flags"]) if f[2] & 1)
    check(global_names == sorted(kp.GLOBALS), "global flag set")

    # Rebuild expected images / OP schedule and compare BLOB prefix byte-for-byte.
    exp = expected_images(src)
    check(len(exp["recs"]) == 1360, f"expected image count {len(exp['recs'])}")
    check(len(exp["recs"]) == m["image_count"], "image count matches")
    for i, (got, want) in enumerate(zip(pack["images"], exp["recs"])):
        keys = ["off", "len", "mask_off", "mask_len", "w", "h", "kind", "flags", "bx", "by"]
        for k in keys:
            check(got[keys.index(k)] == want[k], f"image {i} {want['rel']} field {k}: {got[keys.index(k)]} != {want[k]}")
    blob = pack["sections"]["BLOB"]["data"]
    check(blob.startswith(exp["blob"]), "pack image BLOB prefix matches rebuilt source B192 image blob")
    check(pack["images"][0][0] == 0 and pack["images"][-1][0] > 0, "image blob offsets")
    # Audio records live after the image blob inside BLOB.
    first_audio_off = min(a[0] for a in pack["audios"])
    check(first_audio_off == len(exp["blob"]), f"audio starts after image blob: {first_audio_off} != {len(exp['blob'])}")
    check(first_audio_off + sum(a[1] for a in pack["audios"]) == len(blob), "audio occupies rest of BLOB")
    op = pack["op"]
    check(op == (exp["op_first"], len(exp["op_unique"]), 5, 153570), f"OP meta {op}")
    check(len(pack["opcues"]) == len(exp["op_cues"]) == 768, "768 OP cues")
    for i, ((at, local, pad), (eat, elocal)) in enumerate(zip(pack["opcues"], exp["op_cues"])):
        check(at == eat and local == elocal and pad == 0, f"OP cue {i} mismatch")
    check(len(exp["op_src_cues"]) == 799, "799 source OP cues")
    check(len(exp["op_unique"]) == 670, "670 unique OP keyframes")
    # UI images point to title-bg and logo.
    check(pack["ui"][0] == exp["img_index"]["/common/ui/title-bg.jpg"], "UI title[0] -> title-bg")
    check(pack["ui"][4] == exp["img_index"]["/common/logo.png"], "UI logo -> logo.png")

    # Reconcile nodes/frames/edges/choices/sets.
    op_total = 0
    frame_text_chars = 0
    for nid, (rec, src_n) in zip(node_ids, zip(pack["nodes"], [nodes[x] for x in node_ids])):
        (id_off, frame_first, frame_count, text_base, edge_first, edge_count, choice_first, choice_count,
         set_first, set_count, comp_first, comp_count, chapter, route_i, ending, exit_delta) = rec
        check(pack["zstr"](id_off) == nid, f"node id {nid}")
        src_frames = node_frames[nid]
        check(frame_count == len(src_frames) == src_n.get("count", 0), f"node frame count {nid}")
        # sets
        src_sets = src_n.get("sets") or []
        check(set_count == len(src_sets), f"sets count {nid}")
        for j, sp in enumerate(src_sets):
            var, op, pad, val = pack["sets"][set_first + j]
            evar, eop, eval_ = parse_set_pair(sp, flag_index)
            check((var, op, pad, val & 0xFFFFFFFF) == (evar, eop, 0, eval_ & 0xFFFFFFFF), f"set {nid}[{j}]")
        src_comp = src_n.get("complete") or []
        check(comp_count == len(src_comp), f"complete count {nid}")
        for j, cname in enumerate(src_comp):
            var, op, pad, val = pack["sets"][comp_first + j]
            check((var, op, val, pad) == (flag_index[cname], kp.SET_SET, 1, 0), f"complete {nid}[{j}]")
        # next edges
        src_next = src_n.get("next") or []
        check(edge_count == len(src_next), f"edges count {nid}")
        for j, x in enumerate(src_next):
            (to, neg, cc, cf, pad, svar, sop, p1, sval, p2, svar2, sop2, p3, sval2, p4) = pack["edges"][edge_first + j]
            eto = node_index.get(x.get("to"), kp.TARGET_END if x.get("to") == "@end" else kp.TARGET_MISSING)
            toks = parse_expr_tokens(x.get("when"), flag_index)
            check(to == eto and neg == 0 and cc == len(toks) and pad == 0, f"edge {nid}[{j}] header")
            for k, (eop, earg) in enumerate(toks):
                gop, gpad, garg = pack["conds"][cf + k]
                check((gop, garg, gpad) == (eop, earg, 0), f"edge cond {nid}[{j}][{k}]")
            check((svar, svar2, p1, p2, p3, p4) == (NONE16, NONE16, 0, 0, 0, 0), f"edge sets unused {nid}[{j}]")
        # choices
        src_choices = src_n.get("choices") or []
        check(choice_count == len(src_choices), f"choices count {nid}")
        for j, c in enumerate(src_choices):
            (text_off, to, cf, cc, neg, ev, eo, p0, ec, p1, ev2, eo2, p2, ec2, p3) = pack["choices"][choice_first + j]
            check(pack["zstr"](text_off) == c.get("text", ""), f"choice text {nid}[{j}]")
            eto = node_index.get(c.get("to"), kp.TARGET_END if c.get("to") == "@end" else kp.TARGET_MISSING)
            toks = parse_expr_tokens(c.get("when"), flag_index)
            check(to == eto and neg == 0 and cc == len(toks) and p0 == 0 and p1 == 0 and p2 == 0 and p3 == 0, f"choice header {nid}[{j}]")
            for k, (eop, earg) in enumerate(toks):
                gop, gpad, garg = pack["conds"][cf + k]
                check((gop, garg, gpad) == (eop, earg, 0), f"choice cond {nid}[{j}][{k}]")
            if c.get("effect"):
                evar, eop, eval_ = parse_set_pair(c["effect"], flag_index)
                check((ev, eo, ec) == (evar, eop, eval_), f"choice effect {nid}[{j}]")
            else:
                check(ev == NONE16, f"choice no effect {nid}[{j}]")
            check(ev2 == NONE16, f"choice second effect unused {nid}[{j}]")
        # frames & deltas
        for j, fr in enumerate(src_frames):
            text_off, text_len, delta, speaker, flags, pad = pack["frames"][frame_first + j]
            src_text = fr.get("t", "") or ""
            check(pack["codes"][text_base + text_off + text_len] == 0, f"frame text terminator {nid}[{j}]")
            check(pack["text_copy"](text_base + text_off, text_len) == src_text, f"frame text {nid}[{j}]")
            check(pack["codes"][text_base + text_off + text_len] == 0, f"frame text terminator {nid}[{j}]")
            check(pack["speaker_str"][speaker] == (fr.get("s", "") or ""), f"frame speaker {nid}[{j}]")
            exp_flags = 1 if j in set(int(x) for x in (src_n.get("ops") or [])) else 0
            check(flags == exp_flags and pad == 0, f"frame flags {nid}[{j}]")
            if flags & 1:
                op_total += 1
            frame_text_chars += len(src_text)
            expected_delta(pack, delta, fr, exp["img_index"])
        # exitVis
        if src_n.get("exitVis"):
            check(exit_delta != NONE16, f"exitVis missing {nid}")
            expected_delta(pack, exit_delta, src_n["exitVis"], exp["img_index"])
        else:
            check(exit_delta == NONE16, f"exitVis unexpected {nid}")
        # chapter/route/ending indices
        check(ending == (next((i for i, e in enumerate(graph.get("endings", [])) if e["node"] == nid), NONE16)), f"ending index {nid}")
        check(chapter != NONE16, f"chapter assigned {nid}")
        check(route_i < m["route_count"], f"route index {nid}")
        check(pack["zstr"](pack["labels"][node_index[nid]][0]) == (src_n.get("title") or nid), f"node label {nid}")
    check(op_total == 1, f"OP-trigger frames {op_total}")

    # Chapters/routes/endings.
    route_order = [("common", "共通线"), ("ayu", "月宫亚由线"), ("nayuki", "水濑名雪线"),
                   ("makoto", "泽渡真琴线"), ("mai", "川澄舞线"), ("sayuri", "仓田佐祐理线"),
                   ("shiori", "美坂栞线"), ("extras", "未采用章回 · 特典")]
    route_rank = {rid: i for i, (rid, _) in enumerate(route_order)}
    ch_raw = [dict(scene=c["scene"], node=c["node"], title=c["title"], route=c["route"],
                   initVis=c.get("initVis"), extra=False) for c in graph.get("chapters", [])]
    ch_raw.append(dict(scene="extras", node="seen120_156474", title="未采用章回 · 真琴清晨",
                       route="extras", initVis={"b": "/common/images/bg_black.jpg", "p": []}, extra=True))
    ch_raw.sort(key=lambda c: (route_rank.get(c["route"], 99), 0 if not c["extra"] else 1))
    check(len(ch_raw) == 24, "expected chapter list length")
    ci = 0
    ri = 0
    for rid, rtitle in route_order:
        items = [c for c in ch_raw if c["route"] == rid]
        if not items:
            continue
        r_title_off, r_first, r_count, r_entry, r_flags = pack["routes"][ri]
        check(pack["zstr"](r_title_off) == rtitle, f"route title {rid}")
        check(r_first == ci and r_count == len(items), f"route chapters {rid}")
        check(pack["zstr"](pack["nodes"][r_entry][0]) == items[0]["node"], f"route entry {rid}")
        for c in items:
            c_title_off, c_node, c_init, c_flags, c_pad = pack["chapters"][ci]
            check(pack["zstr"](c_title_off) == c["title"], f"chapter title {c['node']}")
            check(c_node == node_index[c["node"]], f"chapter node {c['node']}")
            check(c_flags == 1 and c_pad == 0, f"chapter flags {c['node']}")
            if c.get("initVis"):
                check(c_init != NONE16, f"chapter initVis missing {c['node']}")
                expected_delta(pack, c_init, c["initVis"], exp["img_index"])
            else:
                check(c_init == NONE16, f"chapter initVis unexpected {c['node']}")
            ci += 1
        ri += 1
    check(ci == 24 and ri == 8, "all chapters/routes checked")
    for i, e in enumerate(graph.get("endings", [])):
        t_off, b_off, node_i, route_i, resv = pack["endings"][i]
        check(pack["zstr"](t_off) == e["title"], f"ending title {e['id']}")
        check(pack["zstr"](b_off) == "", f"ending body empty {e['id']}")
        check(node_i == node_index[e["node"]] and route_i == route_rank[e["route"]] and resv == 0, f"ending row {e['id']}")

    # Gallery + recall memory rows, including 152 first-occurrence rows.
    first_occ = {}
    for nid in node_ids:
        for fi, fr in enumerate(node_frames[nid]):
            imgs = []
            if fr.get("b"):
                imgs.append(fr["b"])
            for p in fr.get("p") or []:
                if p and p[0]:
                    imgs.append(p[0])
            for im in imgs:
                if im not in first_occ:
                    first_occ[im] = (nid, fi)
    gallery_groups = []
    gi = 0
    tabs = gallery.get("tabs", [])
    check(len(tabs) == 7, "source gallery tabs 7")
    gitem_cursor = 0
    for ti, tab in enumerate(tabs):
        t_off, fg, cnt = pack["gtabs"][ti]
        check(pack["zstr"](t_off) == tab.get("title", tab.get("id", "")), f"gallery tab title {ti}")
        check(fg == gi and cnt == len(tab.get("groups", [])), f"gallery tab groups {ti}")
        for grp in tab.get("groups", []):
            key = grp.get("key", "") or grp.get("title", "") or grp.get("id", "")
            l_off, fi, vc, gtab, pad = pack["ggroups"][gi]
            check(pack["zstr"](l_off) == key, f"gallery group key {gi}")
            check(fi == gitem_cursor and vc == len(grp.get("variants", [])) and gtab == ti and pad == 0, f"gallery group {gi}")
            for vi, v in enumerate(grp.get("variants", [])):
                image_i, label_off = pack["gitems"][gitem_cursor]
                check(image_i == exp["img_index"][v], f"gallery item image {gi}/{vi}")
                check(pack["zstr"](label_off) == f"差分 {vi + 1}", f"gallery item label {gi}/{vi}")
                gitem_cursor += 1
            gallery_groups.append((tab.get("id"), key, list(grp.get("variants", [])), gi))
            gi += 1
    check(gi == 152 and gitem_cursor == 306, "gallery totals")
    image_only = 0
    story_mem = 0
    for mem_i, (tab_id, key, variants, gi2) in enumerate(gallery_groups):
        id_off, title_off, char_off, m_node, m_frame, m_group, m_pad = pack["memories"][mem_i]
        check(pack["zstr"](id_off) == f"R{gi2:03d}", f"memory id {gi2}")
        check(pack["zstr"](title_off) == key, f"memory title {gi2}")
        check(pack["zstr"](char_off) == next((t.get("title", "") for t in tabs if t.get("id") == tab_id), ""), f"memory char {gi2}")
        hit = next((first_occ[v] for v in variants if v in first_occ), None)
        if hit:
            check(m_node == node_index[hit[0]] and m_frame == hit[1], f"memory first occurrence {gi2}")
            story_mem += 1
        else:
            check(m_node == NONE16 and m_frame == 0, f"memory image-only {gi2}")
            image_only += 1
        check(m_group == gi2 and m_pad == 0, f"memory group {gi2}")
    check(story_mem == 122 and image_only == 30, f"memory split {story_mem}/{image_only}")

    # Audio metadata.
    audio_info = []
    for off, ln, rate, ch, kind in pack["audios"]:
        check(rate == 8000 and ch == 1 and ln % 1028 == 0, f"audio {kind} format")
        check(off >= first_audio_off and off + ln <= len(blob), f"audio {kind} range")
        blocks = ln // 1028
        audio_info.append(dict(kind=kind, bytes=ln, rate=rate, blocks=blocks,
                               encoded_samples=blocks * 2048, seconds=round(blocks * 2048 / rate, 3),
                               source_bytes=src.joinpath("title-bgm.opus" if kind == 0 else "opening-bgm.opus").stat().st_size))
    check(len(audio_info) == 2 and [a["kind"] for a in audio_info] == [0, 1], "audio kinds 0/1")
    check(audio_info[0]["bytes"] == 510916 and audio_info[1]["bytes"] == 616800, "audio bytes match 8k encode")

    # Stage 1 reachability reconciliation.
    reach = json.loads((stage1 / "reachability.json").read_text(encoding="utf-8"))
    full = reach["fullReachability"]
    pack_ids = set(node_ids)
    unreachable_expected = {"seen090_154244", "seen120_156474", "seen180_135040"}
    unreachable_stage1 = set(full["unreachableNodes"])
    check(unreachable_stage1 == unreachable_expected, f"Stage 1 unreachable set {sorted(unreachable_stage1)}")
    reached = pack_ids - unreachable_stage1
    check(reached <= pack_ids and len(reached) == full["reachedNodes"] == 1346, "every Stage 1 reachable node exists in pack")
    check(full["choicesReached"] == 330, "330 choices reachable")
    unreachable_pack = sorted(pack_ids - reached)
    check(set(unreachable_pack) == unreachable_expected, f"3 unreachable nodes in pack: {unreachable_pack}")
    reachable_frames = sum(nodes[nid].get("count", 0) for nid in reached)
    total_frames = sum(nodes[nid].get("count", 0) for nid in node_ids)
    check(total_frames == 37547 and reachable_frames == 37514, f"frame totals {total_frames}/{reachable_frames}")
    # Preview entry exists only in extras route/chapter, not in graph chapters.
    check("seen120_156474" not in {c["node"] for c in graph.get("chapters", [])}, "preview node absent from main graph chapters")
    check(pack["zstr"](pack["nodes"][node_index["seen120_156474"]][0]) == "seen120_156474", "preview node in pack")
    ep = json.loads((stage1 / "endings-paths.json").read_text(encoding="utf-8"))
    check(ep["totalEndings"] == 11 and ep["reachableEndings"] == 11, "11 endings in stage1")
    for e in ep["endings"]:
        idx = next(i for i, ge in enumerate(graph["endings"]) if ge["id"] == e["id"])
        check(node_index[graph["endings"][idx]["node"]] == pack["endings"][idx][2], f"ending witness node {e['id']}")

    # Font source coverage (story + UI literals) verified separately by check_kanon_font_media.py.
    result = {
        "pack": {"path": str(pack_path), "bytes": len(pack["b"]), "sha256": sha(pack["b"]),
                 "profile": "Kanon B192 single-pack: scene 192x108 q36, sprite q60 4:4:4 + 4-bit alpha, "
                            "title q45, OP 5fps 192x108 q38, audio 8k IMA ADPCM, dual 16/20px fonts outside pack"},
        "meta": {k: m[k] for k in ("node_count","frame_count","choice_count","edge_count","flag_count",
                                    "chapter_count","route_count","ending_count","gallery_tab_count",
                                    "gallery_group_count","gallery_item_count","memory_count","image_count",
                                    "audio_count","art_w","art_h")},
        "reconciled": {
            "nodes": 1349, "frames": 37547, "text_chars": frame_text_chars, "choices": 330, "edges": 1974,
            "sets": len(pack["sets"]), "flags": 79, "global_flags": 8, "chapters": 24, "routes": 8,
            "endings": 11, "gallery_groups": 152, "gallery_items": 306, "memory_story": 122,
            "memory_image_only": 30, "op_trigger_frames": op_total,
            "reachable_nodes": len(reached), "reachable_frames": reachable_frames,
            "reachable_choices": full["choicesReached"],
            "unreachable_nodes_in_pack": unreachable_pack,
            "preview_entry": "seen120_156474 (extras route only; 33 frames)",
        },
        "images": {
            "count": len(exp["recs"]), "blob_bytes": len(exp["blob"]),
            "blob_sha256": sha(exp["blob"]), "matches_pack_blob_prefix": True,
            "count_by_kind": {str(k): v for k, v in exp["count_by_kind"].items()},
            "bytes_by_kind": {str(k): v for k, v in exp["bytes_by_kind"].items()},
            "kinds": {"0": "scene", "1": "body(empty)", "2": "sprite(face)", "3": "title/logo", "4": "op"},
            "title_bg": "/common/ui/title-bg.jpg", "logo": "/common/logo.png",
        },
        "op": {
            "source_opening_frames": 799, "source_cue_count": len(exp["op_src_cues"]),
            "source_last_cue_ms": exp["op_src_cues"][-1][0], "opening_duration_ms": 153570,
            "fps": 5, "sample_ticks": len(exp["op_cues"]), "last_sample_ms": exp["op_cues"][-1][0],
            "unique_keyframes": len(exp["op_unique"]), "first_image": exp["op_first"],
            "cue_table_matches_recomputed": True, "image_bytes_match_source_q38": True,
        },
        "audio": {"sample_rate": 8000, "channels": 1, "format": "IMA ADPCM 2048-sample blocks (1028 B/block)",
                  "tracks": audio_info},
        "sections": {name: pack["sections"][name]["size"] for name in kp.SEC_NAMES},
        "status": "PASS",
    }
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_text(json.dumps(result, ensure_ascii=False, indent=1), encoding="utf-8")
    print(json.dumps({k: result[k] for k in ("status", "pack", "meta", "reconciled", "op", "audio")},
                     ensure_ascii=False, indent=1))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--pack", type=Path, default=ROOT / "main/air_data/air_pack.bin")
    ap.add_argument("--source", type=Path, default=Path("E:/Git-Workspace/Shinku-Chen/kanon-src/src/common"))
    ap.add_argument("--stage1", type=Path, default=Path("E:/Git-Workspace/Shinku-Chen/ai-passport-deliveries/kanon-stage1-20270102/analysis"))
    ap.add_argument("--out", type=Path, required=True)
    args = ap.parse_args()
    try:
        audit(args.pack, args.source, args.stage1, args.out)
    except Failure as e:
        print("AUDIT FAIL:", e, file=sys.stderr)
        sys.exit(1)


if __name__ == "__main__":
    main()
