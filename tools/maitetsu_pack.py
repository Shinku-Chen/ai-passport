#!/usr/bin/env python3
"""Maitetsu 86 pack builder / capacity profiler for FoloToy AI Passport.

Upstream: xuanyide01/maitetsu86-rw5 @ 1a015a22ccf70fc94c1b6dece62bae93073deb0e.
The pack follows main/air sections and 12-bit chartab text, with three sprite
slots so three-actor Maitetsu scenes are preserved.
"""
from __future__ import annotations
import argparse, hashlib, io, json, math, re, struct, subprocess
from bisect import bisect_right
from collections import OrderedDict
from pathlib import Path
from PIL import Image, ImageDraw, ImageFont

ROOT = Path(__file__).resolve().parent.parent
SRC = ROOT / "build/upstream-maitetsu"
STAGE_W, STAGE_H = 320, 180
UP_W, UP_H = 432.0, 243.0
APP_PARTITION = 8_323_072
FIXED_APP_ESTIMATE = 1_130_000
MAGIC = b"MTPK01\0"
VERSION = 1
HEADER = struct.Struct("<8sIIHH")
SECTION = struct.Struct("<HHIII")
SEC = {"META":0,"CHARTAB":1,"TEXT":2,"NODE":3,"FRAME":4,"PICTURE":5,"EDGE":6,"COND":7,"CHOICE":8,"SET":9,"FLAG":10,"CHAPTER":11,"ROUTE":12,"ENDING":13,"GALLERY_GROUP":14,"GALLERY_ITEM":15,"SPEAKER":16,"DATE":17,"IMAGE":18,"BLOB":19,"AUDIO":20,"UI":21,"OP":22,"OPCUE":23}
SEC_COUNT = 24
ORDER = ["META","CHARTAB","TEXT","NODE","FRAME","PICTURE","EDGE","COND","CHOICE","SET","FLAG","CHAPTER","ROUTE","ENDING","GALLERY_GROUP","GALLERY_ITEM","SPEAKER","DATE","IMAGE","BLOB","AUDIO","UI","OP","OPCUE"]
NODE_FMT = struct.Struct("<IIHIHHHHHHHHHBB")
FRAME_FMT = struct.Struct("<HHHBBBB")
EDGE_FMT = struct.Struct("<HBBHH")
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
PROFILES = {
 "t240q40": dict(art_w=240, art_h=135, art_q=40, sprite_q=50, title_q=40, op_w=240, op_h=135, op_q=20, op_fps=2, audio_rate=8000),
 "t192q45": dict(art_w=192, art_h=108, art_q=45, sprite_q=55, title_q=45, op_w=192, op_h=108, op_q=20, op_fps=2, audio_rate=8000),
 "t192q45_op240": dict(art_w=192, art_h=108, art_q=45, sprite_q=55, title_q=45, op_w=240, op_h=135, op_q=20, op_fps=2, audio_rate=8000),
 "t192q33_op240": dict(art_w=192, art_h=108, art_q=33, sprite_q=48, title_q=35, op_w=240, op_h=135, op_q=20, op_fps=2, audio_rate=6000),
 "t240q30": dict(art_w=240, art_h=135, art_q=30, sprite_q=45, title_q=35, op_w=240, op_h=135, op_q=18, op_fps=2, audio_rate=6000),
 "t192q30": dict(art_w=192, art_h=108, art_q=30, sprite_q=45, title_q=35, op_w=192, op_h=108, op_q=18, op_fps=2, audio_rate=6000),
 "t192q35": dict(art_w=192, art_h=108, art_q=35, sprite_q=50, title_q=40, op_w=192, op_h=108, op_q=18, op_fps=2, audio_rate=6000),
 "t192q33": dict(art_w=192, art_h=108, art_q=33, sprite_q=48, title_q=35, op_w=192, op_h=108, op_q=16, op_fps=2, audio_rate=6000),
 "t192q25": dict(art_w=192, art_h=108, art_q=25, sprite_q=40, title_q=30, op_w=192, op_h=108, op_q=16, op_fps=2, audio_rate=6000),
 "t160q45": dict(art_w=160, art_h=90, art_q=45, sprite_q=55, title_q=45, op_w=160, op_h=90, op_q=20, op_fps=2, audio_rate=8000),
}
AUDIO_CACHE = {}
IMAGE_CACHE = {}

def fail(msg):
    raise SystemExit(msg)

