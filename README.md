# 《Kanon》 · FoloToy AI Passport 离线阅读移植（B192 单包 + 1B-lite）

<p align="right">
  <strong>简体中文</strong> · <a href="README.en_US.md">English</a>
</p>

把 xuanyide01 的 REDMI Watch 5《Kanon》（Key 1999 简体中文版）完整移植搬到 FoloToy AI Passport：ESP32-C3、8 MB Flash、无 PSRAM、三键、240×320 面板横屏使用。整包离线，按字节读取内嵌 Flash 的资源包，不依赖文件系统、Wi-Fi 或蓝牙。

> **非官方同人移植。** 原作《Kanon》剧本、美术、音乐、OP、字体与封面版权归 Visual Arts / Key / Prototype 及原权利方所有；简体中文文本来自上游移植的官方中文资源。上游移植为 [xuanyide01/kanon-rw5](https://github.com/xuanyide01/kanon-rw5)（`main` / tag `v0.1.0` 提交 `d5108e1faa821a69f9bf44d7b0f365fda7dfe5ba`，`package.json` 对项目代码声明 MIT，仓库无单独 LICENSE 文件）。当前源码分支不包含原作资源包（`main/air_data/air_pack.bin`）、封面、设备日志、NVS 数据或构建产物；公开再分发固件、内嵌原作素材、字体或封面需要相应权利许可。

## 当前发布：v1.0.0-kanon（B192 单包）

| 产物 | 字节 | SHA-256 |
| --- | ---: | --- |
| full 镜像 `FoloToy-AI-Passport-full.bin` | 8,155,440 | `7ba823f48e008f2a1b9901333cd980ce259fed2181c6e46b60093ab71438d870` |
| app（@0x10000） | 8,089,904 | `0d816fefff151f22e32efa9b93909df3d9bc4609fc44bc29df37af31b6273507` |
| pack `air_pack.bin` | 6,396,972 | `85ca60d86a1ff7f91be3a3c4c4dde703e78dc94a23b4ae47fb9bd20728688c0d` |
| ELF | 17,842,084 | `2abecdbae0ab40f19044b2afed97451c227cca8ca7737ecbf5f7e7c57c14613b` |
| bootloader | 21,024 | `5856b64cd7e5472af7d5491345ab5b1ea94297f22a627a15ab4ad20bf5148d67` |
| 分区表 | 3,072 | `420931e3f5af072d899b5357c043fd9f283bf165fc9df6113b6d43d82b48a06d` |

- app 余量相对 8,323,072 B factory 分区为 233,168 B（2.8%）；静态 DRAM 266,600 / 321,296 B（82.98%，余 54,696 B）；COM8 首启 `heap before app free=min=52,560 B`、ready `free=37,224 / min=36,392 B`。
- 详细版本矩阵、主机/真机验证与范围见 [`docs/kanon/STATUS.zh_CN.md`](docs/kanon/STATUS.zh_CN.md)；来源、许可与源码闭包见 [`docs/kanon/PROVENANCE.zh_CN.md`](docs/kanon/PROVENANCE.zh_CN.md)。

## 覆盖与功能

- **完整内容**：1,349 节点、37,547 帧对白、520,053 字符、330 选项、1,974 条 next 边、11 个结局；688 张内容图（164 背景 + 142 CG + 380 立绘 + 2 张黑白底）+ 2 张标题/logo（690 张非 OP 图；含 670 张 OP 帧共 1,360 张）；7 标签（`other` 为空）/ 152 组 / 306 项画廊（142 CG + 164 背景）；OP 源 799 个 cue 关键帧按 5 fps 重采样为 **768 cue tick → 670 张唯一帧**；2 条 8 kHz 单声道 IMA ADPCM 音轨（标题曲《梦的足迹》127.013 s，510,916 B；OP 曲《Last regrets》153.580 s，616,800 B）。
- **B192 单包档位**：场景 192×108 q36（4:2:0，显示放大到 320×180）；立绘 192×108 q60 4:4:4 + **4-bit alpha RLE**（380 张全 soft alpha）；标题/logo 192×108 q45；OP 670 帧 192×108 q38、5 fps；全部立绘差分、CG、背景、句子与 OP 帧保留，未删减。
- **阅读布局**：320×180 画面区 + **60 px 对白带 / 3 行**；16 px / 4 bpp 与 20 px / 4 bpp 双字库（2,992 码位、缺字 0、空字形 0），设置中「大字号」切换 20 px 正文；立绘单层无白边（标准 alpha-over `out=(fg*a+bg*(255-a)+127)/255`）；4:3 CG 按上游 `contain` 留黑边，不拉伸。
- **OP 与音频**：双条带 DMA 流式 OP（预解码下一帧，不存整帧 RGB565）；剧情序章 OP 与独立 OP 鉴赏；音频任务优先级 6、I2S 6 描述符 × 240 帧（8 kHz 单声道 180 ms 缓冲），启动前于 LVGL 前初始化音频 DMA/任务。
- **1B-lite 未采用章回入口**：仅新增 1 个隔离试读入口 `seen120_156474`（extras 路线 / 1 章「未采用章回 · 真琴清晨」），读完该节点 33 帧后显示试读结束页并返回章节列表；`chapter` 模式隔离，不写 NVS/永久进度、不解锁结局或 CG；主线图与门条件未改。
  - 上游真实语义可达性：1,349 节点中 **1,346 可达**（成熟周目：名雪 clear + 舞 clear）、**330/330 选项**、**11/11 结局**；fresh 周目 1,337 节点 / 326 选项 / 10 结局（佐祐理线需先通舞线取得 `maiClear`；名雪 clear 另开真琴替代场景）。3 个不可达节点为 `seen090_154244`、`seen180_135040`（均 0 帧包装）与 `seen120_156474`（33 帧，仅作 1B 试读入口），全部保留在 pack 中。
- **界面与存档**：开始页（logo + 按 OK 开始）、标题（开始故事 / 继续阅读 / 章节选择 / CG 与特典 / 设置 / 关于）、章节选择（8 路线 / 24 章）、CG 与特典（CG 鉴赏 7 标签 / 152 组 / 306 项、CG 回想 152 条 = 122 正文首现 + 30 图鉴-only、音乐鉴赏 2 曲、章节选择、OP 动画、关于、返回标题）、游戏菜单、历史 16 条、设置（文字速度 / 自动速度 / 音量 / 对话框不透明度 / 大字号）；NVS 命名空间 `kanon`，**30 个手动槽 + 1 个自动档**，键 `cfg` / `prog` / `k00…k29` / `k_auto`，CRC32 校验与损坏提示，存档与永久进度分离；闲置 60 s 调暗、300 s 熄屏、1800 s 深睡。

## 三键操作

| 操作 | 阅读中 | 列表 / 菜单 |
| --- | --- | --- |
| OK 短按 | 推进；打字中立即翻页/下一句 | 确认 / 进入 |
| OK 长按 | 打开游戏菜单 | 返回上一级 |
| UP 短按 | 推进 | 光标上移 |
| UP 长按 | 快进，松手即停且不额外推进；遇选项/结局/OP 停住不代选 | — |
| DOWN 短按 | 推进（与 OK/UP 短按同义） | 光标下移 |
| DOWN 长按 | 开关自动阅读（自动中短按退出并同次推进） | — |

## 验证状态

- **Build: PASS.** ESP-IDF 5.5.3，ESP32-C3，8 MB Flash，无 PSRAM；app 8,089,904 B（factory 余量 233,168 B），full 8,155,440 B；`tools/verify_firmware.py` 布局/合并校验 PASS；仓库 `validate.sh --static` 在发布 commit 上 PASS（actionlint 使用离线缓存）。
- **Host tests: PASS.** `KANON_PACK_TESTS_OK`（1,349 节点/37,547 帧/330 选项/1,974 边与源逐项对账；1,360 图全量 probe + 解码；4-bit alpha 混合；OP 768 cue→670 帧；11 结局见证 855 次选择/140,661 步；1B 试读与 152 组回想）、`KANON_APP_TESTS_OK`（三键语义、页面/光标/页码保持、30 槽、双字库、画廊锁、回想/试读隔离、正式 `ayu_bad` 通关解锁）、`KANON_AV_TESTS_OK`（670 帧双条带 OP、8k ADPCM 全曲 FNV、欠载模型）、`KANON_STORE_TESTS_OK`（`kanon` 命名空间、30 槽+自动、CRC/损坏位）；pack audit PASS；字库 2,992 码位 0 缺字/0 空字形。
- **Device tests: PASS（2027-01-02 最终用户真机复验，COM8）。** full 从 0x0 整片刷写 `Hash of data verified.`（NVS 重置）；首启 `ready @1931 ms`、`heap free=37,224 min=36,392`、ES8311/音频任务 priority=6、横屏 LVGL 320×240、无 panic/WDT。用户复验全部通过：标题中文/画面正常、BGM《梦的足迹》有声不卡、OP 流畅无卡顿无中断、对白短按/长按快进/自动正常、立绘无白边、B192 观感可接受、CG 鉴赏与回想可进可退、extras 试读正常不写进度、20px 字库切换与存读档正常。
- **验收范围外未验证**：长时 soak、温升/续航、掉电存读档、真机 NVS 物理损坏恢复、深睡唤醒电流及非本轮路径的其他设置组合。

## 构建（需要自备上游资源）

本仓库包含移植源码、构建脚本、生成字体（16px + 20px）与字符清单，但不包含以下生成物：

- `main/air_data/air_pack.bin`（原作剧本、图像、音频、OP 帧与标题图）
- 发布封面、封面候选、设备/串口日志、NVS/PHY 数据、构建产物

```bash
# 1. 获取上游源码 https://github.com/xuanyide01/kanon-rw5 （src/common）
python tools/kanon_pack.py --source <kanon-rw5>/src/common --stage1 <kanon-stage1-analysis> \
  --out main/air_data/air_pack.bin --manifest build/kanon-pack-manifest.json
# 2. 生成字库 + 度量（若 pack 或 UI 文案有变）
python tools/kanon_font.py --font <kanon-rw5>/src/common/kanon-text.ttf \
  --pack main/air_data/air_pack.bin
# 3. 宿主测试（需要 python3 / gcc / 离线 actionlint）
CC=gcc ACTIONLINT=offline ./tools/validate.sh --static
# 4. ESP-IDF 5.5.3 固件（目标 esp32c3，8 MB）
idf.py build
```

`tools/audit_kanon_pack.py` 与 `tools/check_kanon_font_media.py` 用于包与字库对账；`tests/test_kanon_*.c` 覆盖 pack/引擎、app 状态机、AV 同步与 NVS 读档。`main/air/` 为阅读器与媒体层（复用已验证的 TJpgDec、双条带 OP、ADPCM 与 NVS 3-store 设计），`main/gal/` 框架骨架已按实际交付状态移除。

## 来源与许可

- 原作《Kanon》（Key 1999）剧本、美术、音乐、OP、字体与封面版权归 Visual Arts / Key / Prototype 及原权利方所有；本仓库与发布固件为非官方同人移植，请支持正版。
- 上游移植：[xuanyide01/kanon-rw5](https://github.com/xuanyide01/kanon-rw5)，`package.json` 为 `"license": "MIT"`（上游仓库无单独 LICENSE 文件），README 声明仅包含阅读器工程源码、资源转换脚本与测试套件，原作版权归 Visual Arts / Key / Prototype。
- 上游 `kanon-text.ttf` 名称表版权为 `© 2014-2021 Adobe (http://www.adobe.com/), with Reserved Font Name 'Source'.`，上游未附字体许可文件；生成字库随源码归档提供，权利未确认时请本地重建或移除。
- 官方竖版封面来自 Steam `Kanon`（app 2850310）`library_600x900_2x.jpg`（600×900），居中裁切 3:4 后放大为 900×1200 PNG；版权归 Visual Arts / Key 及原权利方，公开使用前需确认封面许可。
- 本移植代码沿用本仓库 MIT LICENSE；TJpgDec、LVGL、ESP-IDF 与上游组件遵循各自许可，详见发布附件 `THIRD-PARTY-LICENSES.zip`。
