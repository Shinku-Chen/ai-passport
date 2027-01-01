<p align="right"><strong>简体中文</strong> · <a href="README.md">English</a></p>

# TOTONO 中文字体子集

`air_cjk_16.c` 与 `air_cjk_symbols.txt` 作为本移植生成的字体与字符清单提交在发布分支中。它们由 `tools/hamidashi_font.py` 从固定版本 `xuanyide01/totono-rw5` 源码树内的字体（`src/common/totono-text.ttf`，765,896 字节，SHA-256 `b2e49bdd22c9f83e236cab8540f0f11916cf25cdf4aba57046bf55a43bd544b0`）生成。

源字体名称表记录内部名 `TotonoWatchText` / `Regular`、版本 2.04，以及版权字符串 "© 2014-2021 Adobe (http://www.adobe.com/), with Reserved Font Name 'Source'."。上游仓库未附带字体许可文件；公开发布前需确认字体重分发权利；如未确认，请在本地重新生成或移除这些文件。移植源码本身不依赖生成字体即可查看。

生成子集包含 2,832 个字形，规格 16 px / 4 bpp（行高 19、基线 4），缺字 0、回退 0；位图 318,993 字节，生成 C 源 2,398,834 字节。配套的 `main/air/air_font_metrics.h` 提供折行所需的精确字形推进宽度；`totono-font-report.json` 记录生成摘要。

生成资源包后可重新生成字体：

```bash
python tools/hamidashi_font.py \
  --font build/upstream-totono/src/common/totono-text.ttf \
  --out-dir assets/fonts \
  --pack main/air_data/air_pack.bin \
  --metrics-header main/air/air_font_metrics.h \
  --report assets/fonts/totono-font-report.json
```
