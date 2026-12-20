# 《常轨脱离Creative》 · AI Passport 320×240 横屏 GalGame

<p align="right">
  <strong>简体中文</strong> · <a href="README.en_US.md">English</a>
</p>

把 xuanyide01 的 REDMI Watch 5《常轨脱离Creative》（ハミダシクリエイティブ）中文五路线移植搬到 FoloToy AI Passport：ESP32-C3、8 MB Flash、无 PSRAM、三键、240×320 面板横屏使用。整包离线，按字节读取内嵌 Flash 的资源包，不依赖文件系统、Wi-Fi 或蓝牙。

> **非官方同人移植。** 原作《常轨脱离Creative》（ハミダシクリエイティブ）剧本、美术、音乐、OP 与封面版权归 Madosoft（まどそふと）及原权利方所有；上游移植为 xuanyide01/hamidashi-rw5（commit `2cebcd752e07d57ad9ecbf60b6f19f60814094e2`，v0.1.0）。当前源码分支不包含原作资源包（`main/air_data/air_pack.bin`）、封面、设备日志、NVS 数据或构建产物；公开再分发固件、嵌入的原作素材、字体或封面需要相应权利许可。此前其他作品的许可不自动覆盖本作。

## 当前发布：v1.0.0-hamidashi（五包）

| 包 | 范围 | 章节 | 节点/帧 | 选项 | 回想 | 画廊组/项 | pack B | app B | app 余量 B | full B |
| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| common | 共通线（1–46 章）+ 广梦普通结局 | 46 | 93 / 10,300 | 16 | 0 | 7 / 47 | 7,058,836 | 8,261,264 | 61,808 | 8,326,800 |
| hiy | 和泉妃爱线（21 章） | 21 | 52 / 5,464 | 4 | 6 | 22 / 184 | 6,533,308 | 7,735,968 | 587,104 | 7,801,504 |
| kan | 常磐华乃线（20 章） | 20 | 50 / 5,638 | 4 | 5 | 21 / 161 | 6,150,584 | 7,353,248 | 969,824 | 7,418,784 |
| asu | 锦亚澄线（22 章） | 22 | 56 / 5,888 | 8 | 5 | 21 / 176 | 6,479,836 | 7,682,496 | 640,576 | 7,748,032 |
| shi | 镰仓诗樱线（20 章） | 20 | 42 / 4,805 | 2 | 5 | 22 / 160 | 5,975,884 | 7,178,544 | 1,144,528 | 7,244,080 |

- app 余量相对 8,323,072 B factory 分区（`0x10000–0x7F0000`）；五包均完整落在该分区内。
- 五包 full SHA-256：

| 包 | full 字节 | full SHA-256 |
| --- | ---: | --- |
| common | 8,326,800 | `02c5f681a0d94d5aaad578b6ce1b9647a6b67bfe64e54e83e6de33706cd0414b` |
| hiy | 7,801,504 | `cc34b36d54241b2c0f685f3e6db1ba3ddfdd99ed0ac5c647036ab1521c384d4c` |
| kan | 7,418,784 | `ab98fe73b65345381a28dac46a9dd8fabadf564712773be77fe79b4141140068` |
| asu | 7,748,032 | `c58cba4f66bff5a1351430b9fad215249c6642672517f2942a971836130ed7b8` |
| shi | 7,244,080 | `da6c01a554da0fbd09221838f15fcdac507008ad4d180dced7f16764823c5035` |

- 完整 app / ELF / pack / bootloader / 分区表哈希与验证状态见 `docs/hamidashi/STATUS.md`。

## 安装顺序与跨包进度

