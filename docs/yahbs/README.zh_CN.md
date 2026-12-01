<p align="right"><strong>简体中文</strong> · <a href="README.md">English</a></p>

# 你的账号已被暂停 — AI Passport 离线移植

目标：FoloToy AI Passport（ESP32-C3，8 MiB Flash，无 PSRAM，ESP-IDF 5.5.3，
320×240 横屏，320×180 画面 + 60 px 正文，UP/DOWN/OK）。

本分支是 <https://gal.bigfatfish.cc/> 简体中文 WebGAL 故事的原生离线阅读器/VM：
不跑浏览器，运行时不上网，也不复用演示菜单。

## 已实现

- 冻结的 6 个场景、两个结局、全部选项、全部被引用的背景/CG、28 张立绘、
  7 首 BGM、雨声/通知音、标题与 logo。
- 有界 C 资源包 + VM，覆盖脚本实际使用的 WebGAL 子集：`choose`、`label`、
  `jumpLabel`（含 `-when` 等值）、`setVar`、`changeScene`、`changeBg`、
  `changeFigure`（左/中/右、清除）、`bgm`（淡入/停止）、`playEffect`
  （单次、`-id` 循环）、`intro`（hold/userForward/large）、`unlockCg`、
  `pixiInit`、`pixiPerform: rain`、`end`。
- 真实 13/16/20 px 中文字体（Noto Sans SC，OFL-1.1）；intro 使用 13/16/20，
  正文按 LVGL 9 的像素 `adv_w` 分页，姓名牌贴在文本框上沿并按文字自适应。
- 有界条带舞台：20 行 JPEG 条带（背景 320×20、立绘 120×20）+ 4-bit RLE alpha；
  刷屏路径不常驻 320×180 RGB565 整帧。
- 源站推导的雨景：前景 50 / 背景 150 个 PIXI 粒子，1 度容器，五个加权源帧，
  前后景分层，8x40 有界图集。
- 源站 intro 时序：每行 1500 ms 延迟、CSS ease-out 淡入、hold/userForward，
  以及“最后一行的旧延迟”点击边界。
- BGM/雨声/效果音三通道，固定点 libopus 解码；Ogg pre-skip、尾部裁剪、循环重启、
  start/stop ACK、写失败上报；sink 契约为 24 kHz/16-bit/单声道。
- 有界输入 FIFO：回调只入队；唯一 owner 在 GUI 锁下按序 drain（LONG 先于
  RELEASE），锁失败保留按键；丢键时停止自动阅读并显示可见故障。
- 标题/开始/继续/读取、长 OK 菜单、阅读记录、4 个手动档 + 自动档、16/20 px 设置、
  音量、CG 鉴赏、音乐鉴赏、关于。
- 版本化存档：magic/版本/长度/CRC、包摘要/构建号、场景、指令索引、页锚点；
  载入失败保持 live 状态不变。
- 未实现能力有具名硬门控。`en/` 与 `zh_TW/` 不移植：显示具名门控，不进入翻译剧本，
  也不静默回退。

## 按键

| 界面 | UP | DOWN | OK | 长 OK |
| --- | --- | --- | --- | --- |
| 标题 | 上一项 | 下一项 | 进入 | — |
| 阅读 | 短按：上一页/上一句；长按：按住快进 | 短按：下一页/下一句；长按：自动阅读 | 下一页/关闭 intro | 菜单 |
| 选项 | 上一项 | 下一项 | 选择 | — |
| 菜单/列表 | 上一项 | 下一项 | 进入 | 返回 |
| 门控 | — | — | 返回 | — |

## 构建

```bash
# 1) 冻结源（见 ../deliveries/yahbs-port-20261126/tools/fetch_source.py）
# 2) 生成资源包（需要 ffmpeg；交付目录使用 imageio-ffmpeg）
python tools/yahbs/build_pack.py --ffmpeg <ffmpeg> --out assets/yahbs/yahbs.pack
python tools/yahbs/verify_pack.py
python tools/yahbs/stage_reference.py build/yahbs.pack build/stage_ref
# 3) 固件
idf.py build
idf.py merge-bin -o build/FoloToy-AI-Passport-full.bin
python tools/verify_firmware.py build
python tools/yahbs/verify_merge.py
```

资源包是生成物，不入库。它包含原作剧本、图像与音频；没有找到再分发许可，
因此资源包和原始站点 bundle 都不进入公开源码分支。交付目录保存精确的冻结包、
哈希与来源清单；仓库内映射与站点哈希见 `provenance/`。

## 当前状态（R13 发布候选）

- Build：R13 PASS（app 4,901,296 B；合并镜像 4,966,832 B；factory 剩余
  3,421,776 B）。本地门禁重建是独立产物，其哈希见发布报告。
- Host：PASS（包/分页/VM 全路径、图像条带、独立舞台参考、真 LVGL PARTIAL
  帧缓冲、真固定点 libopus owner、存档、输入、雨景轨迹/栅格、intro 时序/
  hold/userForward）。宿主计时不等于真机测量。
- Device：COM5 / R13 PARTIAL。用户目视确认正文顶部对齐、长按 UP 快进松手停、
  遇选项停；其余项目不扩大为 PASS。
- 已知未修：切换场景时立绘仍按显示条带自上而下出现，不是整帧原子刷新；
  发布不声称已修复。
- 未验证：本轮音乐、姓名底板、分隔线的真机目视；全部 CG/音乐条目；NVS 掉电；
  长跑 heap/栈；逐句 flush 时序。

精确契约、计数与未决项见 `PACK_FORMAT.zh_CN.md`、`SOURCE_AND_CLOSURE.zh_CN.md`、
`STATUS.zh_CN.md` 与 `provenance/`。
