<p align="right"><a href="README.zh_CN.md">简体中文</a> · <strong>English</strong></p>

# TOTONO Chinese font subset

`air_cjk_16.c` and `air_cjk_symbols.txt` are committed in this release branch as the generated font and character inventory for the port. They were generated with `tools/hamidashi_font.py` from the font shipped in the pinned `xuanyide01/totono-rw5` source tree (`src/common/totono-text.ttf`, 765,896 bytes, SHA-256 `b2e49bdd22c9f83e236cab8540f0f11916cf25cdf4aba57046bf55a43bd544b0`).

The source font reports internal names `TotonoWatchText` / `Regular`, version 2.04, and a name-table copyright string "© 2014-2021 Adobe (http://www.adobe.com/), with Reserved Font Name 'Source'." The upstream repository ships no font license file. Confirm font redistribution rights before public distribution; if rights are not cleared, regenerate locally or remove these files. The port source itself does not require the generated font for inspection.

The generated subset contains 2,832 glyphs at 16 px / 4 bpp (line height 19, baseline 4), with 0 missing and 0 fallback glyphs; the bitmap is 318,993 bytes and the generated C source is 2,398,834 bytes. The companion `main/air/air_font_metrics.h` supplies exact glyph advances used for line wrapping. `totono-font-report.json` records the generation summary.

Regenerate after generating the pack:

```bash
python tools/hamidashi_font.py \
  --font build/upstream-totono/src/common/totono-text.ttf \
  --out-dir assets/fonts \
  --pack main/air_data/air_pack.bin \
  --metrics-header main/air/air_font_metrics.h \
  --report assets/fonts/totono-font-report.json
```
