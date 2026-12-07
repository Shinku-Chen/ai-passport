<p align="right"><strong>简体中文</strong> · <a href="PROVENANCE.md">English</a></p>

# AIR 移植来源与源码闭合

- 上游：https://github.com/xuanyide01/air-rw5
- 固定提交：537b0f793794421b2c6d0bf260d75f1098ba442f
- 审计时上游默认分支：main（仓库体积 26,459 KiB）
- 上游许可：仓库没有 LICENSE 文件，GitHub license 元数据为 null。
- 原作：AIR（Visual Arts / Key / Prototype）。上游 README 明确剧本、美术、音乐与角色权利归 Visual Arts / Key / Prototype。

## 从 Git 树实测的上游资源规模

| 分组 | 文件数 | 字节 | 唯一 blob | 唯一字节 |
| --- | ---: | ---: | ---: | ---: |
| 美术（images/） | 915 | 12,400,522 | 913 | 12,378,480 |
| 剧本（story/） | 809 | 5,114,980 | 795 | 5,103,853 |
| OP 帧（opening/） | 760 | 7,296,715 | 738 | 7,192,462 |
| 字体（air-text.ttf） | 1 | 916,432 | 1 | 916,432 |
| 标题曲 | 1 | 1,220,727 | 1 | 1,220,727 |
| OP 音频 | 1 | 921,836 | 1 | 921,836 |
| OP 时间轴 | 1 | 11,615 | 1 | 11,615 |
| 鉴赏索引 | 1 | 17,615 | 1 | 17,615 |
| UI 与应用资源 | 39 | 414,290 | 39 | 414,290 |
| 其他应用文件 | 9 | 82,084 | 9 | 82,084 |
| 资源总量 | 2,537 | 28,396,816 | 2,499 | 28,259,394 |

以上是 Git blob 长度，不是生产 pack 体积；生产 pack 使用下面的 E4 档。

## E4 生产 pack

- 大小：7,135,836 B
- SHA-256：767b088a8f0deddb20e52d34afedd73b7502355c7dcaa849a3e622279adccc33
- 节点 1,089；帧 49,211；图片状态 2,799；边 1,592；选项 266；flags 143；篇章 26；结局 15
- 鉴赏 151 组 / 295 项；图像 1,218；文本码位 676,092；音频 1,095,848 B
- OP：305 帧、188,560 ms、2 fps、240×135、q20、596,873 B
- 档位：背景 q40，立绘 0.45 / q55，音频 6 kHz，CG 全屏 q32，OP 2 fps

## 公开源码分支排除的内容

- main/air_data/air_pack.bin
- assets/fonts/air_cjk_16.c
- assets/fonts/air_cjk_symbols.txt
- 任何原作 AIR 剧本、图像、音频、OP、标题美术或封面文件
- 构建产物、串口记录、设备记录、凭据与个人数据

本分支不收录上游代码。C 阅读器、pack 构建器与测试为本移植自有实现；TJpgDec 按其自带许可收录。

## 复现

构建需要本地检出上述上游提交，以及 Pillow、fontTools、imageio-ffmpeg。命令见根 README。生成的 pack 与字库已被 Git 忽略。

## 冻结发布绑定

- full：8,336,208 B，SHA-256 1bf122f39eef43c43b9cc8742b5d4a0f58ea74818c10a1a44c65886535174915
- app：8,270,672 B，SHA-256 9377b2cd55a5d2c49d2534bf48d1bad2154d9c162cfcc2eed1f517b5baf1db3a
- ELF：17,878,724 B，SHA-256 fff9f1059b81a94736d7407260666e43d87d39642a7c6e5eef6c4d8322c9800b
- ELF 构建版本：c89f6a3f-dirty（基于 origin/main c89f6a3f 的脏工作树）
- 发布准备分支：release/air-20261208；tag：v1.0.0-air
