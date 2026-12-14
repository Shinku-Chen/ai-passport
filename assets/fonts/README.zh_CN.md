<p align="right"><strong>简体中文</strong> · <a href="README.md">English</a></p>

# 爱上火车中文字库子集

`air_cjk_16.c` 与 `air_cjk_symbols.txt` 已随本发布源码分支提交，作为移植的生成字库与字符清单。它们由 `tools/maitetsu_font.py` 从固定提交的 `xuanyide01/maitetsu86-rw5` 自带字体生成（`parts/part1-route/src/common/maitetsu-text.otf`，SHA-256 `7cc76157a1a17ddc8d582bdf9affc2d68470ed4cab1df7d7e08d7fb0a74e584b`）。

源字体内部名称为 `Maitetsu86WatchText` / `Regular`，字重 400；名称表包含 `© 2014-2021 Adobe`，上游仓库没有提供字体许可文件。公开分发前请确认字体再分发权限；若权利未确认，可在本地重新生成或移除这些文件，检查移植源码本身并不依赖它们。

生成子集包含 3,005 码位，16 px / 4 bpp，行高 19、基线 3。其中 3,004 个字形来自 `maitetsu-text.otf`；唯一缺失码位 `U+536B`（卫）由本机回退字体 `C:/Windows/Fonts/msyh.ttc` 栅格化，该字体文件未提交。配套的 `main/air/air_font_metrics.h` 提供折行所需的实际字宽。

生成两个 pack 后重新生成字体：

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

在缺少微软雅黑的系统上，请为 `--fallback` 指定另一个包含 `U+536B` 的字体。
