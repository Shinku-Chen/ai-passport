<p align="right"><strong>简体中文</strong> · <a href="PROVENANCE.md">English</a></p>

# 爱上火车八六线移植来源与源码边界

- 上游：https://github.com/xuanyide01/maitetsu86-rw5
- 固定提交：`1a015a22ccf70fc94c1b6dece62bae93073deb0e`（v0.1.3，2026-12-13）
- 上游许可事实：仓库没有 LICENSE 文件，GitHub license 元数据为 null。`package.json` 含 `"license": "MIT"` 字段，但没有随原作资源提供许可文件，也不能据此推定原作剧本、图像、音频、OP 或字体的再分发许可。
- 原作：《爱上火车 Last Run!!》（Lose / HIKARI FIELD）。上游 README 声明其为面向 REDMI Watch 5 的非官方同人移植，并指出原作权利归 Lose。

## 固定提交的上游源文件负载

以下为 `parts/<part>/src/common` 中的源文件大小，不是生产 pack 大小。

| 分组 | Part1 文件数 | Part1 字节 | Part2 文件数 | Part2 字节 |
| --- | ---: | ---: | ---: | ---: |
| 图片（`images/`） | 1,356 | 15,166,409 | 1,881 | 11,787,895 |
| OP 帧（`opening/`） | 478 | 3,859,443 | 478 | 3,859,443 |
| 音频（`audio/`，标题曲 + OP） | 2 | 1,722,153 | 2 | 1,722,153 |
| 标题图（`title/`） | 26 | 1,275,549 | 76 | 3,656,675 |
| 剧本（`story/`） | 43 | 832,714 | 62 | 1,293,718 |
| UI 素材（`ui/`） | 5 | 39,937 | 5 | 39,937 |
| 字体（`maitetsu-text.otf`） | 1 | 655,012 | 1 | 655,012 |
| Logo（`logo.png`） | 1 | 85,298 | 1 | 85,298 |
| 其他公共文件（graph、gallery、image-map、脚本） | 19 | 197,553 | 19 | 252,637 |
| 公共文件合计 | 1,931 | 23,834,068 | 2,525 | 23,352,768 |

## 生产 pack

| 项目 | Part1 | Part2 |
| --- | --- | --- |
| 章节 / 段落 | 1–15 / 6,357 | 16–32 / 8,669 |
| pack 字节 / SHA-256 | 6,956,884 / `359db28d9b15ef81a8baaca3da3bb410eb3150b16b5ee0377dfbe2e0bbd090c3` | 6,930,780 / `c8eed9243f21435e58bca89ca2788443b624d1f25e97d82532c4f9c942e0705a` |
| 背景 | 192×108 q24 | 192×108 q18 |
| CG | 240×135 q22 | 240×135 q22 |
| 立绘 | destcap180 q55 | destcap108 q48 |
| 音频 | 8 kHz 单声道 IMA ADPCM；1,576,952 B | 6 kHz 单声道 IMA ADPCM；1,183,228 B |
| OP | 240×135 q20，2 fps，240 帧，121,950 ms，551,852 B | 同左 |
| 图像 | 1,597（场景/背景 1,000、立绘 355、标题 2、OP 240） | 2,125（场景/背景 1,297、立绘 583、标题 5、OP 240） |
| 画廊 | 27 组 / 279 项 | 28 组 / 242 项 |
| chartab / 文本码位 | 2,484 / 144,985 | 2,656 / 207,060 |
| 说话人 | 43 | 64 |

两包均使用生成的 16 px / 4 bpp 字体 `air_cjk_16`，3,005 码位（3,004 个主字形 + `U+536B` 微软雅黑回退），0 缺字，行高 19、基线 3。

## 源码分支包含与排除

包含：

- `main/air` 下的移植实现、`components/bsp` 的原始条带显示路径、`main/main.c`，以及带 `LICENSE.txt` 的 vendored TJpgDec。
- 构建与校验工具：`tools/maitetsu_pack.py`、`tools/maitetsu_font.py`、`tools/gal_font.py`、`tools/maitetsu_verify.py` 及仓库校验脚本。
- 宿主测试：`tests/test_maitetsu_route.c`、`tests/test_maitetsu_cg_geometry.c`。
- 生成字库与字符清单：`assets/fonts/air_cjk_16.c`、`assets/fonts/air_cjk_symbols.txt`、`main/air/air_font_metrics.h`（许可边界见字体 README）。

排除：

- `main/air_data/air_pack.bin` 及原作剧本、图像、音频、OP 帧、标题图。
- 发布封面与封面候选图。
- 设备串口采集、NVS/PHY 转储、构建产物与探索性测量脚本。

## 复现

构建需要固定提交的本地上游检出、Python 包 Pillow / fontTools / imageio-ffmpeg，以及用于固件构建的 ESP-IDF 5.5.3。完整 pack 生成、字体重新生成与固件构建命令见根 README。最终两个 pack 档位为 `t192q45_op240`（Part1）与 `t192q33_op240`（Part2）。在发布分支按文档命令重新生成两个 pack，已复现与下方冻结值完全一致的 pack SHA-256。

## 冻结发布绑定

发布分支：`release/maitetsu86-20261214`；计划 tag：`v1.0.0-maitetsu86`；基线：`origin/main` `c89f6a3fc4bdd48a78f45f83eb3edb0deb4aacf8`。

| 产物 | Part1 | Part2 |
| --- | --- | --- |
| full | 8,151,072 B / `bf145531219b3d975fbfa4b31adc40dc07222986b1426a3572002b01d2d78b69` | 8,125,072 B / `271afc737ad9805637a11d85f9a6f8641bf931f4127b136ae8702bac004ed39c` |
| app | 8,085,536 B / `fd259ea5413d5ba44ecf57ca6b519460b4b45ff1b5bf1d15cd39c6670e3fd2f7` | 8,059,536 B / `e69f12b99b385659769443afb0da4be15877e2520ab5699cfc6f015332ba7c2c` |
| ELF | 17,771,388 B / `cc327f6c63a644bf97dd5061355cb38b852880b5336492e7c1d034a6b3266817` | 17,747,024 B / `1e5c9f6fbfe54e2d3ff41b12ee64510f0c3c7338ca0727719e590c60f7fa2544` |
| bootloader | 21,024 B / `dc743f32c2a6b7731f1de903060c7bd892712f9590cd0b18943424a0033f1af2` | 21,024 B / `c950b4d3486b6c622f6b2cb2258934be84a0af5a48ac6a3df3f30a6c6dd488f2` |
| 分区表 | 3,072 B / `420931e3f5af072d899b5357c043fd9f283bf165fc9df6113b6d43d82b48a06d` | 同左 |
