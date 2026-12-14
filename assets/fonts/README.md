<p align="right"><a href="README.zh_CN.md">简体中文</a> · <strong>English</strong></p>

# Maitetsu Chinese font subset

`air_cjk_16.c` and `air_cjk_symbols.txt` are committed in this release branch as the generated font and character inventory for the port. They were generated with `tools/maitetsu_font.py` from the font shipped in the pinned `xuanyide01/maitetsu86-rw5` checkout (`parts/part1-route/src/common/maitetsu-text.otf`, SHA-256 `7cc76157a1a17ddc8d582bdf9affc2d68470ed4cab1df7d7e08d7fb0a74e584b`).

The source font reports internal names `Maitetsu86WatchText` / `Regular` and weight 400; its name table contains `(c) 2014-2021 Adobe` and the upstream repository provides no font license file. Confirm font redistribution rights before public distribution. If rights are not cleared, regenerate locally or remove these files; the font is not needed to inspect the port code.

The generated subset contains 3,005 code points at 16 px / 4 bpp (line height 19, baseline 3). 3,004 glyphs come from `maitetsu-text.otf`; the single missing code point `U+536B` is rasterized from the local fallback `C:/Windows/Fonts/msyh.ttc`, which is not committed. The companion `main/air/air_font_metrics.h` supplies exact glyph advances used for line wrapping.

Regenerate after generating both packs:

```bash
python tools/maitetsu_font.py \
  --font build/upstream-maitetsu/parts/part1-route/src/common/maitetsu-text.otf \
  --fallback C:/Windows/Fonts/msyh.ttc \
  --out-dir assets/fonts \
  --pack build/packs/part1/t192q45_op240/maitetsu_part1-route.bin \
  --pack build/packs/part2/t192q33_op240/maitetsu_part2-after.bin \
  --metrics-header main/air/air_font_metrics.h \
  --report build/maitetsu-font-report.json
```

On systems without Microsoft YaHei, pass another `--fallback` font that covers `U+536B`.
