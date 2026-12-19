<p align="right"><strong>简体中文</strong> · <a href="PROVENANCE.md">English</a></p>

# 常轨脱离Creative 移植来源与源码边界

- 上游：https://github.com/xuanyide01/hamidashi-rw5
- 固定提交：`2cebcd752e07d57ad9ecbf60b6f19f60814094e2`（v0.1.0）
- 上游许可事实：仓库没有 LICENSE 文件。`package.json` 声明 `"license": "MIT"`，但该元数据不构成原作剧本、图像、音乐、OP、标题图、字体或封面的再分发许可。
- 原作：《常轨脱离Creative》（ハミダシクリエイティブ），版权归 Madosoft（まどそふと）及原权利方。Steam app 1604380 元数据列出的开发者为 madosoft，发行商为 TamaMako gaming、Sekai Project；上游 README 声明这是非官方同人移植，原作权利归 Madosoft 及对应权利方。
- 源字体：上游 `src/common/hamidashi-text.otf`（1,445,312 B，SHA-256 `cd11ad5f516b423ee34ef3736bd6b6297b8eb300f1a4732d0de7d3e61d5ef94d`）；名称表为 `HamidashiWatchText / Regular`、字重 600，版权字段为 “Beijing Founder Electronics Co., Ltd.”；上游 README 称其由 `sourcehansans-medium.otf` 子集化而来。上游未附字体许可文件。

## 上游源文件实测（固定提交 `src/common`）

| 分类 | 文件数 | 字节数 |
| --- | ---: | ---: |
| 图像（`images/`） | 2,249 | 15,669,465 |
| OP 帧（`opening/`） | 435 | 3,854,371 |
| 剧情（`story/`） | 351 | 6,384,133 |
| UI（`ui/`） | 10 | 186,584 |
| 根目录公共文件（字体、音频、logo、graph/脚本） | 12 | 2,452,308 |
| 合计 | 3,057 | 28,546,861 |

## 生产 pack（五包最终构建）

| 包 | 节点 | 帧 | 选项 | 回想 | 画廊组 / 项 | 图像 | chartab / 文本码位 | 说话人 |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| common | 93 | 10,300 | 16 | 0 | 7 / 47 | 1180 | 2,932 / 340,531 | 53 |
| hiy | 52 | 5,464 | 4 | 6 | 22 / 184 | 937 | 2,515 / 192,089 | 35 |
| kan | 50 | 5,638 | 4 | 5 | 21 / 161 | 856 | 2,470 / 191,332 | 23 |
| asu | 56 | 5,888 | 8 | 5 | 21 / 176 | 982 | 2,293 / 159,847 | 16 |
| shi | 42 | 4,805 | 2 | 5 | 22 / 160 | 800 | 2,530 / 156,485 | 33 |

| 包 | pack 字节 | SHA-256 | 编码档位 |
| --- | ---: | --- | --- |
| common | 7,058,836 | `df78a9b55d0d330550e48ffb682a85a9d7d67735b9cd19fab147e6304608d6e4` | 背景/EV/SD/CG 320×180 q38；立绘 destcap180 q77 4:4:4 / face 3-bit；标题 320×180 q45；OP 320×180 q30 2 fps / 177 帧 / 89,690 ms；8 kHz 单声道 IMA ADPCM |
| hiy | 6,533,308 | `1961820f9d25414ebe3a8565e1469d2bb8c88e857f937f455defaae32cc79253` | 同背景/OP/音频；立绘 q90 4:4:4 / face 4-bit |
| kan | 6,150,584 | `bdffb27b95c06180642468f169559aa8850f25e6f0c1a3c1d2cd95568c1e8b79` | 同左 |
| asu | 6,479,836 | `1a98917ee97e9bd6f19e805354c0c2f8877b666e4fee212391057852da1c4fb1` | 同左 |
| shi | 5,975,884 | `34bf0be74987e6dacae2eff3b4f021d223c1285f24dacbb2ea601a6ba7e0ab69` | 同左 |

身体立绘使用 1 bpp 遮罩（阈值 128）+ 1 px 边缘 color bleed 消除黑边；face 使用软 alpha（common 3-bit / 路线包 4-bit）与预乘双线性 alpha-over。标题/OP 音频为 8 kHz 单声道 IMA ADPCM（标题曲 306,344 B / 76.056 s；OP 曲 359,800 B / 89.557 s）。OP 为 177 帧 2 fps（89,690 ms）。五包合计 93 组 / 728 项画廊、21 段回想、293 节点、32,095 帧；生成字体 `air_cjk_16` 为 16 px / 4 bpp、3,500 码位、行高 19、基线 4、0 缺字、0 回退。

## 源码分支包含与排除

包含：

