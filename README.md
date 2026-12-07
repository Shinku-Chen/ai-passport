<p align="right">
  <strong>简体中文</strong> · <a href="README.en_US.md">English</a>
</p>

# 《AIR》· AI Passport 320×240 横屏 GalGame

把 xuanyide01 的 REDMI Watch 5《AIR》中文移植搬到 FoloToy AI Passport：8 MB Flash、无 PSRAM、三键、240×320 面板横屏使用。整包离线，直接按字节读取嵌入 Flash 的资源包，不依赖文件系统、Wi-Fi 或蓝牙。

> **非官方同人移植。** 原作《AIR》剧本、美术、音乐、OP 与封面版权归 Visual Arts / Key / Prototype。当前公开源码不包含原作资源包、生成字体、剧本/图像/音频/封面；公开再分发固件或素材前需要权利方许可。此前其他作品的授权不自动覆盖本作。

## 当前发布候选：v1.0.0-air（E4）

- full：8,336,208 B，SHA-256 1bf122f39eef43c43b9cc8742b5d4a0f58ea74818c10a1a44c65886535174915
- app：8,270,672 B，SHA-256 9377b2cd55a5d2c49d2534bf48d1bad2154d9c162cfcc2eed1f517b5baf1db3a
- ELF：17,878,724 B，SHA-256 fff9f1059b81a94736d7407260666e43d87d39642a7c6e5eef6c4d8322c9800b
- app 分区余量：52,400 B（0.63%）
- 真机：E4 app-only 写入 COM6 并读回启动；用户已目视确认 Dream / Summer / Air / 初空四个路线入口、锁定提示和长按 OK 返回标题。完整镜像与 bootloader 未在 E4 板写入；完整刷写会覆盖设备现有存档与设置。
- 15/15 结局为主机图审计与 C 引擎见证，不是真机逐结局验证。

## 覆盖

- 完整剧本：1,089 节点、49,211 帧、124 个选择节点、266 个选项、26 篇章、15 结局。宿主图审计与 C 引擎见证均确认 15/15 结局可达。
- 全部被引用的背景（131）、CG（164）、OTH 事件画（107）与立绘（495，0.45 存储比例）；151 组 / 295 张 CG 鉴赏。
- 中文对白使用 16 px / 4 bpp 子集字库，3,229 码位、0 缺字。
- 标题曲与 OP 音频（6 kHz 单声道 IMA ADPCM）。OP 动画为 2 fps / 240×135 / q20，305 帧、188.56 s；OP 有独立鉴赏入口，并在 Dream 开场 seen170 第 107 帧触发。
- 标题「新的故事」打开路线列表：Dream 默认开放；Summer 需 Dream 通关；Air 需 Summer 通关；初空需 Air 通关。未解锁路线显示锁定，选择后从该路线入口开始完整新游戏；路线列表保留标题曲，进入正文停止，回标题恢复。
- 3 个手动存档 + 自动档、历史回看、文字速度/自动速度/音量/对话框不透明度、章节解锁与结局记录。

## 画面与音频取舍

- CG 鉴赏/显示为 320×240 全屏 cover（155 张 4:3 原图不裁切，9 张特殊图按 cover 裁切）；正文舞台仍为 320×180 + 60 px 对话框。
- OP 为 240×135 上采样到 320×180 居中 letterbox（上下各 30 px 黑边，不拉伸）。
- 背景 320×180 JPEG q40，CG 全屏 q32，立绘 0.45 倍 / q55，音频 6 kHz。这些是为 8 MB 目标做的明确取舍，不是静默丢失。

## 三键

| 操作 | 阅读中 | 列表 / 选项 |
| --- | --- | --- |
| OK 短按 | 推进；打字中先全显 | 确认 |
| OK 长按 | 打开菜单 | 返回上一级 |
| UP 短按 | 推进 | 光标上移 |
| UP 长按 | 快进，松手停 | — |
| DOWN 短按 | 历史回看 | 光标下移 |
| DOWN 长按 | 开关自动阅读 | — |

空闲 60 s 调暗、300 s 熄屏、1800 s 深睡；任意键唤醒回标题。

## 构建（需要自备上游资源）

本仓库不包含以下生成物：

- main/air_data/air_pack.bin（原作剧本、图像、音乐、OP）
- assets/fonts/air_cjk_16.c 与 air_cjk_symbols.txt（由上游字体生成）

它们被 .gitignore 排除，因为上游资源没有已确认的再分发许可。构建前按固定提交生成：

    git clone https://github.com/xuanyide01/air-rw5 build/upstream-air
    git -C build/upstream-air checkout 537b0f793794421b2c6d0bf260d75f1098ba442f
    python tools/air_pack.py --source build/upstream-air --out main/air_data/air_pack.bin       --manifest build/air_manifest.json --art-quality 40 --sprite-scale 0.45       --sprite-quality 55 --audio-rate 6000 --cg-full-quality 32       --op-fps 2 --op-width 240 --op-height 135 --op-quality 20
    python tools/gal_font.py --font build/upstream-air/src/common/air-text.ttf       --out-dir assets/fonts --pack main/air_data/air_pack.bin
    ./tools/validate.sh

需要已激活的 ESP-IDF 5.5.3。资源生成依赖 Pillow、fontTools、imageio-ffmpeg。

## 刷写

完整合并镜像从 0x0 刷入；会覆盖设备上的应用，并可能清除现有存档与设置：

    python -m esptool --chip esp32c3 -p <PORT> -b 460800 write_flash 0x0       build/FoloToy-AI-Passport-full.bin

app-only 更新写入 0x10000，可保留 NVS/PHY，但不是社区标准安装方式。刷写前先核对端口，不要对未知设备执行。

## 来源与许可事实

- 上游移植：https://github.com/xuanyide01/air-rw5 ，固定提交 537b0f793794421b2c6d0bf260d75f1098ba442f。
- 上游仓库未提供 LICENSE 文件，GitHub 元数据 license 为 null；其代码不能按 MIT 推定。
- 原作《AIR》剧本、美术、音乐、OP、封面权利归 Visual Arts / Key / Prototype。Visual Arts 二次创作指南允许个人非营利同人创作，但将提取/复制原作剧本、图像、音乐等列为禁止的「素材引用物」；AIR 专属公开再分发许可未找到。
- FoloToy AI Passport 社区用户协议要求投稿者拥有相应权利或已取得合法授权；公开固件嵌入原作资源前需要 AIR 权利方许可。
- 本移植代码沿用本仓库根 LICENSE（MIT）。TJpgDec 使用其自带许可（允许使用、修改与再分发，需保留版权声明）。
- 上游 air-text.ttf 未随仓库提供字体许可文件；其 name 表显示 Adobe Source 派生版权。生成的字库不进入公开源码，公开固件再分发前需确认字体许可。
- 公开源码分支：release/air-20261208（待推送）。社区源码按钮应指向该分支。
- 详细来源与资产清单见 docs/air/PROVENANCE.zh_CN.md；构建、宿主、设备与未验项见 docs/air/STATUS.zh_CN.md。
