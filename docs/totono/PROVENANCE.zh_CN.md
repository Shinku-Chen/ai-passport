<p align="right"><strong>简体中文</strong> · <a href="PROVENANCE.md">English</a></p>

# TOTONO 移植来源与源码闭包

- 上游移植：https://github.com/xuanyide01/totono-rw5
- 固定上游提交：`4cfe2665721c7f555e00ec67190136410af689de`（v0.1.5 发布之后的主分支树；上游发布 tag `v0.1.5` 指向提交 `33da943b8546e23b68c1fceb24d41420296d2f3a`）。本地生成资源包所用源码树的 README 与主分支逐字节一致；v0.1.5 tag 与主分支仅相差 README 画廊截图更新。
- 上游发布：v0.1.5（REDMI Watch 5 QuickApp 包 `com.antigravity.totono.rw5`，20,929,713 字节）。
- 上游许可事实：仓库没有 LICENSE 文件；`package.json` 为 `"private": true` 且无 license 字段，不构成原作剧本、简体中文文本、图像、音乐、OP 帧、标题图、字体或封面的再分发许可。
- 原作：Nitroplus《YOU and ME and HER: A Love Story》。Steam app 1293820 元数据列出发行商 JAST、开发商 Nitroplus，发行日期 2020-05-25；上游 README 说明本项目为非官方完整中文移植，汉化补丁 V1.4 标注为 Gallium Nitride。
- 源字体：上游 `src/common/totono-text.ttf`（765,896 字节，SHA-256 `b2e49bdd22c9f83e236cab8540f0f11916cf25cdf4aba57046bf55a43bd544b0`）。名称表记录 `TotonoWatchText / Regular`、版本 2.04，版权字符串 `© 2014-2021 Adobe (http://www.adobe.com/), with Reserved Font Name 'Source'.`；上游仓库未附带字体许可文件。

## 上游源码实测（固定检出 `src/common`）

| 分类 | 文件数 | 字节 |
| --- | ---: | ---: |
| 合计 `src/common` | 2,038 | 21,806,074 |
| 图像（`images/`） | 979 | 12,501,181 |
| OP 帧（`opening/`） | 393 | 4,386,364 |
| 剧情分块（`story/`） | 626 | 1,331,814 |
| UI（`ui/`） | 29 | 186,648 |
| 根目录公共文件（graph、gallery、脚本、字体、音频、logo） | 11 | 3,400,067 |

打包使用的精确实测数据：632 节点、14,864 帧、241,218 正文字符、229 选项、712 条 next 边、10 结局、13 个上游章节入口、979 张图像（bg 206、ev 278、ef 40、sp 450、mv 5）、393 帧 5 fps / 79,650 ms OP（393 条 cue）、标题曲 2,279,766 采样 / 284.971 s 与 OP 曲 638,015 采样 / 79.752 s（上游均为 48 kHz 双声道 Opus）、字体 cmap 2,832 码位、5 标签 / 209 组 / 407 项画廊。

## 生产资源包（B192 单包）

| 项目 | 值 |
| --- | --- |
| 字节 | 6,267,488 |
| SHA-256 | `64d3c45224fc7cecafe8fffc957405698318b70d119f0527baff71ea8de368fb` |
| 场景 | 529 张 192×108 q36 JPEG |
| 立绘 | 450 张 192×108 q60 4:4:4 JPEG + 4-bit alpha RLE |
| 标题/logo | 4 张标题图 + 1 张 logo，192×108 q45 |
| OP | 393 帧 192×108 q38，5 fps，79,650 ms，393 条 cue |
| 音频 | 2 条 8 kHz 单声道 IMA ADPCM（2048 采样 / 1028 字节块） |
| 节点 / 帧 / 选项 / 结局 | 632 / 14,864 / 229 / 10 |
| 章节 | 124（主线 12、电台 11、未采用章回特典 101） |
| 画廊 | 5 标签 / 209 组 / 407 项 |
| 字体 | 16 px / 4 bpp，2,832 字形，缺字 0，回退 0；位图 318,993 B |

可达性与 1B 说明：上游 README 的「575 可达」是从 `z1111` 加 13 个章节入口、忽略条件与预置 flag 的静态 BFS；按源 `engine.js` 真实语义，自然连续周目可达 520/632 节点、194/229 选项、10/10 结局。其余 112 个节点（1,276 帧、116,745 字节剧情分片）在正常周目不可达：仅章节预览电台 2 个、电台 flag 10 个、`e1151` flag 循环 26 个、终局选择重置 2 个、无条件回退边之后死边 15 个、其他无入边/孤立 57 个。资源包完整保留这些节点，并通过逐个隔离的 `chapter` 模式 1B 入口开放（电台 11 + 特典 101 = 112）；章节试读抑制全局 set、不写 NVS/永久进度、不解锁结局或 CG；10 个结局仍只由正式周目解锁。

