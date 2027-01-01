<p align="right"><strong>简体中文</strong> · <a href="STATUS.md">English</a></p>

# TOTONO B192 单包移植状态

## 版本矩阵（2027-01-02 最终版）

| 产物 | 字节 | SHA-256 |
| --- | ---: | --- |
| full 镜像（`Totono-B192-full.bin`） | 7,427,728 | `934477403093ffd8e93a8f20d1bef1dab4719488b251e7873eca7ad39c41138a` |
| app（`FoloToy-AI-Passport.bin`，@0x10000） | 7,362,192 | `9ac3a1934f9b162e39d7b3bab7075588283c09b317b9449eacebe301d41c742f` |
| pack（`air_pack.bin`） | 6,267,488 | `64d3c45224fc7cecafe8fffc957405698318b70d119f0527baff71ea8de368fb` |
| ELF（`FoloToy-AI-Passport.elf`） | 17,086,892 | `0dd4aa54df5bbdcb4b13013f31e8c376aef124e20f440ce999c5f2fba78230bd` |
| bootloader | 21,024 | `37a11372c4eee79236562afe168a02cb0226edbc2805b72798fbdf5e9fc148e8` |
| 分区表 | 3,072 | `420931e3f5af072d899b5357c043fd9f283bf165fc9df6113b6d43d82b48a06d` |

- factory 分区 8,323,072 字节（`0x10000-0x7F0000`）；最终 app 余量 960,880 字节。
- 静态 DRAM：`.dram0.data` 7,728 B + `.dram0.bss` 188,272 B = 196,000 B（内存修复前 BSS 为 225,000 B；音频卡顿修复仅增加 8 B OP 计时计数器）。
- COM8 首启实测堆：初始可用 130,664 B；`heap before app` 70,764 B；ready 时 `free=42,944 B / min=36,360 B`。
- full 镜像在 0x9000-0xFFFF 的 NVS/PHY 间隔为 0xFF；从 0x0 整包写入会覆盖 NVS、清空存档与设置；只写 app 段到 0x10000 可保留 NVS。

## 内容与编码（全部修复过程中 pack 未变）

- 632 节点、14,864 帧对白、241,218 字符、229 个选项、712 条 next 边、10 个结局、124 个章节入口（主线 12、电台 11、未采用章回特典 101）。
- 979 张内容图片（529 场景 + 450 立绘）、5 张标题/logo 图、393 帧 5 fps / 79,650 ms OP（393 条 cue）、2 条标题/OP 8 kHz 单声道 IMA ADPCM 音轨。
- 5 个画廊标签、209 组、407 项（全部保留）。
- B192 单包档位：192×108 q36 场景、192×108 q60 4:4:4 立绘（4-bit alpha RLE）、192×108 q38 5 fps OP 帧、192×108 q45 标题/logo。
- 字体：由上游 `totono-text.ttf` 生成 16 px / 4 bpp 子集：2,832 字形、缺字 0、回退 0；位图 318,993 B。
- 1B 特典：上游正常新游戏条件下不可达的 112 个节点全部逐个提供直接隔离章节入口（`chapter` 模式：全局 set 抑制、不写 NVS/永久进度、不授予结局/CG 解锁）；10 个结局仍只由正式周目解锁。初始节点 + 全部 124 章节入口静态闭包覆盖 632/632 节点。
- 上游可达性事实：上游 README 的「575 可达」是从 `z1111` 加 13 个章节入口、忽略条件与预置 flag 的静态 BFS；按源 `engine.js` 真实语义，自然连续周目可达 520/632 节点、194/229 选项、10/10 结局。112 个不可达节点包括 2 个仅章节预览电台节点、10 个电台 flag 节点、26 个 `e1151` flag 循环节点、2 个终局选择重置节点、15 个无条件回退边之后的死边节点、57 个其他无入边/孤立节点；其 1,276 帧、116,745 字节分片保留在包内，可通过 1B 入口阅读。

## 构建

- **Build: PASS**（ESP-IDF 5.5.3，ESP32-C3，8 MB Flash，无 PSRAM，160 MHz CPU）。
- 最终链路：B192 单包移植 -> 内存/I2S 初始化修复（画布 210 行、packed 4-bit alpha、8 行 soft-alpha 缓冲、512 采样 PCM 分块、音频先于 LVGL、LVGL 32 行绘制缓冲）-> 立绘 alpha-over 白边修复（`fg*a + bg*(1-a)`）-> 音频调度修复（音频任务优先级 6、I2S 6 描述符/方向 = 8 kHz 单声道 180 ms、OP/音频统计日志）。
- `tools/verify_firmware.py build_totono` 布局检查通过（bootloader @0x0、分区表 @0x8000、app @0x10000、合并 full 镜像）。
- 使用固定上游源码与随仓库提供的 `tools/data/reachability.json` 运行 `tools/totono_pack.py` 可逐字节复现 pack SHA-256。

