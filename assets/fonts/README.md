<p align="right"><a href="README.zh_CN.md">简体中文</a> · <strong>English</strong></p>

# Hamidashi Chinese font subset

`air_cjk_16.c` and `air_cjk_symbols.txt` are committed in this release branch as the generated font and character inventory for the port. They were generated with `tools/hamidashi_font.py` from the font shipped in the pinned `xuanyide01/hamidashi-rw5` checkout (`src/common/hamidashi-text.otf`, SHA-256 `cd11ad5f516b423ee34ef3736bd6b6297b8eb300f1a4732d0de7d3e61d5ef94d`).

The source font reports internal names `HamidashiWatchText` / `Regular`, weight 600, and a name-table copyright string "Beijing Founder Electronics Co., Ltd."; the upstream README describes it as a subset of `sourcehansans-medium.otf`. The upstream repository ships no font license file. Confirm font redistribution rights before public distribution; if rights are not cleared, regenerate locally or remove these files; the port code does not depend on them for source inspection.

The generated subset contains 3,500 code points at 16 px / 4 bpp (line height 19, baseline 4), with 0 missing and 0 fallback glyphs. The companion `main/air/air_font_metrics.h` supplies exact glyph advances used for line wrapping.

Regenerate after generating the five packs:

```bash
python tools/hamidashi_font.py \
  --font build/upstream-hamidashi/src/common/hamidashi-text.otf \
  --out-dir assets/fonts \
  --pack build/final5_bleed/common/hamidashi.bin \
  --pack build/final5_bleed/hiy/hamidashi.bin \
  --pack build/final5_bleed/kan/hamidashi.bin \
  --pack build/final5_bleed/asu/hamidashi.bin \
  --pack build/final5_bleed/shi/hamidashi.bin \
  --metrics-header main/air/air_font_metrics.h \
  --report build/hamidashi-font-report.json
```
