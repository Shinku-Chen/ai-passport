<p align="right">
  <strong>简体中文</strong> · <a href="README.md">English</a>
</p>

# 《青鸟 / AOI TORI》阅读器移植

本分支把《アオイトリ / AOI TORI》移植到 AI Passport（ESP32-C3、8 MB Flash、
无 PSRAM），做成横屏离线阅读器。

## 来源与署名

- 上游转换工程：<https://github.com/xuanyide01/aoitori-rw5>
- 固定提交：`cdc3c51878b221c16c8699143e751d2913393d3f`
- 上游是 REDMI Watch 5 快应用的非官方移植；本移植同样非官方，与 Purple software
  及上游作者没有隶属关系。
- 原作文字、美术、音乐与 OP 的权利归各自权利方所有。本仓库不授予任何再分发许可。
  内容包由使用者提供的固定上游快照在本地生成；生成包与媒体不进入源码提交。
- 没有编造原作 PC 内容；只使用固定快照中已有的剧情节点、选项、进度标记、鉴赏数据
  与音画素材。

## 提供的能力

- 上游 100 个剧情节点、184 个分片、46,987 句正文、4 个选择项全部保留；
  24,959 句保留逐句姓名。
- 美术完整 320x180；对白面板固定 y=180..239。
- 小字 3 完整行 / 大字 2 完整行，使用生成的 CJK 字体真实度量分页，不按字符数估算。
- 立绘按本源 `@sp` 的 x/y/w/h 与 `sprite-meta` 的 fx/fy/fw/fh 组合；逐像素 4bit
  alpha 与调色板/颜色索引无关。保留源舞台自己的裁切，不额外裁头或改比例。
- 存读档（3 个手动位）、Continue/自动进度、历史、字号、显示速度、自动速度、
  CG 鉴赏、章节试读、音乐鉴赏与独立 OP 鉴赏入口。试读不写进度、不授通关。
- 三首完整源曲与 417 帧 OP。普通鉴赏浏览静音；明确播放音乐与 OP 时有声音。
- OP 只在 320x180 视频区域渲染；跳过与自然结束都回到同一鉴赏行，不写 VM/NVS 进度。

## 布局与按键

```
y   0..179   320x180 美术（完整舞台，不额外加黑带）
y 158..179   按名字长度收缩的姓名条（在图片上、正文框外）
y 180..239   羽毛主题对白面板
```

| 键 | 短按 | 长按 |
| --- | --- | --- |
| OK | 完成当前页，或翻页/句 | 阅读菜单 / 返回 |
| UP | 推进 | 按住快进 |
| DOWN | 推进 | 开关自动阅读 |

快进在每个控制 tick 最多推进一句；RELEASE 先于 held tick 处理，松手不会补一次短按。
选择、OP、结局与故障都会停止快进。任意键先退出自动阅读。

## 构建

需要 ESP-IDF 5.5.3、带 Pillow 的 Python 3，以及固定上游快照。内容包不提交。

```bash
python tools/aoitori_pack.py \
  --source /path/to/aoitori-rw5-cdc3c51878b221c16c8699143e751d2913393d3f/src/common \
  --out build-pack/aoitori.pack \
  --report build-pack/aoitori-report.json \
  --audio-dir build-pack/audio \
  --ffmpeg /path/to/ffmpeg \
  --art-width 256 --art-height 144 --art-quality 9 \
  --op-width 256 --op-height 144 --op-quality 11 \
  --title-width 160 --title-height 180 --title-quality 12 \
  --sprite-quality 14 --face-quality 18 --audio-bitrate 13

python tools/gal_font.py --font /path/to/aoitori-text.otf \
  --pack build-pack/aoitori.pack --source-root main/aoitori \
  --out-dir assets/fonts --line-16 18 --line-20 24

python -m esptool --chip esp32c3 merge_bin \
  -o build/FoloToy-AI-Passport-full.bin \
  --flash_mode dio --flash_freq 80m --flash_size 8MB \
  0x0 build/bootloader/bootloader.bin \
  0x8000 build/partition_table/partition-table.bin \
  0x10000 build/FoloToy-AI-Passport.bin \
  0x1b0000 build/aoitori-pack.bin
```

factory 分区为 0x1a0000 字节（代码 + 两套压缩 4bpp 中文字体）；`assets` 数据分区
从 0x1b0000 起、大小 0x650000，放 AOTPK001 内容包。

## 包格式一段话

`AOTPK001` 是小端分段文件：32 字节头、24 字节段目录、版本/长度/CRC 校验；正文以
UTF-16LE 存储，只在字符串边界切块。图片只存熵流 + 共享的 JPEG APP/DQT/SOF/SOS
段 + 池化 DHT；设备用有界虚拟流把段喂给 TJpgDec，不在 RAM 里重建整张 JPEG。立绘
alpha 是独立的逐像素 4bit 数据，用 raw deflate 压缩。Opus 曲目保存完整 60ms 包、
pre-skip 与精确可播放样本数。

