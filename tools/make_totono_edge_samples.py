#!/usr/bin/env python3
"""Build before/after white-halo comparison sheets & metrics for Stage 2 fix."""
from __future__ import annotations
import json, math, os, struct, sys
from pathlib import Path
from PIL import Image, ImageDraw, ImageFont, ImageFilter
import numpy as np

ROOT = Path(__file__).resolve().parent.parent
PACK = ROOT / 'main/air_data/air_pack.bin'
SRC = Path(os.environ.get('TOTONO_SRC', ROOT / 'build/upstream-totono/src/common'))
TMP = Path(os.environ.get('TOTONO_EDGE_TMP', ROOT / 'build/totono-edge'))
OUT = Path(sys.argv[1]) if len(sys.argv) > 1 else ROOT / 'edge-samples'
OUT.mkdir(parents=True, exist_ok=True)
(OUT / 'raw').mkdir(exist_ok=True)
FONT = 'C:/Windows/Fonts/msyh.ttc'
def font(sz): return ImageFont.truetype(FONT, sz)
SAMPLES = [
    dict(pic=16, name='pic16', bg='bg_edefd34a5c.jpg',
         sprites=['sp_3dc209e28c.png'], crop=(108, 20, 232, 180),
         note='室外暖色背景 + 单人立绘'),
    dict(pic=1785, name='pic1785', bg='bg_black.jpg',
         sprites=['sp_194c26fd5a.png'], crop=(65, 0, 255, 180),
         note='纯黑背景 + 面部/发丝特写'),
    dict(pic=242, name='pic242', bg='bg_5be9d2947a.jpg',
         sprites=['sp_341fd58e73.png', 'sp_9ea66ebd4f.png'], crop=(96, 0, 292, 180),
         note='明亮天空背景 + 双层立绘'),
]
def read_pack():
    b = PACK.read_bytes()
    _, _, _, nsec, _ = struct.unpack_from('<8sIIHH', b, 0)
    secs = {}
    for i in range(nsec):
        typ, flags, off, cnt, size = struct.unpack_from('<HHIII', b, 20 + 16 * i)
        secs[typ] = (off, cnt, size)
    return b, secs
def metadata():
    b, secs = read_pack()
    scenes = []
    for sub in ['bg', 'ev', 'ef', 'mv']:
        scenes += sorted((SRC / 'images' / sub).glob('*'))
    sps = sorted((SRC / 'images' / 'sp').glob('*'))
    poff = secs[5][0]; soff = secs[6][0]; ioff = secs[20][0]
    out = {}
    for pi in [s['pic'] for s in SAMPLES]:
        bg, sc, pad, *spr = struct.unpack_from('<HBB5H', b, poff + pi * 14)
        layers = []
        for si in spr[:sc]:
            body, face, bx, by, fx, fy, fw, fh, op, fl, pd = struct.unpack_from('<HHhhhhhhBBH', b, soff + si * 20)
            off, ln, mo, ml, w, h, kind, iflags, ipad = struct.unpack_from('<IIIIHHBBH', b, ioff + body * 24)
            layers.append(dict(img=body, src=sps[body - 529].name, w=w, h=h, bx=bx, by=by))
        out[pi] = dict(bg_src=scenes[bg].name, layers=layers)
    return out
def source_ref(meta):
    bg = Image.open(SRC / 'images' / 'bg' / meta['bg_src']).convert('RGB').resize((320, 180), Image.Resampling.LANCZOS)
    ref = bg.copy()
    alpha = Image.new('L', (320, 180), 0)
    bbox = [320, 180, 0, 0]
    for layer in meta['layers']:
        sp = Image.open(SRC / 'images' / 'sp' / layer['src']).convert('RGBA')
        dx = (layer['bx'] * 320 + 96) // 192
        dy = (layer['by'] * 180 + 54) // 108
        dw = (layer['w'] * 320 + 96) // 192
        dh = (layer['h'] * 180 + 54) // 108
        spr = sp.resize((dw, dh), Image.Resampling.LANCZOS)
        ref.paste(spr, (dx, dy), spr)
        # composite alpha for masks (over)
        a = spr.getchannel('A')
        tmp = Image.new('L', (320, 180), 0); tmp.paste(a, (dx, dy))
        alpha = Image.fromarray(np.maximum(np.asarray(alpha), np.asarray(tmp)))
        bbox = [min(bbox[0], dx), min(bbox[1], dy), max(bbox[2], dx + dw), max(bbox[3], dy + dh)]
    return ref, alpha, tuple(bbox)