- `main/air` 下的移植实现、`components/bsp` 的原始条带显示交接、`main/main.c`，以及带 `LICENSE.txt` 的 vendored TJpgDec。
- 构建/验证工具：`tools/hamidashi_pack.py`、`tools/hamidashi_font.py`、`tools/gal_font.py`、`tools/hamidashi_analyze.py`、`tools/hamidashi_host_render.py` 与仓库校验脚本。
- 宿主测试：`tests/test_hamidashi_all.c`、`tests/test_hamidashi_op_dma.c`。
- 生成字库与字符清单：`assets/fonts/air_cjk_16.c`、`assets/fonts/air_cjk_symbols.txt`、`main/air/air_font_metrics.h`。
- 文档与发布说明：`docs/hamidashi/`、`assets/fonts/README.md`。

排除：

- `main/air_data/air_pack.bin` 及原作剧本、图像、音频、OP 帧、标题图。
- 发布封面与封面候选图。
- 设备串口/日志、NVS/PHY 转储、构建产物与探索性测量脚本。

## 复现

构建需要固定提交的本地上游检出、Python 包 Pillow / fontTools / imageio-ffmpeg / numpy，以及 ESP-IDF 5.5.3。完整命令见根 README。五包最终 pack 使用 `s320` 档位：common 立绘 `q77/4:4:4/face 3-bit`，hiy/kan/asu/shi 立绘 `q90/4:4:4/face 4-bit`；每包通过 `--routes` 限定本包节点、画廊与回想。固件构建宏为 `HAMIDASHI_PKG=0..4`（common、hiy、kan、asu、shi）。

## 冻结发布绑定

发布分支：`release/hamidashi-20261220`；tag：`v1.0.0-hamidashi`；基线：`origin/main` `c89f6a3fc4bdd48a78f45f83eb3edb0deb4aacf8`。

| 包 | full 字节 / SHA-256 | app 字节 / SHA-256 | pack 字节 / SHA-256 | ELF 字节 / SHA-256 |
| --- | --- | --- | --- | --- |
| common | 8,326,800 / `02c5f681a0d94d5aaad578b6ce1b9647a6b67bfe64e54e83e6de33706cd0414b` | 8,261,264 / `138a45aa9f7d09f9806e6e52b67a96b7dfd32c26478789fd911c2bbb858881d2` | 7,058,836 / `df78a9b55d0d330550e48ffb682a85a9d7d67735b9cd19fab147e6304608d6e4` | 17,981,848 / `fc4f5e95cd381003514e385e1c2e35ed6e2ab191c3738c0860b708ce7c0a050c` |
| hiy | 7,801,472 / `dda64e1d2922f5fc830ee20e7bf9adf0ebd1cad498b0d23a4e5d99227930de8c` | 7,735,936 / `cd2db8cf699821dbbd8d9b5f088253cf66d0258634a668cd9012df1630c6a349` | 6,533,308 / `1961820f9d25414ebe3a8565e1469d2bb8c88e857f937f455defaae32cc79253` | 17,457,968 / `6de82c4deb37086f9e26a4f78af2d0820de6ce2a0007c20d5d771c676c502c0f` |
| kan | 7,418,752 / `46a419cc14e46841a809c62862b037ec603fa06f07e6820a7311323d145a037d` | 7,353,216 / `27c94b8125cada003468ad45b26ff6e32e85605399d0818b36f6e59028ae3096` | 6,150,584 / `bdffb27b95c06180642468f169559aa8850f25e6f0c1a3c1d2cd95568c1e8b79` | 17,072,944 / `f55f34828bd888dd00e77cc59c06fdb8de6492a5bac6a04cf7028f31921f0706` |
| asu | 7,748,000 / `caccaf7ed83442a32d9fc4a9ead1cfbd3d4d9bf063881bcc45c5fbb0aa4d4114` | 7,682,464 / `e09f99a503fb9a4e4ff1c47c2239d5845d40438193937cb2856e69dedafd76b6` | 6,479,836 / `1a98917ee97e9bd6f19e805354c0c2f8877b666e4fee212391057852da1c4fb1` | 17,404,724 / `8d1e85d87b626b34dc9007104a1a77adc161930cef82f140ae0a7691ccedbb34` |
| shi | 7,244,048 / `54919a04b343ba3c3a4cc7b6ba6b905eaf8945931804e0d8908880fb3dfd8533` | 7,178,512 / `c8483fe0bc6586e94bb8df90ca1c2cd9840687df78569df82350a3cda41f732b` | 5,975,884 / `34bf0be74987e6dacae2eff3b4f021d223c1285f24dacbb2ea601a6ba7e0ab69` | 16,900,912 / `3682fe307e4f0dc4bdf141e0127a90fc9ca635b6e9ce0963b7576162723c248a` |

- bootloader（五包相同）：21,024 B，SHA-256 `d445c57032dbe0623572cec363ab33a6102b96005f862118f20af46d1c82315a`。
- 分区表（五包相同）：3,072 B，SHA-256 `420931e3f5af072d899b5357c043fd9f283bf165fc9df6113b6d43d82b48a06d`。
- 布局：bootloader @0x0、分区表 @0x8000、app @0x10000；NVS 0x9000-0xEFFF、PHY 0xF000-0xFFFF、factory app 0x10000-0x7F0000（8,323,072 B）。full 镜像在 0x9000-0xFFFF 区间为 0xFF，因此从 0x0 写入 full 会覆盖 NVS/PHY。