def varint(n):
    out = bytearray()
    while True:
        b = n & 0x7F
        n >>= 7
        if n:
            out.append(b | 0x80)
        else:
            out.append(b)
            return bytes(out)

def rle_mask(mask):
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

def jpeg(im, quality):
    b = io.BytesIO()
    im.save(b, "JPEG", quality=quality, optimize=True, progressive=False, subsampling=2)
    return b.getvalue()

def fit_scene(path, w, h, q):
    with Image.open(path) as src:
        im = src.convert("RGB").resize((w, h), Image.LANCZOS)
    return jpeg(im, q), w, h

def fit_cover(path, w, h, q):
    with Image.open(path) as src:
        im = src.convert("RGB")
    sw, sh = im.size
    scale = max(w / sw, h / sh)
    im = im.resize((max(w, round(sw*scale)), max(h, round(sh*scale))), Image.LANCZOS)
    left = (im.width - w)//2
    top = (im.height - h)//2
    im = im.crop((left, top, left+w, top+h))
    return jpeg(im, q), w, h

def encode_sprite(path, tier_h, q):
    key = (str(path), tier_h, q)
    if key in IMAGE_CACHE:
        return IMAGE_CACHE[key]
    with Image.open(path) as src:
        im = src.convert("RGBA")
    scale = tier_h / UP_H
    w = max(1, round(im.width*scale))
    h = max(1, round(im.height*scale))
    im = im.resize((w, h), Image.LANCZOS)
    alpha = im.getchannel("A")
    binary = alpha.point(lambda a: 255 if a >= 96 else 0)
    rgb = Image.new("RGB", (w, h), (0, 0, 0))
    rgb.paste(im, mask=alpha)
    ext = binary.getextrema()
    data = (jpeg(rgb, q), b"" if ext[0] == 255 else rle_mask(binary), w, h)
    IMAGE_CACHE[key] = data
    return data

def encode_sprite_box(path, box_w, box_h, q):
    key = (str(path), box_w, box_h, q, "box")
    if key in IMAGE_CACHE:
        return IMAGE_CACHE[key]
    with Image.open(path) as src:
        im = src.convert("RGBA")
    scale = min(box_w / max(1, im.width), box_h / max(1, im.height))
    w = max(1, round(im.width * scale))
    h = max(1, round(im.height * scale))
    im = im.resize((w, h), Image.LANCZOS)
    alpha = im.getchannel("A")
    binary = alpha.point(lambda a: 255 if a >= 96 else 0)
    rgb = Image.new("RGB", im.size, (0, 0, 0))
    rgb.paste(im, mask=alpha)
    ext = binary.getextrema()
    data = (jpeg(rgb, q), b"" if ext[0] == 255 else rle_mask(binary), im.width, im.height)
    IMAGE_CACHE[key] = data
    return data

def encode_sprite_height(path, target_h, q):
    key = (str(path), target_h, q, "height")
    if key in IMAGE_CACHE:
        return IMAGE_CACHE[key]
    with Image.open(path) as src:
        im = src.convert("RGBA")
    scale = target_h / max(1, im.height)
    w = max(1, round(im.width * scale))
    im = im.resize((w, max(1, target_h)), Image.LANCZOS)
    alpha = im.getchannel("A")
    binary = alpha.point(lambda a: 255 if a >= 96 else 0)
    rgb = Image.new("RGB", im.size, (0, 0, 0))
    rgb.paste(im, mask=alpha)
    ext = binary.getextrema()
    data = (jpeg(rgb, q), b"" if ext[0] == 255 else rle_mask(binary), im.width, im.height)
    IMAGE_CACHE[key] = data
    return data

def encode_sprite_to(path, w, h, q):
    key = (str(path), w, h, q, "dest")
    if key in IMAGE_CACHE:
        return IMAGE_CACHE[key]
    with Image.open(path) as src:
        im = src.convert("RGBA")
    im = im.resize((max(1, w), max(1, h)), Image.LANCZOS)
    alpha = im.getchannel("A")
    binary = alpha.point(lambda a: 255 if a >= 96 else 0)
    rgb = Image.new("RGB", im.size, (0, 0, 0))
    rgb.paste(im, mask=alpha)
    ext = binary.getextrema()
    data = (jpeg(rgb, q), b"" if ext[0] == 255 else rle_mask(binary), im.width, im.height)
    IMAGE_CACHE[key] = data
    return data

