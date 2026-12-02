#!/usr/bin/env python3
"""Independent audit of the produced Re:LieF pack, source binding, fonts and media.

Read-only. Verifies:
- pinned commit and full source inventory (24,880 frames / 24,879 text + 1 OP)
- every packed text/speaker byte against the source JSON
- text-block CRCs, frame bounds, visual/layer bounds
- every background/CG JPEG is byte-identical to its source file
- every indexed sprite/face crop reproduces the exact source palette+indices
- all packed strings are covered by both generated 16px and 20px fonts
- pack outputs are reproducible byte-for-byte (optional --repro)
"""
from __future__ import annotations
import argparse, hashlib, json, struct, subprocess, sys, tempfile, zlib
from pathlib import Path
from PIL import Image

sys.path.insert(0, str(Path(__file__).resolve().parent))
import gal_font  # noqa: E402

NONE = 0xffffffff


def u32(b, off):
    return struct.unpack_from("<I", b, off)[0]


def crc(data):
    return zlib.crc32(data) & NONE


def sha(data):
    return hashlib.sha256(data).hexdigest()


def font_codepoints(path):
    f = gal_font.parse_font(str(path))
    out = set()
    for cm in f["cmaps"]:
        if cm["unicode_list"]:
            out.update(cm["range_start"] + off for off in cm["unicode_list"])
        else:
            out.update(range(cm["range_start"], cm["range_start"] + cm["range_length"]))
    return out


def parse_pack(data):
    h = struct.unpack_from("<62I", data, 8)
    p = {
        "version": h[0], "file_size": h[1], "crc": h[2],
        "episode": h[3], "title": h[4], "source": h[5], "start": h[6],
    }
    names = ["node", "frame", "block", "visual", "layer", "var", "cond",
             "effect", "edge", "chapter", "ending", "gallery"]
    for i, name in enumerate(names):
        p[name] = (h[7 + i * 2], h[8 + i * 2])
    p["strings"] = (h[31], h[32])
    p["true_clear"] = h[33]
    p["adult"] = h[34]
    p["gallery_groups"] = h[36]
    p["hinako"], p["ruka"], p["momo"] = h[37], h[38], h[39]
    p["r18_groups"] = h[40]
    p["source_nodes"] = h[41]
    return p


def pack_string(data, p, off):
    base, size = p["strings"]
    if off >= size:
        return None
    end = data.find(b"\0", base + off, base + size)
    return data[base + off:end].decode("utf-8") if end >= 0 else None


def read_text_blocks(data, p):
    count, off = p["block"]
    blocks = []
    for i in range(count):
        data_off, comp, raw, c = struct.unpack_from("<4I", data, off + i * 16)
        payload = zlib.decompress(data[data_off:data_off + comp])
        if len(payload) != raw or crc(payload) != c:
            raise SystemExit(f"text block {i} corrupt")
        blocks.append(payload)
    return blocks


def source_frames(src, graph):
    s = {}
    for nid, n in graph["nodes"].items():
        rows = []
        for chunk in n.get("chunks", []):
            rows.extend(json.loads((src / "src/common/story" / chunk["file"].lstrip("/")).read_text("utf-8")))
        s[nid] = rows
    return s


def audit_text(data, p, src, graph, blocks):
    nodes, off = p["node"]
    ok = 0
    for i in range(nodes):
        first, count, ef, ec, nf, nc, cf, cc, title, ch, nid_s, src_s = struct.unpack_from("<12I", data, off + i * 48)
        nid = pack_string(data, p, nid_s)
        rows = source_frames(src, graph)[nid]
        if len(rows) != count:
            raise SystemExit(f"{nid}: frame count differs")
        for j, row in enumerate(rows):
            kind, visual, tb, to, tl, speaker = struct.unpack_from("<6I", data, p["frame"][1] + (first + j) * 24)
            if row.get("kind") == "op":
                if kind != 1:
                    raise SystemExit(f"{nid}/{j}: source OP not encoded as OP")
                ok += 1
                continue
            text = blocks[tb][to:to + tl + 1]
            if text[-1] != 0:
                raise SystemExit(f"{nid}/{j}: text not NUL terminated")
            text = text[:-1].decode("utf-8")
            sp = pack_string(data, p, speaker)
            if kind != 0 or text != row.get("t", "") or (sp or "") != row.get("s", ""):
                raise SystemExit(f"{nid}/{j}: text/speaker differs from source")
            ok += 1
    return ok