## Host

- **Host: PASS**（`tools/run_host_tests.sh`）：
  - 14,864 帧全部解码非空；pack 对账 `ok: true`（帧文本/说话人、选项、边、结局、画廊、632/632 章节覆盖、图片边界/JPEG 头、OP/音频元数据）；
  - 1,377 张图片全部探测；450 张立绘全部完整解码合成；packed 4-bit alpha 与逐字节展开/源 PNG 量化在 450 立绘、3,441,915 像素上 0 不一致；
  - alpha-over 混合回归（`a=0/8/128/255`）；OP 首帧窗口与全部 393 帧 / 5,895 条带经 `air_op_dma`；393 帧 5 fps cue 时间线；
  - ADPCM 全轨分块解码：标题 2,281,472 采样 / 4,456 chunks / FNV64 `e7f8ed698341caa4`；OP 638,976 采样 / 1,248 chunks / FNV64 `1cbda795826c2d4b`；
  - 调度模型：旧 4 描述符 / 优先级 4 + 150ms OP 工作 4s 模拟欠载 951ms；新 6 描述符 / 优先级 6 在 150ms 与 240ms OP 工作下均 0 欠载；180ms 缓冲单独覆盖 150ms 不可抢占工作；30ms BGM loop 间隔 0 欠载；
  - 10 结局见证、首次新游戏 26 句到 `a0112` 选项、1B 试读隔离、三键语义、页/光标保留；
  - `TOTONO_HOST_TESTS_OK pack=6267488 frames=14864 images=1377 nodes=632 endings=10`、`TOTONO_APP_TESTS_OK`、`TOTONO_AV_TESTS_OK`。

## 真机

- **Device: PASS（2027-01-02 最终用户验收，COM8 / USB 父设备 `4C:11:AE:32:6F:50`）。**
- 最终 full 镜像 `93447740...` 从 0x0 刷写 `Hash of data verified.`；NVS 重置；启动 ELF `0dd4aa54...`；`ready: TOTONO pack=6267488 bytes` @1,919 ms；`heap free=42,944 min=36,360`；音频任务 `priority=6`、ES8311 就绪、codec 8000 Hz / 16-bit / 1ch；无 I2S 分配失败、无静音回退、无 panic/WDT。
- 采集窗口 OP 实操（播至 41/393 帧跳过）：`OP stats frames=41 strips=615 decode_fail=0 ticks=76 max_decode_ms=95 max_tick_ms=108 heap_free=47200 heap_min=36360`；标题 BGM 53 块与 OP 31 块：`late_gaps=0 max_gap_ms=0 max_write_ms=89 write_err=0`。
- Lead 转述用户最终复听结论：标题 BGM 无卡顿；OP 完整自然播完 393 帧全程不卡不中断；回标题 BGM 正常恢复。加上此前已过项（标题中文、三键语义、立绘无白边、1B 特典入口可进可退、对白推进/快进/自动），B192 单包版通过最终真机验收。
- 串口仅用于刷写与有界采集；采集结束后关闭并释放 COM8。

## 验收范围外的未验证项

- 长时间 soak、温升/续航与深睡电流。
- 真机存读档掉电行为与 NVS 损坏恢复路径。
- 扩展休眠/唤醒循环与未列出的设置边界。
- 完整路线/结局通关为 Host 验证，本轮真机验收未逐条完整走完。

## 验证路径

- 标题 -> OK（新的故事）进入 `z1111`；下×2 -> OK 章节选择（3 路由 / 124 章）；下×3 -> OK 特典（CG 鉴赏 5 标签 / 209 组 / 407 项、章节入口、OP 鉴赏、关于、返回）。
- 1B 试读：标题 -> 章节选择 -> 选择「未采用章回 · 特典」路由 -> 进入任意章节阅读/推进 -> 到结局/返回；试读不写 NVS/进度，不解锁结局/CG。
- OP 鉴赏：标题 -> 特典 -> OP 鉴赏；393 帧 5 fps / 79.65 s 配 OP 音频；OK 跳过并返回原条目；自然播完返回原条目。
