<p align="right"><a href="README.en_US.md">English</a> · <strong>简体中文</strong></p>

# 你的账号已被暂停 · AI Passport 离线移植

面向 FoloToy AI Passport（ESP32-C3、8 MB Flash、无 PSRAM、ESP-IDF 5.5.3）的简体中文离线阅读器：320×240 横屏、320×180 画面、60 px 正文、UP/DOWN/OK 三键。运行时不联网，不复用演示菜单。

原作：**Your account has been suspended / 你的账号已被暂停**，官方浏览器发布页 <https://gal.bigfatfish.cc/>。站内把它描述为 AI 娘全年龄同人视觉小说。本分支只移植简体中文剧本；站点的繁體中文/English 入口显示具名未移植门控。

> 非官方同人移植。故事、美术、音频和角色权利归原作者/权利方所有。冻结站点与脚本未声明再分发许可证；本仓库未找到作者授权记录，公开再分发前需要权利方确认。此前其他作品的授权不自动覆盖本作。

## 当前内容

- 6 个场景、1,178 条指令、828 条 SAY、4 个 choose（10 个选项）、12 条简体中文路径、两个结局；849 个文本单元与冻结源逐字节一致。
- 21 张背景/CG（含标题）、28 张立绘、7 首 BGM、雨声/通知音、标题 logo；脚本没有 OP、视频、Live2D 或角色语音。
- 有界 C 资源包 + WebGAL 子集 VM；条带 JPEG + 4-bit RLE alpha；不常驻 320×180 RGB565 整帧。
- BGM/雨声/效果音三通道，固定点 libopus，24 kHz/16-bit/单声道 sink；start/stop ACK 与写失败上报。
- Noto Sans SC 13/16/20 px 中文子集；分页按 LVGL 9 像素 adv_w；正文固定顶部起排；姓名底板无边框并按文字伸缩。
- 标题/开始/继续/读取、长 OK 菜单、阅读记录、4 个手动档 + 自动档、16/20 px 设置、音量、CG/音乐鉴赏、关于；版本化 CRC/包身份存档。

## 按键

| 界面 | UP | DOWN | OK | 长 OK |
| --- | --- | --- | --- | --- |
| 标题 | 上一项 | 下一项 | 进入 | — |
| 阅读 | 短按：上一页/上一句；长按：按住快进，松手停 | 短按：下一页/下一句；长按：自动阅读 | 翻页/关闭 intro | 菜单 |
| 选项 | 上一项 | 下一项 | 选择 | — |
| 菜单/列表 | 上一项 | 下一项 | 进入 | 返回 |

快进只跳过可跳过的等待与中间绘制，关键剧情指令仍按顺序执行；遇选项、菜单或结局停止。

## 构建与校验

本地构建需要把冻结资源包放在 `assets/yahbs/yahbs.pack`（3,572,832 B）。该包内含原作剧本、图像与音频；由于没有找到再分发许可，它不进入源码分支，原始站点 bundle 也不随源码分发。来源清单、站点冻结哈希与素材原始链接见 `docs/yahbs/provenance/` 和交付目录的 `source-manifest.json`。

```bash
./tools/validate.sh --static
./tools/validate.sh --firmware
```

需要 ESP-IDF 5.5.3。资源包重建需要 Python/Pillow/ffmpeg，脚本在 `tools/yahbs/`；完整包构建输入与校验见 `docs/yahbs/SOURCE_AND_CLOSURE*.md`。

## 当前状态

- Build：R13 候选 PASS（app 4,901,296 B；full 4,966,832 B；factory 余 3,421,776 B）。
- Host：PASS（12 路径/828 SAY、条带/舞台参考、真 LVGL PARTIAL、真 libopus、存档、输入、雨景、intro）。
- 真机：COM5/R13 用户目视确认正文顶部对齐、长按 UP 快进松手停、遇选项停；未点名项目不扩大为 PASS。
- 已知未修：立绘在切换时仍按显示条带自上而下出现；不是“整帧原子”刷新。该现象已记录，发布不声称已修复。
- 未验证：音乐/姓名底板/分隔线的本轮真机目视、全部 CG/音乐、NVS 掉电、长跑 heap/栈、逐句 flush 时序。

## 来源与发布边界

- 官方发布页：<https://gal.bigfatfish.cc/>（冻结抓取 HTTP 200，时间 2026-11-27）。
- 引擎语义参考：OpenWebGAL/WebGAL，提交 `10e76365491ce09a8fa222bab4b9c9cf3c04b6ed`（MPL-2.0）。
- 字体：Noto Sans SC，SIL OFL 1.1；许可文本见 `assets/fonts/OFL-1.1.txt`。
- 本作源代码分支：`release/yahbs-20261202`；建议 tag：`v1.0.0-yahbs`。
- 官方站点没有给出作者实名/再分发许可；作者身份、授权与原始素材公开再分发范围仍是待确认项。

