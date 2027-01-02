<p align="right"><strong>简体中文</strong> · <a href="README.md">English</a></p>

# Kanon 中文字库子集（16 px + 20 px）

`air_cjk_16.c`、`air_cjk_20.c` 与 `air_cjk_symbols.txt` 作为本移植生成的字体子集与字符清单提交在分支中。它们由 `tools/kanon_font.py` 从上游 `kanon-text.ttf`（`src/common/kanon-text.ttf`，835,376 字节，SHA-256 `6e46b8b8791891395390a9346bed2aad378b1314c59f8abfa630ab8a1c5f2d19`）结合 pack chartab 与运行期 UI 字面量生成。

源字体名称表记录 `KanonWatchText / Regular` 与版权 `© 2014-2021 Adobe (http://www.adobe.com/), with Reserved Font Name 'Source'.`；上游仓库未附带字体许可文件（`package.json` 对项目代码声明 MIT）。公开发布前需确认字体重分发权利；如未确认，请在本地重新生成或移除这些文件。

字库包含 **2,992 码位**（pack chartab 2,989 + UI 专用 `【】版鉴`），两个字号均为缺字 0、空白非空格字形 0：

| 字号 | 字形描述数 | 位图字节 | 行高 / 基线 | 生成 C 源码字节 |
| --- | ---: | ---: | --- | ---: |
| 16 px / 4bpp | 2,993 | 343,940 | 19 / 3 | 2,542,891 |
| 20 px / 4bpp | 2,993 | 536,590 | 23 / 3 | 3,764,908 |

`main/air/air_font_metrics.h` 提供折行所需的双字号 advance；`kanon-font-report.json` 记录生成摘要。上游 TTF 不含 U+3000（若遇到则归一为 ASCII 空格）、U+50A8“储”（UI 文案不使用）、U+5E27“帧”与 U+690D“植”；pack 文本与运行期 UI 均不含这些缺字码位。

生成资源包后可重新生成字库：

```bash
python tools/kanon_font.py \
  --font <path-to-kanon-rw5>/src/common/kanon-text.ttf \
  --pack main/air_data/air_pack.bin \
  --out-dir assets/fonts \
  --report assets/fonts/kanon-font-report.json
```