1. **路线包已可独立游玩。** hiy / kan / asu / shi 四个路线包在共享进度全零（`unlocked_mask=0`、`clear_mask=0`）时，标题显示「妃爱线 / 华乃线 / 亚澄线 / 诗樱线 · 可游玩」；「新的故事」从本线第 1 章入口（`hiy_01` / `kan_01` / `asu_01` / `shi_01`）开始，「继续游戏」在无自动档时同样从本线入口开始，「章节选择」只列本线章节并可进入，「CG 与特典」只列本线回想与画廊。其它未安装路线仍显示「需切换路线包」。
2. **common 包保持原版路线判定与 handoff 解锁。** 在 common 包中推进共通线（或从「章节选择 → 共通线」跳转）至 `com_45` 的 handoff 分支后，屏幕显示「路线入口已达成 / 已解锁「…」/ 请切换至对应路线包 / 从路线第 1 章继续」；OK 回标题。解锁位写入共享 NVS `hamidashi/prog` 的 `unlocked_mask`。
3. **共享进度仍可读可写。** 所有包共用 NVS `hamidashi`；存档键按包区分（`c_* / hiy_* / kan_* / asu_* / shi_*`）。路线包通关仍写入 `clear_mask`，换回 common 后该路线的解锁/通关记录仍能读取；`unlocked_mask / clear_mask` 只是不再作为路线包自身路线的门禁。
4. **重要：五个附件都是 full 镜像。** 从 0x0 整包写入 full 镜像会覆盖 NVS/PHY 区域并可能清空共享进度、存档和设置。若要在换包时保留进度与存档，请只写 app 段到 `0x10000`（例如把对应 full 镜像从 `0x10000` 起截取为 app 文件，再 `write_flash 0x10000 app.bin`），不要整片写入。整包写入后路线包仍可直接游玩，但原有存档与通关/解锁记录会被清除。
5. 本版本完整镜像（full @0x0）未在真机整包安装验证；已做的是 COM5 的 app-only 写入、读回与首启验证，以及 common / shi 的用户目视验收（见 `docs/hamidashi/STATUS.md`）。本次独立路线更新仅做离线构建与宿主验证，未改设备。

### 路线入口参考选择（common 包，非剧透流程提示；路线包已可独立游玩）

- hiy（和泉妃爱线）：喜欢 → 和锦一起 → 先去说服常磐 → 雅典娜式 → 和常磐一起走 → 养我一辈子 → 去钓鱼
- kan（常磐华乃线）：喜欢 → 和锦一起 → 先去说服常磐 → 斯巴达式 → 和常磐一起走 → 我总有一天要独立 → 去钓鱼
- asu（锦亚澄线）：喜欢 → 和锦一起 → 先去挽留锦 → 斯巴达式 → 和常磐一起走 → 我总有一天要独立 → 去钓鱼
- shi（镰仓诗樱线）：喜欢 → 和锦一起 → 先去说服常磐 → 斯巴达式 → 和诗樱学姐一起走 → 去 → 我总有一天要独立 → 去钓鱼

（章节选择可从第 12 章开始覆盖上述早期选项；kan/asu 也可从第 25 章使用较短路径，详见 `docs/hamidashi/STATUS.md`。）

## 覆盖与功能

- **五条路线与五个结局**：共通线 46 章 + 和泉妃爱线 21 章 + 常磐华乃线 20 章 + 锦亚澄线 22 章 + 镰仓诗樱线 20 章，共 129 章、293 节点、32,095 帧正文、34 处选项、21 段记忆回想、93 组/728 项画廊；含广梦普通结局与四线各自结局。
- **阅读布局**：320×180 画面区 + 60 px 对话框；姓名牌在框外；默认 16 px 三行，设置中可切换大字号 20 px 两行；单页不显示页码。
- **画面**：背景/EV/SD/CG 320×180 q38；CG 全幅显示为 320×180 顶部对齐、下方 60 px 保持底栏/黑边；立绘按上屏高度 destcap180，支持最多 5 层同屏。
- **立绘修复版**：body JPEG 4:4:4 直色 + 1 bpp 遮罩（阈值 128）+ 1 px 边缘 color bleed；face 软 alpha（common 3-bit / 路线包 4-bit）+ 预乘双线性 alpha-over；common q77、路线 q90。
- **音频**：8 kHz 单声道 IMA ADPCM；标题曲 76.06 s（306,344 B）与 OP 曲 89.56 s（359,800 B）按上游保留；不收逐句配音。
- **OP**：320×180 q30、2 fps、177 帧、89,690 ms；2 fps 时序 + 提前解码下一帧 + 双条带 DMA；在「CG 与特典 → OP 动画」有独立鉴赏入口；剧情中 `com_24` 第 192 帧触发 OP。
- **字体**：上游 `hamidashi-text.otf` 生成的 16 px / 4 bpp 子集 `air_cjk_16`，3,500 码位、0 缺字；未使用 NotoSansSC 可变字体默认 Thin。
- **界面**：标题、章节选择（5 路线 129 章）、CG 鉴赏、记忆回想（按路线收录）、篇章目录、OP 鉴赏、设置、关于；3 个手动存档 + 1 个自动档、历史回看；闲置 60 s 调暗、300 s 熄屏、1800 s 深睡。
- **跨包存档**：所有包共用 NVS namespace `hamidashi`；存档键按包区分（`c_* / hiy_* / kan_* / asu_* / shi_*`），共享进度键 `prog` 保存 `clear_mask / unlocked_mask / selected_route / handoff`。路线包自身路线不再以 `unlocked_mask` 为门禁，独立可玩；通关仍写 `clear_mask`。

