# 《爱上火车 Last Run!!》八六线 · AI Passport 320×240 横屏 GalGame

<p align="right">
  <strong>简体中文</strong> · <a href="README.en_US.md">English</a>
</p>

把 xuanyide01 的 REDMI Watch 5《爱上火车 Last Run!!》八六线中文双部移植搬到 FoloToy AI Passport：8 MB Flash、无 PSRAM、三键、240×320 面板横屏使用。整包离线，按字节读取内嵌 Flash 的资源包，不依赖文件系统、Wi-Fi 或蓝牙。

> **非官方同人移植。** 原作《爱上火车 Last Run!!》剧本、美术、音乐、OP 与封面版权归 Lose / HIKARI FIELD。当前公开源码不包含原作资源包（`main/air_data/air_pack.bin`）、封面、设备日志和 NVS 数据；公开再分发固件、嵌入的原作素材或封面需要权利方许可。此前其他作品的授权不自动覆盖本作。

## 当前发布候选：v1.0.0-maitetsu86（两包）

| 包 | 章节 | 段落 | pack | app | full | ELF |
| --- | --- | ---: | ---: | ---: | ---: | ---: |
| Part 1 | 第 1–15 章 | 6,357 | 6,956,884 B | 8,085,536 B | 8,151,072 B | 17,771,388 B |
| Part 2 | 第 16–32 章 | 8,669 | 6,930,780 B | 8,059,536 B | 8,125,072 B | 17,747,024 B |

- Part 1 full SHA-256：`bf145531219b3d975fbfa4b31adc40dc07222986b1426a3572002b01d2d78b69`
- Part 1 app SHA-256：`fd259ea5413d5ba44ecf57ca6b519460b4b45ff1b5bf1d15cd39c6670e3fd2f7`
- Part 1 pack SHA-256：`359db28d9b15ef81a8baaca3da3bb410eb3150b16b5ee0377dfbe2e0bbd090c3`
- Part 2 full SHA-256：`271afc737ad9805637a11d85f9a6f8641bf931f4127b136ae8702bac004ed39c`
- Part 2 app SHA-256：`e69f12b99b385659769443afb0da4be15877e2520ab5699cfc6f015332ba7c2c`
- Part 2 pack SHA-256：`c8eed9243f21435e58bca89ca2788443b624d1f25e97d82532c4f9c942e0705a`
- app 余量（扣 70 KB logo/UI 预留后）：Part 1 167,536 B；Part 2 193,536 B。
- 最终版真机只做过 app-only 写入 @0x10000（COM5 Part 1 / COM8 Part 2）；完整镜像 @0x0 未在真机写入。整包安装会替换设备上的应用，并可能清除已有存档与设置。

## 覆盖与功能

- 完整两包：Part 1 第 1–15 章 6,357 段；Part 2 第 16–32 章 8,669 段。两包合计 32 章 15,026 段，均含章节选择。
- 中文对白使用上游 `maitetsu-text.otf` Regular 400 生成的 16 px / 4 bpp 子集字库（3,005 码位，0 缺字；唯一回退 `U+536B 卫` 来自微软雅黑）。正文默认三行，设置里可切换大字号两行。
- 320×180 画面区 + 60 px 对话框，姓名牌位于框外；CG 320×180 顶部对齐、下方 60 px 保持底栏；OP 以 16:9 居中显示。
- 标题曲《回忆的结晶》循环播放；OP 曲与 2 fps / 240×135 / q20 OP 动画（240 帧、121.95 s）保留，标题菜单提供独立 OP 鉴赏。
- 标题菜单：新的故事 / 继续游戏 / 章节选择 / CG 鉴赏 / OP 鉴赏 / 设置 / 关于。CG 鉴赏 Part 1 为 27 组 279 张、Part 2 为 28 组 242 张。
- 3 个手动存档 + 1 个自动档、历史回看、文字速度 / 自动速度 / 音量 / 对话框不透明度 / 大字号设置。
- 两包使用同一个 NVS 命名空间与共享进度键；Part 1 存档槽为 `p1s0..p1s2/p1auto`，Part 2 为 `p2s0..p2s2/p2auto`。换包后章节选择分别落在第 1 章 / 第 16 章；实际跨包 NVS 读回仍需真机验证。

## 画面与音频档位

| 项目 | Part 1 | Part 2 |
| --- | --- | --- |
| 背景 | 192×108 q24 | 192×108 q18 |
| CG | 240×135 q22 | 240×135 q22 |
| 立绘 | destcap180 q55 | destcap108 q48 |
| 音频 | 单声道 IMA ADPCM 8 kHz | 单声道 IMA ADPCM 6 kHz |
| OP | 240×135 q20，2 fps，240 帧 / 121.95 s | 同左 |

以上是为 8 MB 目标与两包形态做的明确取舍，不是静默丢失。

## 三键