def metrics(before, after, ref, alpha, bbox):
    B = np.asarray(before, dtype=np.float32); A = np.asarray(after, dtype=np.float32); R = np.asarray(ref, dtype=np.float32)
    al = np.asarray(alpha)
    x0, y0, x1, y1 = bbox
    bboxm = np.zeros((180, 320), bool); bboxm[y0:min(180, y1), x0:min(320, x1)] = True
    semim = (al > 0) & (al < 245)
    def stats(X, m):
        d = X[m] - R[m]
        mse = float(np.mean(d * d))
        return dict(pixels=int(m.sum()), psnr=round(10 * math.log10(255 * 255 / mse), 3) if mse > 0 else 99.0,
                    mae=round(float(np.mean(np.abs(d))), 3),
                    mean_diff=[round(float(v), 2) for v in np.mean(d, axis=0)],
                    luma_mean=round(float(np.mean((X[m] @ np.array([0.299, 0.587, 0.114], dtype=np.float32)))), 2),
                    ref_luma_mean=round(float(np.mean((R[m] @ np.array([0.299, 0.587, 0.114], dtype=np.float32)))), 2))
    luma = lambda X: X @ np.array([0.299, 0.587, 0.114], dtype=np.float32)
    over_before = int(np.sum((luma(B) - luma(R) > 30) & semim))
    over_after = int(np.sum((luma(A) - luma(R) > 30) & semim))
    return dict(
        bbox=list(bbox),
        bbox_before=stats(B, bboxm), bbox_after=stats(A, bboxm),
        semi_before=stats(B, semim), semi_after=stats(A, semim),
        semi_overbright_gt30_before=over_before, semi_overbright_gt30_after=over_after,
        semi_pixels=int(semim.sum()),
        changed_pixels_vs_before=int(np.sum(np.any(B != A, axis=2))),
    )
def draw_label(d, xy, text, fill=(240, 244, 250), size=15):
    d.text(xy, text, font=font(size), fill=fill)
def make_sheet(name, full_before, full_after, ref, bbox, meta):
    w, h = 320, 180
    pad, top = 8, 34
    # 3-panel full sheet: source ref / before / after
    sheet = Image.new('RGB', (3 * w + 4 * pad, h + top + pad + 20), (22, 24, 30))
    d = ImageDraw.Draw(sheet)
    draw_label(d, (pad, 8), f'立绘白边修复对比 · picture {meta["pic"]} · {meta["note"]}', size=15)
    panels = [('源图参考（整图缩放 + 正常 alpha）', ref, (150, 170, 195)),
              ('修复前（旧混合公式：fg + bg*(1-a)）', full_before, (255, 150, 140)),
              ('修复后（fg*a + bg*(1-a)）', full_after, (150, 235, 170))]
    for i, (lab, im, col) in enumerate(panels):
        x = pad + i * (w + pad)
        draw_label(d, (x, top - 2), lab, fill=col, size=13)
        sheet.paste(im, (x, top + 18))
    sheet.save(OUT / f'{name}-full.png')
    # before/after 2x crop
    x0, y0, x1, y1 = bbox
    cb = full_before.crop(bbox).resize(((x1 - x0) * 2, (y1 - y0) * 2), Image.Resampling.NEAREST)
    ca = full_after.crop(bbox).resize(((x1 - x0) * 2, (y1 - y0) * 2), Image.Resampling.NEAREST)
    crop = Image.new('RGB', (cb.width + ca.width + 3 * pad, cb.height + top + 28), (22, 24, 30))
    d = ImageDraw.Draw(crop)
    draw_label(d, (pad, 6), f'picture {meta["pic"]} · 2× 最近邻裁剪（区域 {bbox}）', size=13)
    draw_label(d, (pad, top - 2), '修复前（旧公式）', fill=(255, 150, 140), size=13)
    draw_label(d, (pad * 2 + cb.width, top - 2), '修复后（正确 alpha-over）', fill=(150, 235, 170), size=13)
    crop.paste(cb, (pad, top + 18)); crop.paste(ca, (pad * 2 + cb.width, top + 18))
    crop.save(OUT / f'{name}-crop-2x.png')
def main():
    md = metadata()
    out = {'description': 'Host reproduction of sprite white halo: old blend fg + bg*(1-a) vs fixed fg*a + bg*(1-a)', 'samples': {}}
    for s in SAMPLES:
        meta = md[s['pic']]
        before = Image.open(TMP / f'{s["name"]}_old.ppm').convert('RGB')
        after = Image.open(TMP / f'{s["name"]}_new.ppm').convert('RGB')
        ref, alpha, bbox = source_ref(meta)
        before.save(OUT / 'raw' / f'{s["name"]}-before.png')
        after.save(OUT / 'raw' / f'{s["name"]}-after.png')
        ref.save(OUT / 'raw' / f'{s["name"]}-source-ref.png')
        make_sheet(s['name'], before, after, ref, s['crop'], dict(pic=s['pic'], note=s['note']))
        m = metrics(before, after, ref, alpha, bbox)
        m.update(dict(bg=s['bg'], sprites=s['sprites'], crop_2x=s['crop'],
                      sheet=f'{s["name"]}-full.png', crop_sheet=f'{s["name"]}-crop-2x.png'))
        out['samples'][s['name']] = m
    (OUT / 'edge-metrics.json').write_text(json.dumps(out, ensure_ascii=False, indent=1), encoding='utf-8')
    print(json.dumps(out, ensure_ascii=False, indent=1)[:4000])
if __name__ == '__main__':
    main()
