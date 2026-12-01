<p align="right">
  <strong>简体中文</strong> · <a href="THIRD-PARTY-NOTICES.md">English</a>
</p>

# 第三方声明

本仓库自身代码使用 MIT 许可（见根目录 `LICENSE`）。固件还包含以下第三方软件，
完整文本位于 `LICENSES/`。

## 软件

| 组件 | 版本 | 许可 | 声明文件 |
| --- | --- | --- | --- |
| ESP-IDF | 5.5.3 | Apache-2.0 | `LICENSES/Apache-2.0.txt` |
| LVGL | 9.5.0 | MIT | `LICENSES/LVGL-MIT.txt` |
| TJpgDec | R0.03 | ChaN 宽松条款 | `LICENSES/TJpgDec.txt` |
| libopus | v1.5.2，提交 `ddbe48383984d56acd9e1ab6a090c54ca6b735a6` | BSD-3-Clause 风格 | `LICENSES/libopus-COPYING.txt`、`LICENSES/libopus-NOTICE.txt` |
| miniz | 3.1.2 | public domain / Unlicense | `LICENSES/miniz-UNLICENSE.txt` |
| espressif/button | 4.2.0 | Apache-2.0 | `LICENSES/Apache-2.0.txt` |
| espressif/cmake_utilities | 1.1.1 | Apache-2.0 | `LICENSES/Apache-2.0.txt` |
| espressif/esp_codec_dev | 1.6.2 | Apache-2.0 | `LICENSES/Apache-2.0.txt` |
| espressif/esp_lvgl_port | 2.9.0 | Apache-2.0 | `LICENSES/Apache-2.0.txt` |

libopus 只内置解码器子集，定点、无 SIMD/RTCD，使用 `VAR_ARRAYS`。上游专利授权位于
libopus 的 `LICENSE_PLEASE_READ.txt`，本仓库未修改该文件。

## 游戏内容与字体

- 源码提交不包含 `aoitori.pack`，也不包含原始 `aoitori-text.otf` 字体文件。
- 发布固件包含固定上游快照
  `xuanyide01/aoitori-rw5`（提交 `cdc3c51878b221c16c8699143e751d2913393d3f`）
  中已转换的剧情文字、美术、音乐与 417 帧 OP。
- `assets/fonts/gal_cjk_16.c`、`assets/fonts/gal_cjk_20.c` 与
  `assets/fonts/gal_cjk_symbols.txt` 是由该上游快照中的
  `aoitori-text.otf`（1,352,968 字节，SHA-256
  `5e282359dc968531433fc153950e477ce01c8b1c83507f0ba035110b705d0959`）
  生成的子集。
- 上游快照没有 `LICENSE` 文件；其 README 说明这是非官方 REDMI Watch 5 移植。
  官方 Purple software 产品页带有 `©Purple software` 声明，但本次准备没有找到
  明确允许再分发游戏文字、美术、音频或字体的许可。
- **证据缺口：** 本仓库没有确立再分发固件（其中包含媒体）或生成字体数据的授权。
  其他作品的授权不会自动覆盖本作。公开上传前请确认权利，或改为发布不包含媒体与
  生成字体数据的内容。

## 社区封面

- `cover.png` 是官方角色素材 `char-akari_l-01.png` 的 900×1200（3:4）留边派生图：
  <https://www.purplesoftware.jp/products/aoitori/img/product/char-akari_l-01.png>
- 原图尺寸 890×1200，253,907 字节，SHA-256
  `240a26b70ddf47490c9dff09d05090f36e03347d4877aac023c2337cbb1f4908`。
- 3:4 画布左右各留 5 px；没有重绘、裁切角色，也没有用生成截图替代原作画面。
  封面只是展示素材，不构成再分发授权。
- 备选 `cover-mary.png` 使用 `char-mary_l-01.png`（890×1200，315,327 字节，
  SHA-256 `966bb09f2ef510106bd9d073366216df4b6214622bf36e519765f20801f7c3f0`）。