## 最终源码分支包含与排除

包含：

- `main/air` 下的移植实现、`components/bsp` 的 raw 显示/音频支持、`main/main.c`、带 `LICENSE.txt` 的 TJpgDec。
- 构建与验证工具：`tools/totono_pack.py`、`tools/hamidashi_font.py`、`tools/gal_font.py`、`tools/audit_totono_pack.py`、`tools/check_totono_alpha.py`、`tools/check_totono_font_media.py`、`tools/totono_render_frame.c`、`tools/make_totono_edge_samples.py`、`tools/run_host_tests.sh`、`tools/data/reachability.json`。
- 宿主测试：`tests/test_totono_all.c`、`tests/test_totono_app.c`、`tests/test_totono_av.c`、`tests/totono_witness_plans.h`、`tests/hamidashi_app_stubs/`。
- 生成字体与字符清单：`assets/fonts/air_cjk_16.c`、`assets/fonts/air_cjk_symbols.txt`、`assets/fonts/totono-font-report.json`、`main/air/air_font_metrics.h`。
- 文档：`docs/totono/`、`main/air_data/README*.md`、`assets/fonts/README*.md`。

排除：

- `main/air_data/air_pack.bin` 及原作剧本、图像、音频、OP 帧、标题图。
- 发布封面及封面候选。
- 设备串口日志、NVS/PHY 数据、构建产物、临时验证证据。

## 复现

依赖：固定提交的 `xuanyide01/totono-rw5` 本地检出、Python 3（Pillow、fontTools、numpy、imageio-ffmpeg）、ESP-IDF 5.5.3。

```bash
git clone https://github.com/xuanyide01/totono-rw5 build/upstream-totono
git -C build/upstream-totono checkout 4cfe2665721c7f555e00ec67190136410af689de
python tools/totono_pack.py \
  --source build/upstream-totono/src/common \
  --out main/air_data/air_pack.bin
python tools/hamidashi_font.py \
  --font build/upstream-totono/src/common/totono-text.ttf \
  --out-dir assets/fonts \
  --pack main/air_data/air_pack.bin \
  --metrics-header main/air/air_font_metrics.h \
  --report assets/fonts/totono-font-report.json
```

资源包生成可复现 6,267,488 字节 / SHA-256 `64d3c45224fc7cecafe8fffc957405698318b70d119f0527baff71ea8de368fb`。固件使用 ESP-IDF 5.5.3（`idf.py -B build_totono build`）构建，再用 `esptool merge_bin` 合并，并以 `tools/verify_firmware.py build_totono` 验证。

## 封面来源

- Steam app 1293820 官方竖版封面：https://store.steampowered.com/app/1293820/ ；源图 https://shared.akamai.steamstatic.com/store_item_assets/steam/apps/1293820/library_600x900_2x.jpg（600×900 JPEG，174,553 字节，SHA-256 `35e2d09d0113a7861326633a1cf454358e498b05722ec1223c07e26084814cd7`）。
- 3:4 社区封面制作：居中裁切 600×800（y=50..849），Lanczos 放大为 900×1200 PNG（1,210,342 字节，SHA-256 `bfa2fd34211d966338e5f34d37f2a72fc97f4f64ee8c027cd3ce6e7e33e5dff4`）。
- 版权归 Nitroplus / 原权利方所有；未找到公开再分发许可，公开使用前需确认封面授权。

## 冻结发布绑定

- 发布分支：`feature/port-totono`
- Tag：`v1.0.0-totono`
- 基线：`origin/main` `c89f6a3fc4bdd48a78f45f83eb3edb0deb4aacf8`

| 产物 | 字节 / SHA-256 |
| --- | --- |
| full | 7,427,728 / `934477403093ffd8e93a8f20d1bef1dab4719488b251e7873eca7ad39c41138a` |
| app | 7,362,192 / `9ac3a1934f9b162e39d7b3bab7075588283c09b317b9449eacebe301d41c742f` |
| pack | 6,267,488 / `64d3c45224fc7cecafe8fffc957405698318b70d119f0527baff71ea8de368fb` |
| ELF | 17,086,892 / `0dd4aa54df5bbdcb4b13013f31e8c376aef124e20f440ce999c5f2fba78230bd` |
| bootloader | 21,024 / `37a11372c4eee79236562afe168a02cb0226edbc2805b72798fbdf5e9fc148e8` |
| 分区表 | 3,072 / `420931e3f5af072d899b5357c043fd9f283bf165fc9df6113b6d43d82b48a06d` |

- 布局：bootloader @0x0、分区表 @0x8000、app @0x10000；分区 NVS 0x9000-0xEFFF、PHY 0xF000-0xFFFF、factory app 0x10000-0x7F0000（8,323,072 字节）。full 镜像在 0x9000-0xFFFF 为 0xFF；整包刷写 @0x0 会覆盖 NVS/PHY。