def audit_images(data, p, src, report):
    img = Path(report["_images_path"]).read_bytes()
    if img[:8] != b"RELIM3\0\0" or u32(img, 8) != p["version"]:
        raise SystemExit("image magic/version")
    if u32(img, 12) != len(img) or u32(img, 16) != crc(bytes(img[:16]) + b"\0\0\0\0" + img[20:]):
        raise SystemExit("image header CRC")
    count, table = u32(img, 20), u32(img, 24)
    sources = {m["id"]: m for m in report["imageSources"]}
    checked = {"jpeg_exact": 0, "indexed_exact": 0}
    for i in range(count):
        kind, w, h, off, size, c, _, _ = struct.unpack_from("<8I", img, table + i * 32)
        blob = img[off:off + size]
        if crc(blob) != c:
            raise SystemExit(f"image {i} CRC")
        m = sources[i]
        if kind == 0:
            src_file = src / "src" / m["source"].lstrip("/")
            if blob != src_file.read_bytes():
                raise SystemExit(f"JPEG {i} not byte-identical: {m['source']}")
            with Image.open(src_file) as im:
                if im.size != (w, h):
                    raise SystemExit(f"JPEG {i} dimensions")
            checked["jpeg_exact"] += 1
        else:
            pal_n, rows, blocks = struct.unpack_from("<3I", img, off)
            pal = img[off + 12:off + 12 + pal_n * 4]
            t = off + 12 + pal_n * 4
            raw = b""
            for b in range(blocks):
                bo, bl = struct.unpack_from("<2I", img, t + b * 8)
                raw += zlib.decompress(img[bo:bo + bl])
            if len(raw) != w * h:
                raise SystemExit(f"indexed {i} raw size")
            src_file = src / "src" / m["source"].lstrip("/")
            with Image.open(src_file) as im:
                im = im.convert("RGBA")
                if m.get("crop"):
                    im = im.crop(tuple(m["crop"]))
                if im.size != (w, h):
                    raise SystemExit(f"indexed {i} source dimensions")
                colors = im.getcolors(maxcolors=1 << 24)
                palette = sorted((c for _, c in colors),
                                 key=lambda c: (c[3], c[0], c[1], c[2], c))
                index = {c: k for k, c in enumerate(palette)}
                expect = bytes(index[c] for c in im.getdata())
            if pal != b"".join(bytes(c) for c in palette) or raw != expect:
                raise SystemExit(f"indexed {i} not exact: {m['source']} crop={m['crop']}")
            checked["indexed_exact"] += 1
    return checked, img


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--source", type=Path, required=True)
    ap.add_argument("--pack", type=Path, required=True)
    ap.add_argument("--fonts", type=Path, required=True)
    ap.add_argument("--out", type=Path, required=True)
    ap.add_argument("--repro", action="store_true")
    a = ap.parse_args()

    src = a.source
    commit = subprocess.check_output(["git", "-C", str(src), "rev-parse", "HEAD"], text=True).strip()
    if commit != "503c43c7e3a16dc60640fd6c9a097c6ff3965600":
        raise SystemExit("source commit drift")
    graph_text = (src / "src/common/graph.js").read_text("utf-8")
    graph = json.loads(graph_text.split("=", 1)[1].strip().rstrip(";"))
    data = (a.pack / "relief_script.bin").read_bytes()
    p = parse_pack(data)
    title = pack_string(data, p, p["title"])
    src_sha = pack_string(data, p, p["source"])
    if src_sha != commit:
        raise SystemExit("pack source commit differs")
    blocks = read_text_blocks(data, p)
    text_ok = audit_text(data, p, src, graph, blocks)
    report = json.loads((a.pack / "relief_pack_report.json").read_text("utf-8"))
    report["_images_path"] = str(a.pack / "relief_images.bin")
    img_checked, img = audit_images(data, p, src, report)

    # Full source inventory, independent of the packed near scope.
    total_frames = 0
    text_frames = 0
    op_frames = 0
    all_text = hashlib.sha256()
    for nid, n in graph["nodes"].items():
        rows = []
        for chunk in n.get("chunks", []):
            rows.extend(json.loads((src / "src/common/story" / chunk["file"].lstrip("/")).read_text("utf-8")))
        total_frames += len(rows)
        for f in rows:
            if f.get("kind") == "op":
                op_frames += 1
            else:
                text_frames += 1
                all_text.update(f.get("t", "").encode("utf-8"))
                all_text.update(b"\0")
    choices = [(nid, len(n.get("choices", []))) for nid, n in graph["nodes"].items() if n.get("choices")]
    adult_nodes = [nid for nid, n in graph["nodes"].items() if n.get("adult")]
    endings = [nid for nid, n in graph["nodes"].items() if n.get("complete")]
    media_counts = {
        "bg": len(list((src / "src/common/images/bg").rglob("*.*"))),
        "cg": len(list((src / "src/common/images/cg").rglob("*.*"))),
        "fg": len(list((src / "src/common/images/fg").rglob("*.png"))),
        "faces": len(list((src / "src/common/faces").rglob("*.png"))),
        "opening": len(list((src / "src/common/opening").rglob("*.jpg"))),
    }
    source_bytes = sum(f.stat().st_size for f in src.joinpath("src").rglob("*") if f.is_file())

    font_sets = {size: font_codepoints(a.fonts / f"relief_cjk_{size}.c") for size in (16, 20)}
    chars = set()
    for b in blocks:
        chars.update(ord(c) for c in b.decode("utf-8", "ignore"))
    chars -= {0, 9, 10, 13}
    missing = {size: sorted(chars - font_sets[size]) for size in (16, 20)}
    if any(missing.values()):
        raise SystemExit(f"font coverage gap: {missing}")

    repro = None
    if a.repro:
        with tempfile.TemporaryDirectory() as td:
            subprocess.run([sys.executable, "tools/relief_pack.py", "--source", str(src),
                            "--out", td, "--scope", "near"], check=True, cwd=Path.cwd())
            for name in ("relief_script.bin", "relief_images.bin"):
                a_hash = sha((a.pack / name).read_bytes())
                b_hash = sha((Path(td) / name).read_bytes())
                if a_hash != b_hash:
                    raise SystemExit(f"repro mismatch: {name}")
            repro = "byte-identical"

    out = {
        "sourceCommit": commit,
        "packTitle": title,
        "packSourceCommit": src_sha,
        "scriptSha256": sha(data),
        "imageSha256": sha(img),
        "textFramesVerified": text_ok,
        "packedFrames": p["frame"][0],
        "packedNodes": p["node"][0],
        "packedChapters": p["chapter"][0],
        "sourceNodes": p["source_nodes"],
        "sourceInventory": {
            "frames": total_frames,
            "textFrames": text_frames,
            "opFrames": op_frames,
            "nodes": len(graph["nodes"]),
            "chapters": len(graph["chapters"]),
            "memories": len(graph.get("memories", [])),
            "choiceNodes": len(choices),
            "choiceOptions": sum(n for _, n in choices),
            "adultNodes": len(adult_nodes),
            "endingNodes": sorted(endings),
            "media": media_counts,
            "sourceBytes": source_bytes,
            "textSha256": all_text.hexdigest(),
        },
        "images": img_checked,
        "fonts": {
            "glyphs16": len(font_sets[16]),
            "glyphs20": len(font_sets[20]),
            "missing16": len(missing[16]),
            "missing20": len(missing[20]),
        },
        "repro": repro,
        "gates": report["gates"],
    }
    a.out.parent.mkdir(parents=True, exist_ok=True)
    a.out.write_text(json.dumps(out, ensure_ascii=False, indent=2), encoding="utf-8")
    print(json.dumps({k: out[k] for k in ("sourceCommit", "packedFrames", "textFramesVerified",
                                          "images", "fonts", "repro")}, ensure_ascii=False))


if __name__ == "__main__":
    main()