## 三键操作

| 操作 | 阅读中 | 列表 / 菜单 |
| --- | --- | --- |
| OK 短按 | 推进；打字中先全显 | 确认 / 进入 |
| OK 长按 | 打开游戏菜单 | 返回上一级 |
| UP 短按 | 推进 | 光标上移 |
| UP 长按 | 快进，松手停 | — |
| DOWN 短按 | 历史回看 | 光标下移 |
| DOWN 长按 | 开关自动阅读 | — |

## 构建（需要自备上游资源）

本仓库包含移植源码、构建脚本、生成字体与字符列表，但不包含以下生成物：

- `main/air_data/air_pack.bin`（原作剧本、图像、音频、OP 与标题图）
- 发布封面、封面候选、设备/串口日志、NVS/PHY 数据、构建产物

`main/air_data/air_pack.bin` 被 `.gitignore` 排除；缺少时构建会以明确错误停止。按固定提交生成本地上游检出和五个 pack（Python 依赖：Pillow、fontTools、imageio-ffmpeg、numpy）：

```bash
git clone https://github.com/xuanyide01/hamidashi-rw5 build/upstream-hamidashi
git -C build/upstream-hamidashi checkout 2cebcd752e07d57ad9ecbf60b6f19f60814094e2

# common：立绘 q77 / 4:4:4 / face 3-bit
python tools/hamidashi_pack.py --profile s320 --source build/upstream-hamidashi \
  --out build/final5_bleed/common/hamidashi.bin \
  --sprite-q 77 --sprite-subsampling 0 --face-alpha-bits 3 --routes com

# 路线包：立绘 q90 / 4:4:4 / face 4-bit
for r in hiy kan asu shi; do
  python tools/hamidashi_pack.py --profile s320 --source build/upstream-hamidashi \
    --out build/final5_bleed/$r/hamidashi.bin \
    --sprite-q 90 --sprite-subsampling 0 --face-alpha-bits 4 --routes $r
done
```

在已激活的 ESP-IDF 5.5.3 环境下构建单包（`HAMIDASHI_PKG`：common=0、hiy=1、kan=2、asu=3、shi=4）：

```bash
cp build/final5_bleed/common/hamidashi.bin main/air_data/air_pack.bin
idf.py -B build/common -DHAMIDASHI_PKG=0 build
idf.py -B build/common merge-bin -o FoloToy-AI-Passport-full.bin
```

字体生成命令见 `assets/fonts/README.md`；完整 pack 档位、资源统计与版本矩阵见 `docs/hamidashi/PROVENANCE.md`、`docs/hamidashi/STATUS.md`。

## 源码、验证与许可

- 发布源码分支：`release/hamidashi-20261220`（tag `v1.0.0-hamidashi`）；源码归档包含完整源码、脚本、生成字体、文档与测试，不含 pack、封面、日志、NVS。
- 上游移植：https://github.com/xuanyide01/hamidashi-rw5/tree/2cebcd752e07d57ad9ecbf60b6f19f60814094e2
- 构建/宿主/真机验证状态与未验项：`docs/hamidashi/STATUS.md`。
- 来源、许可与权利缺口：`docs/hamidashi/PROVENANCE.md`、`THIRD-PARTY-LICENSES.zip`（随 Release 附件）。