def load_part(part):
    common = SRC / "parts" / part / "src" / "common"
    graph = json.loads((common/"graph.json").read_text(encoding="utf-8"))
    imagemap = json.loads((common/"image-map.json").read_text(encoding="utf-8"))
    gallery = json.loads((common/"gallery.txt").read_text(encoding="utf-8"))
    titles = json.loads((common/"title-stages.json").read_text(encoding="utf-8"))
    chapters = []
    for ch in graph["chapters"]:
        rows = []
        for chunk in ch["chunks"]:
            rows.extend(json.loads((common/"story"/chunk["file"]).read_text(encoding="utf-8")))
        chapters.append({"meta": ch, "rows": rows})
    return dict(common=common, graph=graph, imagemap=imagemap, gallery=gallery, titles=titles, chapters=chapters)

def opening_selection(common, fps):
    text = (common/"opening.js").read_text(encoding="utf-8")
    duration = int(re.search(r"OPENING_DURATION\s*=\s*(\d+)", text).group(1))
    m = re.search(r"OPENING_CUES\s*=\s*(\[.*?\]);", text, re.S)
    if not m:
        fail("opening cues missing")
    cues = json.loads(m.group(1))
    times = [c[0] for c in cues]
    n = math.ceil(duration*fps/1000.0)
    selected = []
    last = -1
    for i in range(n):
        t = round(i*1000.0/fps)
        if t > duration-1:
            break
        ci = bisect_right(times, t)-1
        if ci < 0:
            ci = 0
        k = cues[ci][1]
        if k != last:
            selected.append((k, max(0, int(cues[ci][0]))))
            last = k
    return duration, selected, len(cues)

def opening_path(k):
    return f"/common/opening/{k//48:02d}/{k%48:02d}.jpg"