| 操作 | 阅读中 | 列表 / 菜单 |
| --- | --- | --- |
| OK 短按 | 推进；打字中先全显 | 确认 / 进入 |
| OK 长按 | 打开游戏菜单 | 返回上一级 |
| UP 短按 | 推进 | 光标上移 |
| UP 长按 | 快进，松手停 | — |
| DOWN 短按 | 历史回看 | 光标下移 |
| DOWN 长按 | 开关自动阅读 | — |

闲置 60 s 调暗、300 s 熄屏、1800 s 深睡；任意键唤醒回标题。

## 构建（需要自备上游资源）

本仓库包含移植源码、构建脚本、生成字体与字符列表，但不包含以下生成物：

- `main/air_data/air_pack.bin`（原作剧本、图像、音频、OP 与标题图）
- 封面、设备/串口日志、NVS 数据、构建产物

`main/air_data/air_pack.bin` 被 `.gitignore` 排除；缺少时构建会以明确错误停止。按固定提交生成两个 pack：

```bash
git clone https://github.com/xuanyide01/maitetsu86-rw5 build/upstream-maitetsu
git -C build/upstream-maitetsu checkout 1a015a22ccf70fc94c1b6dece62bae93073deb0e

python tools/maitetsu_pack.py --part part1-route --profile t192q45_op240 \
  --out-dir build/packs/part1 --bg-w 192 --bg-h 108 --bg-q 24 \
  --cg-w 240 --cg-h 135 --cg-q 22 --sprite-mode destcap --sprite-h 180 --sprite-q 55 \
  --audio-rate 8000 --op-fps 2

python tools/maitetsu_pack.py --part part2-after --profile t192q33_op240 \
  --out-dir build/packs/part2 --bg-w 192 --bg-h 108 --bg-q 18 \
  --cg-w 240 --cg-h 135 --cg-q 22 --sprite-mode destcap --sprite-h 108 --sprite-q 48 \
  --audio-rate 6000 --op-fps 2
```

生成路径为 `build/packs/part1/t192q45_op240/maitetsu_part1-route.bin` 与 `build/packs/part2/t192q33_op240/maitetsu_part2-after.bin`。在已激活的 ESP-IDF 5.5.3 环境下分别构建两包：

```bash
# Part 1
cp build/packs/part1/t192q45_op240/maitetsu_part1-route.bin main/air_data/air_pack.bin
idf.py -B build-part1 -DMAITETSU_PART=1 build
idf.py -B build-part1 merge-bin -o FoloToy-AI-Passport-full.bin

# Part 2
cp build/packs/part2/t192q33_op240/maitetsu_part2-after.bin main/air_data/air_pack.bin
idf.py -B build-part2 -DMAITETSU_PART=2 build
idf.py -B build-part2 merge-bin -o FoloToy-AI-Passport-full.bin
```

`merge-bin` 的输出位于 `build-partN/FoloToy-AI-Passport-full.bin`。资源生成依赖 Pillow、fontTools 与 imageio-ffmpeg；静态门禁为 `./tools/validate.sh --static`（没有 pack 时跳过 pack 依赖的宿主路线测试）。字体重生成见 `assets/fonts/README.zh_CN.md`。

## 刷写

完整合并镜像从 0x0 刷入；会替换设备上的应用，并可能清除现有存档与设置。建议先安装 Part 1，再安装 Part 2：

```bash
python -m esptool --chip esp32c3 -p <PORT> -b 460800 write_flash 0x0 \
  FoloToy-AI-Passport-full.bin
```

app-only 更新写入 0x10000，可保留 NVS/PHY，但不是社区标准安装方式。刷写前先核对端口，不要对未知设备执行。

## 来源、字体与许可事实

- 上游移植：https://github.com/xuanyide01/maitetsu86-rw5 ，固定提交 `1a015a22ccf70fc94c1b6dece62bae93073deb0e`（v0.1.3）。
- 上游仓库没有 LICENSE 文件（GitHub 元数据 license 为 null）；`package.json` 虽有 `"license": "MIT"` 字段，但不能据此推定原作剧本、图像、音频、OP 或字体的再分发许可。
- 原作版权归 Lose / HIKARI FIELD。FoloToy AI Passport 社区用户协议要求投稿者拥有相应权利或已取得合法授权；公开固件与社区投稿前需确认权利方许可。
- 官方竖版封面来自 Steam `Maitetsu:Last Run!!`（app 1434480）商店图，版权归 Lose / HIKARI FIELD；公开使用前需确认封面许可。
- 生成字体 `air_cjk_16.c` 派生自上游 `maitetsu-text.otf`（字体名 Maitetsu86WatchText Regular，名称表版权 © 2014–2021 Adobe，上游无字体许可文件）；已随源码分支提供，若权利未确认可用 `tools/maitetsu_font.py` 在本地重建或移除。唯一回退字 `U+536B 卫` 来自本机微软雅黑，未随仓库分发。
- 本移植代码沿用本仓库根 LICENSE（MIT）。TJpgDec 使用其自带许可（允许使用、修改与再分发，需保留版权声明）；ESP-IDF、LVGL 与上游组件遵循各自许可。
- 本项目与 Lose、HIKARI FIELD、xuanyide01 无隶属或背书关系。
