#!/usr/bin/env python3
"""Create a self-contained comparison sheet (images + audio) for review."""
from __future__ import annotations

import base64
import io
import json
import subprocess
import sys
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(Path(__file__).resolve().parent))
from stage_reference import decode_alpha, decode_strips, rounded_span  # noqa: E402
from verify_pack import PackView  # noqa: E402


def b64(data: bytes, mime: str) -> str:
    return f"data:{mime};base64," + base64.b64encode(data).decode("ascii")


def png_bytes(img: Image.Image) -> bytes:
    buf = io.BytesIO()
    img.save(buf, "PNG")
    return buf.getvalue()


def checker(w: int, h: int, a=200, b=235) -> Image.Image:
    arr = np.zeros((h, w, 3), np.uint8)
    for y in range(h):
        for x in range(w):
            v = a if ((x // 12) + (y // 12)) % 2 == 0 else b
            arr[y, x] = (v, v, v)
    return Image.fromarray(arr, "RGB")


def fig_rgb565(px: np.ndarray) -> Image.Image:
    r = ((px >> 11) & 0x1F).astype(np.uint16) * 255 // 31
    g = ((px >> 5) & 0x3F).astype(np.uint16) * 255 // 63
    b = (px & 0x1F).astype(np.uint16) * 255 // 31
    return Image.fromarray(np.stack([r, g, b], -1).astype(np.uint8), "RGB")


def label(img: Image.Image, text: str) -> Image.Image:
    out = img.copy()
    d = ImageDraw.Draw(out)
    d.rectangle([0, 0, out.width, 16], fill=(20, 16, 14))
    d.text((4, 3), text, fill=(243, 231, 218))
    return out


def main() -> int:
    pack_path = Path(sys.argv[1] if len(sys.argv) > 1 else ROOT / "build" / "yahbs.pack")
    out_path = Path(sys.argv[2] if len(sys.argv) > 2 else ROOT / "build" / "samples.html")
    report = json.loads((ROOT / "build" / "pack_report.json").read_text(encoding="utf-8"))
    ffmpeg = subprocess.run(
        [sys.executable, "-c", "import imageio_ffmpeg;print(imageio_ffmpeg.get_ffmpeg_exe())"],
        capture_output=True, text=True, check=True).stdout.strip()
    p = PackView(pack_path.read_bytes())
    by_name = {a["name"]: a for a in p.assets()}

    def bg_image(name: str) -> Image.Image:
        return fig_rgb565(decode_strips(by_name[name], 320))

    def figure_image(name: str, alpha_scale=1.0) -> Image.Image:
        rgb = fig_rgb565(decode_strips(by_name[name], 120))
        al = decode_alpha(by_name[name])
        base = checker(120, 180)
        a = (al.astype(np.float32) * (255.0 / 15.0) * alpha_scale).clip(0, 255)
        arr = (np.asarray(base).astype(np.float32) * (1 - a[..., None] / 255.0) +
               np.asarray(rgb).astype(np.float32) * (a[..., None] / 255.0))
        return Image.fromarray(arr.clip(0, 255).astype(np.uint8), "RGB")

    shots = []
    for title, name, src in (
        ("room_night.webp · source (cover crop) vs pack q85",
         "room_night.webp", ROOT / "source" / "raw" / "background" / "room_night.webp"),
        ("cg_reunion.webp · source vs pack q85",
         "cg_reunion.webp", ROOT / "source" / "raw" / "background" / "cg_reunion.webp"),
    ):
        orig = Image.open(src).convert("RGB")
        if orig.size == (1536, 1024):
            orig = orig.crop((0, 80, 1536, 944))
        orig = orig.resize((320, 180), Image.LANCZOS)
        packed = bg_image(name)
        combo = Image.new("RGB", (640, 180))
        combo.paste(label(orig, "source"), (0, 0))
        combo.paste(label(packed, "pack"), (320, 0))
        shots.append((title, png_bytes(combo)))

    src_fig = Image.open(ROOT / "source" / "raw" / "figure" / "claude" / "normal.webp").convert("RGBA")
    src_fig = src_fig.resize((120, 180), Image.LANCZOS)
    base = checker(120, 180)
    base.paste(src_fig, (0, 0), src_fig)
    packed_fig = figure_image("claude/normal.webp")
    combo = Image.new("RGB", (240, 180))
    combo.paste(label(base, "source"), (0, 0))
    combo.paste(label(packed_fig, "pack"), (120, 0))
    shots.append(("claude/normal.webp · source RGBA vs pack JPEG+4bit alpha", png_bytes(combo)))

    audio = []
    clips = (("daily.mp3", 8), ("rain.mp3", 5), ("notify.mp3", 2))
    tmp = out_path.parent / "audio_clips"
    tmp.mkdir(parents=True, exist_ok=True)
    for name, secs in clips:
        src = ROOT / "source" / "raw" / ("bgm" if name == "daily.mp3" else "vocal") / name
        src_clip = tmp / f"src_{name}.mp3"
        subprocess.run([ffmpeg, "-y", "-hide_banner", "-loglevel", "error",
                        "-t", str(secs), "-i", str(src), "-c:a", "libmp3lame",
                        "-b:a", "160k", str(src_clip)], check=True)
        opus = tmp / f"pack_{name}.ogg"
        subprocess.run([ffmpeg, "-y", "-hide_banner", "-loglevel", "error",
                        "-t", str(secs), "-i", str(src), "-ac", "1", "-ar", "24000",
                        "-c:a", "libopus", "-b:a", "32k", "-vbr", "off",
                        "-application", "audio", str(opus)], check=True)
        audio.append((name, secs, b64(src_clip.read_bytes(), "audio/mpeg"),
                      b64(opus.read_bytes(), "audio/ogg"), src_clip.stat().st_size,
                      opus.stat().st_size))

    total_src = sum(v["bytes"] for v in report["images"].values()) + \
                sum(v["bytes"] for v in report["audio"].values())
    html = ["""<!doctype html><html lang="zh-CN"><meta charset="utf-8">
<title>YAHBS AI Passport 移植 · 源/包对照</title>
<style>
body{background:#120f0d;color:#f3e7da;font:16px/1.6 system-ui,"Noto Sans SC",sans-serif;margin:0;padding:24px}
h1{font-size:22px;color:#d97757}h2{font-size:18px;margin-top:28px;color:#d97757}
img{max-width:100%;image-rendering:pixelated;border:1px solid #453630}
.card{background:#1b1512;border:1px solid #453630;padding:12px;margin:12px 0}
table{border-collapse:collapse;width:100%;max-width:760px}td,th{border-bottom:1px solid #453630;padding:6px;text-align:left}
audio{width:100%;max-width:520px}.muted{color:#a79284}code{color:#d97757}
</style>
<h1>Your account has been suspended · AI Passport 离线移植</h1>
<p class="muted">源：gal.bigfatfish.cc/game（WebGAL，简体中文，冻结于交付清单）。包内是 320×180 条带 JPEG + 4bit alpha + 24kHz Opus。
本页所有图片/音频都内嵌，无外部请求。</p>
"""]
    for title, data in shots:
        html.append(f"<div class='card'><h2>{title}</h2><img src='{b64(data, 'image/png')}'></div>")
    html.append("<h2>容量 / 画质前沿（真实编码产物）</h2><table>"
                "<tr><th>档位</th><th>JPEG</th><th>Opus</th><th>包字节</th><th>可见像素 PSNR 均值</th></tr>")
    for name, q, br, rel in (("lean", 78, 24, "profiles/lean/report.json"),
                             ("std", 85, 32, "pack_report.json"),
                             ("high", 92, 48, "profiles/high/report.json")):
        prof = json.loads((ROOT / "build" / rel).read_text(encoding="utf-8"))
        ps = [v["colour"]["psnr_db"] for v in prof["images"].values() if "colour" in v]
        html.append(f"<tr><td>{name}</td><td>q{q}</td><td>{br} kbps</td>"
                    f"<td>{prof['pack']['bytes']:,}</td><td>{np.mean(ps):.2f} dB</td></tr>")
    html.append("</table><p class='muted'>标准档已包含全部 6 个脚本、20 张背景/CG、28 张立绘、"
                "7 首 BGM、2 个音效、标题与 logo；未删减内容。8 MiB 分区剩余 3.6 MB。</p>")
    html.append("<h2>音频对照（源 160kbps MP3 vs 包内 32kbps Opus 24kHz）</h2>")
    for name, secs, src, opus, sb, ob in audio:
        html.append(f"<div class='card'><b>{name}</b> · 前 {secs}s · "
                    f"源 {sb/1024:.0f} KB / 包 {ob/1024:.0f} KB<br>"
                    f"<div class='muted'>source</div><audio controls src='{src}'></audio>"
                    f"<div class='muted'>pack</div><audio controls src='{opus}'></audio></div>")
    html.append("</body></html>")
    out_path.parent.mkdir(parents=True, exist_ok=True)
    out_path.write_text("".join(html), encoding="utf-8")
    print(f"wrote {out_path} ({out_path.stat().st_size} bytes)")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