def adpcm_encode(samples):
    step_table = [7,8,9,10,11,12,13,14,16,17,19,21,23,25,28,31,34,37,41,45,50,55,60,66,73,80,88,97,107,118,130,143,157,173,190,209,230,253,279,307,337,371,408,449,494,544,598,658,724,796,876,963,1060,1166,1282,1411,1552,1707,1878,2066,2272,2499,2749,3024,3327,3660,4026,4428,4871,5358,5894,6484,7132,7845,8630,9493,10442,11487,12635,13899,15289,16818,18500,20350,22385,24623,27086,29794,32767]
    index_table = [-1,-1,-1,-1,2,4,6,8,-1,-1,-1,-1,2,4,6,8]
    block = 2048
    out = bytearray()
    for start in range(0, len(samples), block):
        chunk = samples[start:start+block]
        if not chunk:
            break
        if len(chunk) < block:
            chunk = chunk + (chunk[-1],)*(block-len(chunk))
        predictor = chunk[0]
        index = 0
        out += struct.pack("<hBB", predictor, index, 0)
        nibbles = bytearray()
        for sample in chunk:
            step = step_table[index]
            diff = sample-predictor
            sign = 0
            if diff < 0:
                sign = 8
                diff = -diff
            delta = min(7, diff*4//step) if step else 0
            predictor += (step*(2*delta+1)//8)*(-1 if sign else 1)
            predictor = max(-32768, min(32767, predictor))
            index = max(0, min(88, index+index_table[delta]))
            nibbles.append((sign|delta)&0x0F)
        for i in range(0, len(nibbles)-1, 2):
            out.append((nibbles[i]<<4)|nibbles[i+1])
        if len(nibbles)&1:
            out.append(nibbles[-1]<<4)
    return bytes(out)

def audio_bytes(common, rate):
    key = (str(common), rate)
    if key in AUDIO_CACHE:
        return AUDIO_CACHE[key]
    try:
        import imageio_ffmpeg
        ffmpeg = imageio_ffmpeg.get_ffmpeg_exe()
    except Exception as exc:
        fail(f"audio requested but ffmpeg is unavailable: {exc}")
    result = {}
    for kind, name in ((0,"omoide.opus"), (1,"opening.opus")):
        wav = subprocess.run([ffmpeg,"-v","error","-i",str(common/"audio"/name),"-f","s16le","-ac","1","-ar",str(rate),"-"], capture_output=True, check=True).stdout
        samples = struct.unpack("<"+"h"*(len(wav)//2), wav)
        data = adpcm_encode(samples)
        result[kind] = dict(name=name, samples=len(samples), source_bytes=(common/"audio"/name).stat().st_size, seconds=round(len(samples)/rate,3), adpcm=data)
    AUDIO_CACHE[key] = result
    return result

def collect(data):
    scenes = set()
    sprites = set()
    pictures = OrderedDict()
    speakers = []
    speaker_ids = {}
    rows = []
    for ch in data["chapters"]:
        for row in ch["rows"]:
            rows.append(row)
            pid, speaker, text, scene, actors = row
            if scene:
                scenes.add(scene)
            for a in actors:
                sprites.add(a[0])
            key = (scene, tuple(tuple(a) for a in actors))
            pictures.setdefault(key, len(pictures))
            if speaker and speaker not in speaker_ids:
                speaker_ids[speaker] = len(speakers)+1
                speakers.append(speaker)
    return dict(rows=rows, scenes=scenes, sprites=sprites, pictures=pictures, speakers=speakers, speaker_ids=speaker_ids)

def build_pack(part, profile_name, out_dir, chapter_from=None, chapter_to=None, label=None, sprite_h=None, art_q=None, sprite_q=None, sprite_mode="uniform", bg_w=None, bg_h=None, bg_q=None, cg_w=None, cg_h=None, cg_q=None, op_fps=None, audio_rate=None):
    profile = dict(PROFILES[profile_name])
    profile["sprite_h"] = sprite_h if sprite_h else profile.get("sprite_h", profile["art_h"])
    if art_q is not None:
        profile["art_q"] = art_q
    if sprite_q is not None:
        profile["sprite_q"] = sprite_q
    profile["sprite_mode"] = sprite_mode
    if bg_w: profile["bg_w"] = bg_w
    if bg_h: profile["bg_h"] = bg_h
    if bg_q is not None: profile["bg_q"] = bg_q
    if cg_w: profile["cg_w"] = cg_w
    if cg_h: profile["cg_h"] = cg_h
    if cg_q is not None: profile["cg_q"] = cg_q
    if op_fps is not None: profile["op_fps"] = op_fps
    if audio_rate is not None: profile["audio_rate"] = audio_rate
    for cat in ("bg", "cg"):
        profile.setdefault(f"{cat}_w", profile["art_w"])
        profile.setdefault(f"{cat}_h", profile["art_h"])
        profile.setdefault(f"{cat}_q", profile["art_q"])
    data = load_part(part)
    common, graph, imagemap = data["common"], data["graph"], data["imagemap"]
    info = collect(data)
    chapters, gallery = data["chapters"], data["gallery"]
    story_keys = {row[3] for ch in chapters for row in ch["rows"] if row[3]}
    if chapter_from or chapter_to:
        lo = chapter_from or 0
        hi = chapter_to or 999
        chapters = [ch for ch in chapters if lo <= int(ch["meta"]["id"]) <= hi]
        used = {row[3] for ch in chapters for row in ch["rows"] if row[3]}
        gallery = [dict(g, items=[k for k in g["items"] if k in used or k not in story_keys]) for g in gallery]
        gallery = [g for g in gallery if g["items"]]
        data = dict(data, chapters=chapters)
        info = collect(data)
    sprite_targets = {}
    for (scene, actors), _ in info["pictures"].items():
        for a in actors:
            key = a[0]
            dw = max(1, round(int(a[3]) * STAGE_W / UP_W))
            dh = max(1, round(int(a[4]) * STAGE_H / UP_H))
            tw, th = sprite_targets.get(key, (1, 1))
            sprite_targets[key] = (max(tw, dw), max(th, dh))
    title_paths = []
    if part == "part2-after":
        title_paths.append(("common", SRC/"parts/part1-route/src/common/title/s0_poster.jpg"))
    for st in data["titles"]["stages"]:
        p = st.get("poster")
        if p:
            title_paths.append((p, common / p.lstrip("/").removeprefix("common/")))
    if not title_paths:
        fail("no title poster")
    while len(title_paths) < 5:
        title_paths.append(title_paths[-1])
    title_paths = title_paths[:5]
    op_duration, op_selection, op_source_frames = opening_selection(common, profile["op_fps"])
    op_paths = [opening_path(k) for k, _ in op_selection]

    records = []
    key_index = {}
    file_index = {}
    gallery_keys = {k for g in gallery for k in g["items"]}
    def add_record(file_rel, path, kind, w, h, q, cue=None, category=None):
        fk = (file_rel, kind, w, h, q, category)
        if fk in file_index:
            idx = file_index[fk]
            if category == "cg":
                records[idx]["category"] = "cg"
            return idx
        idx = len(records)
        file_index[fk] = idx
        records.append(dict(file=file_rel, path=path, kind=kind, w=w, h=h, q=q, cue=cue, category=category))
        return idx
    all_keys = sorted(info["scenes"] | info["sprites"] | {x for g in gallery for x in g["items"]})
    for key in all_keys:
        entry = imagemap.get(key)
        if not entry:
            fail(f"missing image-map entry {key}")
        path = common/"images"/entry["file"]
        if not path.exists():
            fail(f"missing image {path}")
        if key in info["sprites"]:
            idx = add_record(entry["file"], path, 1, 0, 0, profile["sprite_q"])
            records[idx]["target_w"], records[idx]["target_h"] = sprite_targets.get(key, (1, 1))
        else:
            category = "cg" if key in gallery_keys else "bg"
            idx = add_record(entry["file"], path, 0, profile[f"{category}_w"], profile[f"{category}_h"], profile[f"{category}_q"], category=category)
        key_index[key] = idx
    for i, (key, path) in enumerate(title_paths):
        key_index[f"@title{i}"] = add_record("title:"+key, path, 2, STAGE_W, STAGE_H, profile["title_q"])
    op_first = len(records)
    for (k, cue), p in zip(op_selection, op_paths):
        key_index[f"@op:{k}"] = add_record("op:"+p, common / p.lstrip("/").removeprefix("common/"), 4, profile["op_w"], profile["op_h"], profile["op_q"], cue)

    blob = bytearray()
    images = []
    for rec in records:
        if rec["kind"] == 1:
            if profile.get("sprite_mode") == "dest":
                jpg, mask, w, h = encode_sprite_to(rec["path"], rec.get("target_w", 1), rec.get("target_h", 1), rec["q"])
            elif profile.get("sprite_mode") == "height":
                jpg, mask, w, h = encode_sprite_height(rec["path"], profile["sprite_h"], rec["q"])
            elif profile.get("sprite_mode") == "destcap":
                jpg, mask, w, h = encode_sprite_box(rec["path"], rec.get("target_w", 1), min(rec.get("target_h", 1), profile["sprite_h"]), rec["q"])
            else:
                jpg, mask, w, h = encode_sprite(rec["path"], profile["sprite_h"], rec["q"])
        elif rec["kind"] == 4:
            jpg, w, h = fit_cover(rec["path"], rec["w"], rec["h"], rec["q"])
            mask = b""
        else:
            jpg, w, h = fit_scene(rec["path"], rec["w"], rec["h"], rec["q"])
            mask = b""
        off = len(blob)
        blob.extend(jpg)
        moff = len(blob)
        blob.extend(mask)
        images.append(dict(off=off, len=len(jpg), mask_off=moff if mask else 0, mask_len=len(mask), w=w, h=h, kind=rec["kind"], key=rec["file"]))
    while len(blob)%4:
        blob.append(0)

    pictures = []
    for (scene, actors), _ in info["pictures"].items():
        bg = key_index[scene]+1 if scene else 0
        sp = []
        for a in actors:
            sp.append((key_index[a[0]],
                       round(int(a[1])*STAGE_W/UP_W), round(int(a[2])*STAGE_H/UP_H),
                       max(1, round(int(a[3])*STAGE_W/UP_W)), max(1, round(int(a[4])*STAGE_H/UP_H)), 255))
        pictures.append((bg, len(sp), sp))

    class Pool:
        def __init__(self):
            self.chars = set()
            self.strings = []
            self.ids = {}
        def intern(self, s):
            s = s or ""
            if s not in self.ids:
                self.ids[s] = len(self.strings)
                self.strings.append(s)
                self.chars.update(s)
            return self.ids[s]
        def add(self, s):
            self.chars.update(s or "")
    pool = Pool()
    node_ids = []
    node_frames = []
    for ch in chapters:
        cid = int(ch["meta"]["id"])
        node_ids.append(f"ch{cid:02d}")
        frames = []
        for row in ch["rows"]:
            pid, speaker, text, scene, actors = row
            pool.add(text)
            if speaker:
                pool.intern(speaker)
            frames.append(dict(text=text, speaker=speaker, picture=info["pictures"][(scene, tuple(tuple(a) for a in actors))]))
        node_frames.append(frames)
    node_id_off = [pool.intern(n) for n in node_ids]
    flag_names = ["route_clear", "after02", "after14", "after_clear"]
    flag_bits = [1, 2, 4, 8]
    var_id = {name: i for i, name in enumerate(flag_names)}
    chapter_records = []
    for idx, ch in enumerate(chapters):
        cid = int(ch["meta"]["id"])
        chapter_label = f"{cid}. {ch['meta']['title']}"
        chapter_records.append(dict(title=chapter_label, node=idx, cid=cid))
        pool.intern(chapter_label)
    set_records = []
    complete_map = {}
    def add_complete(chid, name):
        complete_map.setdefault(chid, []).append(len(set_records))
        set_records.append((var_id[name], 1, 0, 0))
    if part == "part1-route":
        add_complete(15, "route_clear")
    else:
        add_complete(16, "route_clear")
        add_complete(17, "after02")
        add_complete(29, "after14")
        add_complete(32, "after_clear")
    route_title = "八六线"
    pool.intern(route_title)
    end_title = graph.get("endTitle") or "完"
    end_body = graph.get("endSub") or ""
    pool.intern(end_title)
    pool.intern(end_body)
    for g in gallery:
        pool.intern(g["label"])
        for i in range(len(g["items"])):
            pool.intern(f"差分 {i+1}")
    for s in ["新的故事","继续阅读","章节选择","鉴赏室","设置","返回标题","上一页","下一页","保存","读取","自动","快进","履历","标题","结束","画廊","OP 鉴赏"]:
        pool.intern(s)
    flag_names = ["route_clear", "after02", "after14", "after_clear"]
    flag_bits = [1, 2, 4, 8]
    var_id = {name: i for i, name in enumerate(flag_names)}
    for name in flag_names:
        pool.intern(name)
    chartab = sorted(pool.chars)
    if len(chartab) > 4095:
        fail(f"chartab too large: {len(chartab)}")
    code_of = {ch: i+1 for i, ch in enumerate(chartab)}
    codes = []
    def add_string(s):
        off = len(codes)
        codes.extend(code_of[c] for c in s)
        codes.append(0)
        return off
    string_offsets = [add_string(s) for s in pool.strings]
    node_text_base = []
    frame_records = []
    for frames in node_frames:
        base = len(codes)
        node_text_base.append(base)
        for fr in frames:
            text_off = len(codes)-base
            codes.extend(code_of[c] for c in fr["text"])
            codes.append(0)
            frame_records.append((text_off, len(fr["text"]), fr["picture"], info["speaker_ids"].get(fr["speaker"],0), 0, 0, 0))

    sec = {k: bytearray() for k in SEC}
    sec["META"] = bytearray(META_FMT.size)
    sec["CHARTAB"] = bytearray(struct.pack("<"+"H"*len(chartab), *[ord(c) for c in chartab]))
    packed = bytearray((len(codes)*3+1)//2)
    for i, c in enumerate(codes):
        if i & 1:
            base = (i-1)*3//2
            packed[base+1] |= (c>>8)&0x0F
            packed[base+2] = c&0xFF
        else:
            base = i*3//2
            packed[base] = (c>>4)&0xFF
            packed[base+1] = (c&0x0F)<<4
    sec["TEXT"] = packed
    node_meta = []
    for idx, frames in enumerate(node_frames):
        cid = chapter_records[idx]["cid"]
        cm = complete_map.get(cid, [])
        node_meta.append(dict(id_off=string_offsets[node_id_off[idx]], frame_first=sum(len(x) for x in node_frames[:idx]), frame_count=len(frames), edge_first=idx, edge_count=1, chapter=idx, route=0, ending=0 if idx==len(node_frames)-1 else 0xFF, complete_first=cm[0] if cm else 0, complete_count=len(cm)))

    for idx, rec in enumerate(node_meta):
        sec["NODE"] += NODE_FMT.pack(rec["id_off"], rec["frame_first"], rec["frame_count"], node_text_base[idx], rec["edge_first"], rec["edge_count"], 0, 0, 0, 0, rec["complete_first"], rec["complete_count"], rec["chapter"], rec["route"], rec["ending"])
    for rec in frame_records:
        sec["FRAME"] += FRAME_FMT.pack(*rec)
    for bg, count, sp in pictures:
        body = struct.pack("<HBB", bg, count, 0)
        for i in range(3):
            if i < len(sp):
                body += struct.pack("<HhhHHBB", sp[i][0], sp[i][1], sp[i][2], sp[i][3], sp[i][4], sp[i][5], 0)
            else:
                body += b"\0"*12
        sec["PICTURE"] += body
    for idx in range(len(node_meta)):
        target = idx+1 if idx+1 < len(node_meta) else 0xFFFF
        sec["EDGE"] += EDGE_FMT.pack(target, 0, 0, 0, 0)
    sec["SET"] = bytearray()
    for rec in set_records:
        sec["SET"] += SET_FMT.pack(*rec)
    sec["FLAG"] = bytearray()
    for i, name in enumerate(flag_names):
        sec["FLAG"] += FLAG_FMT.pack(string_offsets[pool.ids[name]], 0, flag_bits[i], 0)
    for cidx, ch in enumerate(chapter_records):
        sec["CHAPTER"] += CHAPTER_FMT.pack(string_offsets[pool.ids[ch["title"]]], ch["node"], 0, 0)
    sec["ROUTE"] += ROUTE_FMT.pack(string_offsets[pool.ids[route_title]], 0, 0, 0)
    sec["ENDING"] += ENDING_FMT.pack(string_offsets[pool.ids[end_title]], string_offsets[pool.ids[end_body]], len(node_meta)-1, 0, 0)
    first = 0
    for g in gallery:
        sec["GALLERY_GROUP"] += GALLERY_GROUP_FMT.pack(string_offsets[pool.ids[g["label"]]], first, len(g["items"]), 0)
        for i, key in enumerate(g["items"]):
            sec["GALLERY_ITEM"] += GALLERY_ITEM_FMT.pack(key_index[key], string_offsets[pool.ids[f"差分 {i+1}"]])
        first += len(g["items"])
    for s in info["speakers"]:
        sec["SPEAKER"] += struct.pack("<I", string_offsets[pool.ids[s]])
    for im in images:
        sec["IMAGE"] += IMAGE_FMT.pack(im["off"], im["len"], im["mask_off"], im["mask_len"], im["w"], im["h"], im["kind"], 0, 0)
    sec["BLOB"] = blob
    audio = audio_bytes(common, profile["audio_rate"])
    for kind in (0,1):
        a = audio[kind]
        off = len(sec["BLOB"])
        sec["BLOB"] += a["adpcm"]
        sec["AUDIO"] += AUDIO_FMT.pack(off, len(a["adpcm"]), profile["audio_rate"], 1, kind)
    title_idx = [key_index[f"@title{i}"] for i in range(5)]
    op_idx = op_first if op_selection else title_idx[0]
    sec["UI"] = bytearray(struct.pack("<HHHHHHHH", *title_idx, op_idx, 0, 0))
    sec["OP"] = bytearray(OP_FMT.pack(op_first if op_selection else 0, len(op_selection), max(1, round(profile["op_fps"])), op_duration))
    sec["OPCUE"] = bytearray(b"".join(struct.pack("<I", cue) for _, cue in op_selection))

    counts = {"META":1,"CHARTAB":len(chartab),"TEXT":len(codes),"NODE":len(node_ids),"FRAME":len(frame_records),"PICTURE":len(pictures),"EDGE":len(node_meta),"COND":0,"CHOICE":0,"SET":len(set_records),"FLAG":len(flag_names),"CHAPTER":len(chapter_records),"ROUTE":1,"ENDING":1,"GALLERY_GROUP":len(gallery),"GALLERY_ITEM":sum(len(g["items"]) for g in gallery),"SPEAKER":len(info["speakers"]),"DATE":0,"IMAGE":len(images),"BLOB":0,"AUDIO":2,"UI":1,"OP":1,"OPCUE":len(op_selection)}
    offset = HEADER.size + SECTION.size*SEC_COUNT
    payloads = []
    for name in ORDER:
        payload = bytes(sec[name])
        offset = (offset+3)&~3
        payloads.append((SEC[name], offset, counts[name], len(payload), payload))
        offset += len(payload)
    total = offset
    out = bytearray(total)
    HEADER.pack_into(out, 0, MAGIC, VERSION, total, SEC_COUNT, 0)
    for i, (typ, off, count, size, payload) in enumerate(payloads):
        SECTION.pack_into(out, HEADER.size+i*SECTION.size, typ, 0, off, count, size)
        out[off:off+size] = payload
    meta = META_FMT.pack(len(node_ids), len(frame_records), len(pictures), len(node_meta), 0, 0, len(set_records), len(flag_names), len(chapter_records), 1, 1, len(gallery), counts["GALLERY_ITEM"], len(images), len(codes), len(chartab), 2, 0)
    out[payloads[0][1]:payloads[0][1]+len(meta)] = meta
    SECTION.pack_into(out, HEADER.size, SEC["META"], 0, payloads[0][1], 1, len(meta))
    out_dir = Path(out_dir); out_dir.mkdir(parents=True, exist_ok=True)
    out_path = out_dir/f"maitetsu_{label or part}.bin"
    out_path.write_bytes(out)
    cat = {"scene":[0,0],"sprite":[0,0],"title":[0,0],"op":[0,0]}
    for rec, im in zip(records, images):
        name = "sprite" if rec["kind"]==1 else "op" if rec["kind"]==4 else "title" if rec["kind"]==2 else "scene"
        cat[name][0] += 1
        cat[name][1] += im["len"]+im["mask_len"]
    manifest = dict(source="https://github.com/xuanyide01/maitetsu86-rw5", source_commit="1a015a22ccf70fc94c1b6dece62bae93073deb0e", image_map=[dict(key=rec["file"], path=str(rec["path"]), kind=rec["kind"], w=im["w"], h=im["h"], bytes=im["len"]+im["mask_len"]) for rec, im in zip(records, images)], part=label or part, profile=profile_name, chapter_from=chapter_from, chapter_to=chapter_to, profile_values=profile, pack=str(out_path), pack_bytes=len(out), pack_sha256=hashlib.sha256(out).hexdigest(), app_partition=APP_PARTITION, fixed_app_estimate=FIXED_APP_ESTIMATE, estimated_app_bytes=FIXED_APP_ESTIMATE+len(out), estimated_margin=APP_PARTITION-FIXED_APP_ESTIMATE-len(out), chapters=len(chapter_records), paragraphs=len(frame_records), nodes=len(node_ids), pictures=len(pictures), images=len(images), speakers=len(info["speakers"]), chartab=len(chartab), text_codes=len(codes), gallery_groups=len(gallery), gallery_items=counts["GALLERY_ITEM"], op=dict(duration_ms=op_duration, source_frames=op_source_frames, selected_frames=len(op_selection), fps=profile["op_fps"], width=profile["op_w"], height=profile["op_h"], quality=profile["op_q"], bytes=cat["op"][1]), audio={str(k):dict(name=v["name"], source_bytes=v["source_bytes"], seconds=v["seconds"], adpcm_bytes=len(v["adpcm"]), rate=profile["audio_rate"]) for k, v in audio.items()}, image_category=cat, sections={name:len(sec[name]) for name in ORDER})
    (out_dir/f"maitetsu_{label or part}.json").write_text(json.dumps(manifest, indent=2, ensure_ascii=False), encoding="utf-8")
    return manifest, data, info

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--part", choices=["part1-route","part2-after","both"], default="both")
    ap.add_argument("--profile", action="append", choices=sorted(PROFILES), default=None)
    ap.add_argument("--out-dir", default=str(ROOT/"build"/"maitetsu-packs"))
    ap.add_argument("--chapter-from", type=int)
    ap.add_argument("--chapter-to", type=int)
    ap.add_argument("--label")
    ap.add_argument("--sprite-h", type=int)
    ap.add_argument("--art-q", type=int)
    ap.add_argument("--sprite-q", type=int)
    ap.add_argument("--sprite-mode", choices=["uniform","dest","height","destcap"], default="uniform")
    ap.add_argument("--bg-w", type=int)
    ap.add_argument("--bg-h", type=int)
    ap.add_argument("--bg-q", type=int)
    ap.add_argument("--cg-w", type=int)
    ap.add_argument("--cg-h", type=int)
    ap.add_argument("--cg-q", type=int)
    ap.add_argument("--op-fps", type=float)
    ap.add_argument("--audio-rate", type=int)
    args = ap.parse_args()
    profiles = args.profile or ["t240q40"]
    parts = ["part1-route","part2-after"] if args.part=="both" else [args.part]
    results = []
    for part in parts:
        for profile in profiles:
            print(f"[{part}] building {profile}", flush=True)
            manifest, data, info = build_pack(part, profile, Path(args.out_dir)/profile, args.chapter_from, args.chapter_to, args.label, args.sprite_h, args.art_q, args.sprite_q, args.sprite_mode, args.bg_w, args.bg_h, args.bg_q, args.cg_w, args.cg_h, args.cg_q, args.op_fps, args.audio_rate)
            print(json.dumps(manifest, indent=2, ensure_ascii=False))
            results.append(manifest)
    summary = Path(args.out_dir)/"summary.json"
    summary.write_text(json.dumps(results, indent=2, ensure_ascii=False), encoding="utf-8")

if __name__ == "__main__":
    main()
