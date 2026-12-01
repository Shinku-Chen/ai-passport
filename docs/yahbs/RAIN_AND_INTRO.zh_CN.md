<p align="right"><a href="RAIN_AND_INTRO.md">English</a> · <strong>简体中文</strong></p>

# 源语义雨景与 intro（R6）

本文记录 YAHBS 移植实际采用的 WebGAL/PIXI 输入。目标是 ESP32-C3、8 MiB
Flash、无 PSRAM、320x180 阅读舞台；源游戏为 https://gal.bigfatfish.cc/ 的
简体中文故事，站点文件冻结在交付目录 source/site。

## 冻结证据

    index.js 1,567,770 53aa6a9420802cd7f21b41e19f433b7d49e7faf7e7380af87cd1214792994323
    initRegister.js 6,183 ac7cf1f6912a1c7c6ee78ac7d829bcedf6af178f2db9e86e1e67dfbfb8ef63a0
    index.css 47,833 ea9ea5a2be73a70eb62a83976394862149755450ca84d20870d76b6192299cb7
    rain-Bd8ZRQ7x.png 37,390 e0935c5335c65986437f2c2e0e7c7cdc3c6bd1e603edf6acf6bf8d232331bb4a
    index.html 20,980 eed7256bac049a79ec938b8b17298a2f86c55c71a2c592a762e45201e3ada3b9

源包中的雨注册：

    F("rain", {
      fg: () => O("rain-foreground-ticker", "foreground", 30, 50, .4, 1),
      bg: () => O("rain-background-ticker", "background", 20, 150, .3, 1)
    });

O 的参数顺序是 (tickerKey, layer, speed, count, baseScale, angle)。因此前景
数量 50、速度 30 源像素/秒、基础缩放 0.4；背景 150、速度 20、基础缩放 0.3；
角度都是 1。PIXI 的 angle 是度（rotation 才是弧度），所以实际倾斜 1 度而不是
1 弧度。

## 源雨与设备映射

- 源舞台 2560x1440；纹理 640x640 RGBA = 5 个 128x640 帧，权重
  10:5:2:2:1；源 alpha 最大 134/255。
- 初始粒子：scale = baseScale * random(.5..1)；
  alpha = random(.5..1)；vy = random(.8..1.2) * speed；
  x 随机，y 随机覆盖容器。
- 帧先按权重选择；每 tick 只更新 y += vy*delta；当
  y - spriteHeight/2 > containerHeight 时重生，y = -random*50 - 高度，
  重新抽帧/缩放/alpha/vy。
- 层序：背景效果 z=1，人物 z=2，前景效果 z=3；背景雨在人物下，前景雨在
  人物上。
- pixiPerform:rain 启动；pixiInit 卸载。雨声仍由
  playEffect:rain.mp3 -id=rain 和 playEffect:none -id=rain 独立控制。

源舞台正好是阅读舞台的 8 倍。1 度容器为 323.09 x 185.55 设备像素。设备保留
源中心、枢轴、局部坐标、50/150 数量、速度除以 8、缩放/alpha 分布、五档帧
与重生规则。源随机流不可见，因此固定种子 0x59484253、16 ms 步进；
tools/yahbs/rain_reference.py 独立生成 t=0/1000/3000/6000 ms 轨迹，
tests/yahbs/rain_test.c 逐字段比较全部 800 行。

渲染仍在现有 20 行条带缓冲内，不保留整帧 RGB565；源 alpha 降采样为 8x40
atlas（tools/yahbs/rain_atlas.py、main/yahbs_rain_frames.c）。这是采样近似，
不宣称与 PIXI GPU 双线性逐像素等价。

## Intro 源与设备映射

index.css 的 #root 是 2560x1440、font-size:160%；body 默认 16 px 时基准
25.6 px。small 280% = 71.68 源像素（1/8 为 8.96）；medium 350% = 89.6
（11.2）；large 420% = 107.52（13.44）。设备 13/16/20 px 是可读性映射，
不是逐像素等价。源字体 resource-hao/WebgalUI 不在冻结资产中，移植使用现有
Noto Sans SC 13/16/20 子集并记录限制。

源 perform：delayTime 默认 1500 ms；按未转义 | 分行；第 i 行 delay=1500*i；
.fadeIn 为 0->1、1.5 s ease-out；阻塞到 1000+1500*lineCount。hold 在计时后
保留；userForward 把 delay 设为 99999999 并强制 hold，第一次交互把所有 delay
置 0，第二次卸载。

普通/hold 交互检查的是旧的最后一行 delay：为 0 立即卸载；否则从剩余 b 减
1500 ms 并安排结束。因此三行 hold 立即连点需要三次；普通三行 intro 可在两次
点击后的调整计时结束。R6 状态机按这个边界实现，不把“delay 全为 0”误当立即
卸载。

App 每行一个 LVGL label 以实现独立 opacity，使用 CSS ease-out 的 1/32 采样
表、全屏黑底白字。为 CJK 可读性保留 296 px 阅读宽度和 22 px 顶部 inset，
因此不声称源 3em/4em 内边距逐像素一致。

## 验证

    CC=<gcc> REFS=<stage_ref> ./tools/yahbs/host_tests.sh

Host gate 包含 reader 闭包、441 条带、真实 LVGL 9 PARTIAL、固定点 libopus、
save、input、800 行雨轨迹和 intro alpha/delay/hold/userForward。
build/audit-r6-20261127 到达真实源 start intro：750 ms 时 line0=175、
line1=0；随后应用雨景并验证 app framebuffer 变化、50/150、active tick 推进
和 stop。

