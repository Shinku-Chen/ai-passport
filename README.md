# 《你和她和她的恋爱。》 · FoloToy AI Passport 离线阅读移植（B192 单包 + 1B）

<p align="right">
  <strong>简体中文</strong> · <a href="README.en_US.md">English</a>
</p>

把 xuanyide01 的 REDMI Watch 5《你和她和她的恋爱。》（YOU and ME and HER: A Love Story）完整简体中文移植搬到 FoloToy AI Passport：ESP32-C3、8 MB Flash、无 PSRAM、三键、240×320 面板横屏使用。整包离线，按字节读取内嵌 Flash 的资源包，不依赖文件系统、Wi-Fi 或蓝牙。

> **非官方同人移植。** 原作《你和她和她的恋爱。》（YOU and ME and HER: A Love Story）剧本、美术、音乐、OP 与封面版权归 Nitroplus 及原权利方所有；简体中文文本来自上游整合的汉化补丁 V1.4（Gallium Nitride）。上游移植为 [xuanyide01/totono-rw5](https://github.com/xuanyide01/totono-rw5)（固定提交 `4cfe2665721c7f555e00ec67190136410af689de`，v0.1.5 发布素材；tag `v0.1.5` 为 `33da943b8546e23b68c1fceb24d41420296d2f3a`）。当前源码分支不包含原作资源包（`main/air_data/air_pack.bin`）、封面、设备日志、NVS 数据或构建产物；公开再分发固件、内嵌原作素材、字体或封面需要相应权利许可。

## 当前发布：v1.0.0-totono（B192 单包）

| 产物 | 字节 | SHA-256 |
| --- | ---: | --- |
| full 镜像 `Totono-B192-full.bin` | 7,427,728 | `934477403093ffd8e93a8f20d1bef1dab4719488b251e7873eca7ad39c41138a` |
| app（@0x10000） | 7,362,192 | `9ac3a1934f9b162e39d7b3bab7075588283c09b317b9449eacebe301d41c742f` |
| pack `air_pack.bin` | 6,267,488 | `64d3c45224fc7cecafe8fffc957405698318b70d119f0527baff71ea8de368fb` |
| ELF | 17,086,892 | `0dd4aa54df5bbdcb4b13013f31e8c376aef124e20f440ce999c5f2fba78230bd` |
| bootloader | 21,024 | `37a11372c4eee79236562afe168a02cb0226edbc2805b72798fbdf5e9fc148e8` |
| 分区表 | 3,072 | `420931e3f5af072d899b5357c043fd9f283bf165fc9df6113b6d43d82b48a06d` |

- app 余量相对 8,323,072 B factory 分区为 960,880 B；`.dram0.bss` 188,272 B（内存修复前 225,000 B）。
- 详细版本矩阵、主机/真机验证与范围见 [`docs/totono/STATUS.zh_CN.md`](docs/totono/STATUS.zh_CN.md)；来源、许可与源码闭包见 [`docs/totono/PROVENANCE.zh_CN.md`](docs/totono/PROVENANCE.zh_CN.md)。

## 覆盖与功能

- **完整内容**：632 节点、14,864 帧对白、241,218 字符、229 个选项、10 个结局；979 张内容图像（529 场景 + 450 立绘）+ 5 张标题/logo；5 标签 / 209 组 / 407 项画廊；393 帧 5 fps / 79.65 s OP（393 条 cue）；2 条 8 kHz 单声道 IMA ADPCM 音轨（标题曲《愛の夢》284.971 s + OP 曲 79.752 s）。
- **B192 单包档位**：场景 192×108 q36；立绘 192×108 q60 4:4:4 + 4-bit alpha RLE；标题/logo 192×108 q45；OP 393 帧 192×108 q38、5 fps；全部立绘差分、画廊项与句子保留，未删减内容。
- **阅读布局**：320×180 画面区 + 60 px 对白条带；姓名牌在框外；16 px / 4 bpp 字体三行分页（2,832 字形、0 缺字、0 回退）；无页码；立绘最多 3 层同屏；白边修复采用标准 alpha-over（`fg*a + bg*(1-a)`）。
- **OP 与音频**：双条带 DMA 流式 OP（提前解码下一帧、393 帧 5 fps 全保留）；OP 鉴赏与剧情 OP；音频任务优先级 6、I2S 6 描述符/方向（8 kHz 单声道 180 ms 缓冲）；标题曲仅在标题及子页播放，进入正文停止，OP 结束返回恢复。
- **4 阶段标题**：4 张标题图按进度切换初始 / `c_route` / 真结局 / 完全通关状态。
- **1B 特典/未采用章回入口**：124 个章节入口（主线 12、电台 11、未采用章回特典 101）。112 个在正常新游戏条件下不可达的上游节点逐个提供直接隔离试读入口；试读使用 `chapter` 模式，不写 NVS/永久进度、不解锁结局或 CG。10 个结局仍只由正式周目解锁。
  - 上游可达性口径：上游 README 的「575 可达」是从 `z1111` 加 13 个章节入口、忽略条件与预置 flag 的静态 BFS；按源 `engine.js` 真实语义，自然连续周目可达 520/632 节点、194/229 选项、10/10 结局。112 个不可达节点由仅章节预览电台（2）、电台 flag（10）、`e1151` flag 循环（26）、终局选择重置（2）、无条件回退边之后的死边（15）、其他无入边/孤立节点（57）组成；其 1,276 帧、116,745 字节分片全部保留。
- **界面与存档**：标题、章节选择（3 路由 / 124 章）、CG 与特典（画廊 5 标签 / 209 组 / 407 项差分、章节选择、OP 鉴赏、关于、返回）、游戏菜单、历史 16 条、设置；NVS 命名空间 `totono`，3 个手动存档 + 1 个自动档，CRC 校验与损坏提示；存档与永久进度分离；闲置 60 s 调暗、300 s 熄屏、1800 s 深睡。

## 三键操作

| 操作 | 阅读中 | 列表 / 菜单 |
| --- | --- | --- |
| OK 短按 | 推进；打字中直接推进/全显 | 确认 / 进入 |
| OK 长按 | 打开游戏菜单 | 返回上一级 |
| UP 短按 | 推进 | 光标上移 |
| UP 长按 | 快进，松手即停（选项/结局停住不代选） | — |
| DOWN 短按 | 推进（与 OK/UP 短按同义） | 光标下移 |
| DOWN 长按 | 开关自动阅读 | — |

## 验证状态

- **Build: PASS.** ESP-IDF 5.5.3，ESP32-C3，8 MB Flash，无 PSRAM；`tools/verify_firmware.py build_totono` 通过；pack 可由固定上游源码逐字节复现（SHA-256 `64d3c452…68fb`）。
- **Host: PASS.** 14,864 帧对账、1,377 图片探测、450 立绘完整合成、packed 4-bit alpha 对 450 立绘 / 3,441,915 像素 0 不一致、alpha-over 回归、393 帧 / 5,895 条带 OP 流水线、ADPCM 全轨 FNV 校验、10 结局见证、1B 试读隔离、三键/页面/光标回归；`TOTONO_HOST_TESTS_OK` / `TOTONO_APP_TESTS_OK` / `TOTONO_AV_TESTS_OK`。
- **Device: PASS（2027-01-02 最终用户验收，COM8）。** 最终 full 从 0x0 刷写 `Hash of data verified.`；首启 `ready @1919 ms`、`heap free=42944 min=36360`、音频 priority=6、ES8311/codec 8000 Hz 正常、无 I2S 失败/panic/WDT；采集窗口 OP `max_decode_ms=95 max_tick_ms=108 decode_fail=0`、音频 `late_gaps=0 max_gap_ms=0 write_err=0`。用户最终复听通过：标题 BGM 无卡顿、OP 完整自然播完 393 帧全程不卡不中断、回标题 BGM 正常恢复；连同标题中文、三键语义、立绘无白边、1B 试读入口可进可退、对白推进/快进/自动，B192 单包版真机验收通过。
- **验收范围外未验证**：长时 soak、温升/续航、真机存读档掉电、NVS 损坏恢复路径、深睡唤醒电流等。

## 构建（需要自备上游资源）

本仓库包含移植源码、构建脚本、生成字体与字符清单，但不包含以下生成物：

- `main/air_data/air_pack.bin`（原作剧本、图像、音频、OP 帧与标题图）
- 发布封面、封面候选、设备/串口日志、NVS/PHY 数据、构建产物

``main/air_data/air_pack.bin` 已被 Git 忽略，缺失时构建会给出明确错误。请准备固定上游检出（Python 依赖：Pillow、fontTools、imageio-ffmpeg、numpy）：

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

生成 pack 预期 6,267,488 字节 / SHA-256 `64d3c45224fc7cecafe8fffc957405698318b70d119f0527baff71ea8de368fb`。固件构建（ESP-IDF 5.5.3）：

```bash
idf.py -B build_totono build
python -m esptool --chip esp32c3 merge_bin \
  -o build_totono/FoloToy-AI-Passport-full.bin \
  --flash_mode dio --flash_freq 80m --flash_size 8MB \
  0x0 build_totono/bootloader/bootloader.bin \
  0x8000 build_totono/partition_table/partition-table.bin \
  0x10000 build_totono/FoloToy-AI-Passport.bin
python tools/verify_firmware.py build_totono
```

宿主测试（需先生成 pack，并指向本地上游源码）：

```bash
TOTONO_SRC=build/upstream-totono/src/common \
  bash tools/run_host_tests.sh build/host-evidence
```

字体生成与许可说明见 [`assets/fonts/README.zh_CN.md`](assets/fonts/README.zh_CN.md)；资源包说明见 [`main/air_data/README.zh_CN.md`](main/air_data/README.zh_CN.md)。

## 发布源码与归档

- 发布分支：`feature/port-totono`；tag：`v1.0.0-totono`；基线 `origin/main` `c89f6a3fc4bdd48a78f45f83eb3edb0deb4aacf8`。
- 完整源码归档由 `git archive` 从 tag 导出，包含移植代码、脚本、文档、生成字体与测试，不包含资源包、原作素材、封面、设备日志、NVS 或构建产物。

## 来源与许可

- 非官方同人移植。原作《你和她和她的恋爱。》剧本、美术、音乐、OP、标题图与封面版权归 Nitroplus 及原权利方所有；简体中文文本版权归 Gallium Nitride 等汉化作者所有。
- 上游仓库没有 LICENSE 文件，`package.json` 为 private 且未声明许可，不构成原作素材的再分发许可。
- 官方竖版封面来自 Steam `YOU and ME and HER: A Love Story`（app 1293820）`library_600x900_2x.jpg`（600×900），居中裁切为 3:4 后放大为 900×1200 PNG；版权归 Nitroplus / 原权利方，公开使用前需确认封面许可。
- 上游 `totono-text.ttf` 名称表版权为 `© 2014-2021 Adobe ... Reserved Font Name 'Source'`，上游未附字体许可文件；生成字库随源码分支提供，权利未确认时请本地重建或移除。
- 本移植代码沿用本仓库 MIT LICENSE；TJpgDec、LVGL、ESP-IDF 与上游组件遵循各自许可，详见发布附件 `THIRD-PARTY-LICENSES.zip`。
