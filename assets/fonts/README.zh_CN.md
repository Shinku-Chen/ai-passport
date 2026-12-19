<p align="right"><strong>简体中文</strong> · <a href="README.md">English</a></p>

# 常轨脱离Creative 中文字库子集

`air_cjk_16.c` 与 `air_cjk_symbols.txt` 已随本发布源码分支提交，作为移植的生成字库与字符清单。它们由 `tools/hamidashi_font.py` 从固定提交的 `xuanyide01/hamidashi-rw5` 自带字体生成（`src/common/hamidashi-text.otf`，SHA-256 `cd11ad5f516b423ee34ef3736bd6b6297b8eb300f1a4732d0de7d3e61d5ef94d`）。

源字体内部名称为 `HamidashiWatchText` / `Regular`，字重 600，名称表版权字段为 “Beijing Founder Electronics Co., Ltd.”；上游 README 称其由 `sourcehansans-medium.otf` 子集化而来。上游仓库没有提供字体许可文件。公开分发前请确认字体再分发权限；若权利未确认，可在本地重新生成或移除这些文件，检查移植源码本身并不依赖它们。

生成子集包含 3,500 码位，16 px / 4 bpp，行高 19、基线 4，0 缺字、0 回退。配套的 `main/air/air_font_metrics.h` 提供折行所需的实际字宽。

生成五包后重新生成字体：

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