## 验证

生产 reader 同时跑宿主全量走查：

```bash
cc -std=c11 -Wall -Wextra -Werror -Imain/aoitori \
  tests/aoitori_reader_test.c main/aoitori/aoitori_pack.c \
  main/aoitori/aoitori_text.c main/aoitori/miniz_tinfl.c \
  -o /tmp/aoitori_reader_test
/tmp/aoitori_reader_test build-pack/aoitori.pack
```

它会遍历每一帧，检查正文非空、两种字号分页、全部视觉/立绘引用、图片/alpha/OP
CRC 与音频包范围。真机状态见下方“发布状态”；当前只是部分验收，不代表完整路线或全部内容。

有生成包时，static 门还会运行 `tools/aoitori_host_check.py` 与
`tools/aoitori_audio_check.py`。Windows 上前者通过 Python `ziglang` 构建真实 PE32
LVGL/TJpgDec 帧缓冲，使用生产 16 KiB 池：6,506 个实际解码字形逐像素对照；按真实
字宽遍历 46,987 句；2,546 张 JPEG／3,200 组立绘合成对独立源像素映射。其它本机平台
用原生指针与按比例池做功能检查，不把它当作 32 位 RAM 证据。后者用 GCC、GNU ar/ld、
pthread、生产音频任务和内置 Opus，检查完整曲目样本数、起停／切轨／重放、初始化在途
取消、工作区归还，以及写入／格式／停止超时故障。

加固修复包括 MCU 漏画与边缘、压缩字体 RLE、整数字宽单位、所选档位／菜单高亮、
小尺寸设置／解锁数据读取、启动 GUI 锁与音频顺序，以及 OP 故障优先级。媒体字节不变。
关闭未使用的 LVGL 默认主题，应用样式仍显式设置。音频栈由不足的 6 KiB 改为 12 KiB；
原位 Opus 解码器有界借用 26,000 字节文字／透明度工作区，阅读必须等解码器归还确认
再解压，透明度一直持有工作区到合成完成。`app_main` 启动后返回，空闲／睡眠策略由
输入 owner 执行，从而释放 8 KiB 启动栈。目标端只打印有界 heap／最大连续块／栈摘要。
实际真机峰值内存、任务 high-water、声音连续性与睡眠唤醒仍未逐项验收，详见下方“发布状态”。

## 发布状态（2026-12-02）

发布标签：`v1.0.0-aoitori`，分支 `release/aoitori-20261202`。发布候选是冻结的完整镜像
`d150c87a2789113d7e8681d7e2e924e0745e4869a51adbc4e6f5cf24a9ce57b3`
（8,295,976 字节），应用
`7766a58c8c08064b2782fa7d1a7f419ed598cb78c422e284ac0d1d00210c44a5`，
q9 素材包 `95e9aa60b11aaffb100a3873ba50533268a755aaac40a637bb4fc51e00befe0f`，
分区表 `f75524f6e6d526a82bb8af5426c6ee20dd18988a63955f5a5dc06172ff0e446b`。

青鸟测试板上的设备证据：

- 已写入 q9 完整镜像并应用单刷。用户反馈回想返回与总体使用正常（“青鸟正常”）；这是
  总体目视观察，不是逐槽位或逐 CG 的清单。
- 回想预览存档保护已在宿主用修复前复现验证：回想预览 -> 菜单 -> 存档会覆盖手动
  槽 0；修复后在预览时禁用存档入口，并在写槽前再次检查预览标记。正常剧情存档仍通过。
- 完整 OP 已在真机自然播完；用户反馈“完整播完，声音和返回正常”。串口记录 121.457 秒、
  5,830,530/5,830,530 样本、2,025 个包，无 panic。417 帧是宿主覆盖，不是设备帧计数。
  跳过测试仍未验证。
- q10 对照：同一张 `ev_mr12_01a` 用户反馈“感觉都一样”；q9 保留为基准，q10 不采用。

OPEN：q9 完整镜像写入后的首次冷启动在 `aoi_audio` 的 `silk_decode_frame` 触发
`ETS_ASSIST_DEBUG` 栈保护中断；捕获的 SP 位于打印边界之内，随后 5/5 次复位均干净。
目前尚未证明是真实溢出还是边界/误报。

未验收：完整四线真机路线、全部 CG/结局、30 分钟真机休眠/唤醒、目标端堆峰值/最大连续块，
以及 NVS 掉电原子性。

Assisted-by: Cindy (https://cindy.app)
