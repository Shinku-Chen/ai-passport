<p align="right"><strong>简体中文</strong> · <a href="SOURCE_AND_CLOSURE.md">English</a></p>

# 源冻结、闭包与容量

## 冻结输入

`source/source-manifest.json` 记录每个下载文件的 URL、HTTP 状态、类型、字节数与
SHA-256；`source/raw/` 保存原始字节，`tools/fetch_source.py` 可复跑。六个脚本与
Lead 交接中的哈希全部一致。

| 组 | 文件 | 字节 |
| --- | ---: | ---: |
| `game/scene/*.txt` | 6 | 57,226 |
| `game/background/*.webp`（20 张场景/CG + 标题） | 21 | 6,196,530 |
| `game/figure/**/*.webp` | 28 | 6,290,494 |
| `game/bgm/*.mp3` | 7 | 11,345,291 |
| `game/vocal/*.mp3`（rain、notify） | 2 | 509,082 |
| `game/background/logo.webp` | 1 | 18,856 |
| `game/config.txt` | 1 | 231 |
| **合计** | **66** | **24,417,710** |

引擎证据：OpenWebGAL/WebGAL 提交 `10e76365491ce09a8fa222bab4b9c9cf3c04b6ed`。
`playEffect` 经 `fileType.vocal` 解析到 `game/vocal/`；标题/logo 经
`fileType.background` 解析到 `game/background/`。这些是实际 HTTP 200 的路径；
`pixiInit` 会卸载全部 pixi 演出，所以第二章第二个 `pixiInit` 停止雨景，雨声在
`playEffect:none -id=rain` 停止。

## 文本/VM 闭包

- 6 场景、1,178 条指令、14 个标签、4 个 choose（10 个选项）、828 条 SAY、
  21 条 intro，共 849 个文本单元。
- 12 条简体中文路径（3 泳装 × 2 夜晚 × 2 结局）；6 条到 `good_end`、6 条到
  `bad_end`；828 条 SAY 全部可达。
- 每条 SAY/INTRO 与冻结源行逐字节一致（独立提取器 + C 资源包校验）；849 个单元在
  16/20 px 下重拼无缺字、无丢字节。
- `start` 开头的语言选择保留：简体中文可选；`繁體中文`/`English` 显示具名
  “未移植”门控，不进入 `zh_TW/` 或 `en/`。

## 资源闭包

21 张背景/CG（含标题）+ 28 张立绘 + 7 首 BGM + 2 个音效 + 12 张 CG 缩略图 +
logo = 71 个资源。冻结脚本引用的内容没有省略；这些场景没有 OP/视频/Live2D 引用。

## 编码档位（实测，不是最终美术决定）

| 档位 | JPEG | Opus | 包字节 | 可见像素 PSNR 均值 | 说明 |
| --- | --- | --- | ---: | ---: | --- |
| lean | q78 | 24 kbps | 2,845,252 | 28.69 dB | 最小，振铃更明显 |
| std（交付） | q85 | 32 kbps | 3,572,832 | 29.90 dB | 默认候选 |
| high | q92 | 48 kbps | 5,013,784 | 31.65 dB | 仍可放入 8 MiB 镜像 |

立绘只在 alpha>8 的像素上计分（4bit alpha 平均误差 0.52/15）；背景/CG 与 Pillow
`cover` 参考比较。音频为 24 kHz 单声道；源音乐为 160 kbps 立体声 MP3。high 档 app
约 6.22 MB（非包 app 1,209,280 B + 5,013,784 B），小于 8,323,072 B factory 分区；
任何档位都无需删内容。

## Flash / RAM 账

- 包 3,572,832 B；R13 app 4,901,296 B；R13 合并镜像 4,966,832 B；factory
  8,323,072 B，剩余 3,421,776 B。
- 链接器 DRAM 估算：已用 164,430 B、空闲 156,866 B（`idf.py size`，**不是**真机
  高水位）。
- 静态数字之外的运行时开销：I2S TX/RX DMA ≈5.8 KB、LVGL 任务栈 7 KB、音频任务栈
  16 KB、最多 3 个 Opus 解码器各 17,828 B（BGM+雨+音效重叠时 53.5 KB）、NVS/按键/
  堆开销。最坏音频重叠约需 80 KB 堆；解码器分配失败会上报音频故障，不会假播放。
- 舞台保留 32.8 KB 条带 scratch，图像解码器 19.3 KB scratch；没有 115,200 B 整帧
  常驻。

## 许可/署名

故事与美术 © 原作者；站点未声明许可证。资源包仅为用户要求的本地移植提供。引擎语义
参考 OpenWebGAL/WebGAL（MPL-2.0）。字体子集由 Noto Sans SC 生成，SIL OFL 1.1，
许可文本在 `assets/fonts/OFL-1.1.txt`。

## 发布来源（2026-12-02）

官方浏览器发布页：https://gal.bigfatfish.cc/（2026-11-27 冻结 HTTP 200）。
标题图与元数据使用的正式名称：中文《你的账号已被暂停》，英文
Your account has been suspended。页面描述为 AI 娘全年龄同人视觉小说；标题图脚注声明
登场 AI 娘均为拟人化角色、与现实公司无关。

页面没有给出作者真名、联系方式、再分发许可证或源码仓库。冻结站点、脚本、交付树和本
仓库均未找到作者授权记录。其他作品已有的批准不自动覆盖本作。故事、21 张背景/CG、
28 张立绘、7 首 BGM 与 2 个效果（66 个源文件，24,417,710 B）权利归各自权利方。
固件镜像内嵌了生成资源包，因此公开再分发固件也会再分发这些原始素材；发布前需与权利方
确认。

冻结站点 bundle：5 个文件，1,680,156 B；index.css、index.html、index.js、
initRegister.js、rain-Bd8ZRQ7x.png 的 SHA-256 见 provenance/site-manifest.json。
bundle 仅保留在交付目录供审计，不进入源码分支。

引擎语义参考 OpenWebGAL/WebGAL 提交 10e76365491ce09a8fa222bab4b9c9cf3c04b6ed
（MPL-2.0）；本固件未 vendor WebGAL 源码。字体子集由 Noto Sans SC 生成，
SIL OFL 1.1，许可文本在 assets/fonts/OFL-1.1.txt。

已找到的官方封面素材：https://gal.bigfatfish.cc/og.jpg（1200x630，176,999 B）、
https://gal.bigfatfish.cc/game/background/title.webp（2560x1440，320,532 B，
SHA-256 84dcf64d410fec8b4edeed0ca293297ce4ed605fd213fc3993b59252d90a722a）。
https://gal.bigfatfish.cc/game/background/logo.webp 是 2560x1440 的标语卡（18,856 B）。
未找到官方竖版 3:4 封面。社区封面候选把官方标题图放在 1200x1600 画布上留边；
不伪造截图，不加入新角色。

## 许可/署名

故事与美术 © 原作者；站点未声明许可证明，也未给出作者身份。资源包仅为用户要求的
本地移植提供。引擎语义参考 OpenWebGAL/WebGAL（MPL-2.0）。字体子集由 Noto Sans SC
生成，SIL OFL 1.1，许可文本在 assets/fonts/OFL-1.1.txt。第三方组件许可汇总在发布
的 THIRD-PARTY-LICENSES.zip。
