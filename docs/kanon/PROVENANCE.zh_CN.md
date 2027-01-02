<p align="right"><strong>简体中文</strong> · <a href="PROVENANCE.md">English</a></p>

# Kanon 移植来源与源码闭包

- 上游移植：https://github.com/xuanyide01/kanon-rw5
- 固定上游提交：`d5108e1faa821a69f9bf44d7b0f365fda7dfe5ba`（`main` 与 tag `v0.1.0`；下载的源码归档 `kanon-rw5-main.zip` 27,305,617 字节，SHA-256 `7d8a367b3e3a0a7124393a8faa35549dfa332eb18c0e6728d439a0de0a434a7d`）。
- 上游版本：面向 REDMI Watch 5 的 Vela QuickApp `com.antigravity.kanon.rw5`，版本 0.1.0；上游 README 说明仓库包含阅读器工程源码、资源转换脚本与测试套件，为 Key《Kanon》的非官方完整简体中文移植。
- 上游许可事实：`package.json` 声明 `"license": "MIT"` 且 `"private": true`；上游仓库无单独 LICENSE 文件。其 README 版权声明指出《Kanon》全部剧本、美术、音乐与角色版权归 Visual Arts / Key / Prototype 所有，未授予原作素材再分发许可。
- 原作：Key《Kanon》（1999；Visual Arts / Key / Prototype）。Steam 商店 app `2850310` 元数据列开发商 VISUAL ARTS/Key、发行商 VISUAL ARTS、发行日期 2024-06-19。
- 源字体：上游 `src/common/kanon-text.ttf`（835,376 字节，SHA-256 `6e46b8b8791891395390a9346bed2aad378b1314c59f8abfa630ab8a1c5f2d19`）。名称表记录 `KanonWatchText / Regular` 与版权 `© 2014-2021 Adobe (http://www.adobe.com/), with Reserved Font Name 'Source'.`；上游未附带字体许可文件。

## 上游源码实测（固定检出 `src/common`）

| 分类 | 文件数 | 字节 |
| --- | ---: | ---: |
| 合计 `src/common` | 2,281 | 25,479,854 |
| 图像（`images/`） | 688 | 11,185,342 |
| 剧情分块（`story/`） | 768 | 2,690,564 |
| OP 帧（`opening/`） | 799 | 8,243,996 |
| UI（`ui/`） | 14 | 156,512 |
| 根部公共文件（graph、gallery、opening.js、字体、logo、音频、脚本） | 12 | 3,203,440 |

打包使用的精确统计：1,349 节点、37,547 帧、520,053 字符、330 选项、1,974 条 next 边、79 flags、11 结局；688 张内容图（164 背景 + 142 CG + 380 立绘 + 2 张黑白底）；7 个画廊标签（`other` 为空）、152 组、306 项；799 个 OP cue 关键帧（432×243 / 153,570 ms）；标题曲 127.013 s（1,040,165 B Opus）与 OP 曲 153.580 s（810,552 B Opus）；字体 cmap 2,999 码位 / 3,000 字形。

## 正式资源包（B192 单包）

| 项 | 值 |
| --- | --- |
| 字节 | 6,396,972 |
| SHA-256 | `85ca60d86a1ff7f91be3a3c4c4dde703e78dc94a23b4ae47fb9bd20728688c0d` |
| 场景 | 308 张 192×108 q36 JPEG（164 背景 + 142 CG + 2 黑白底） |
| 立绘 | 380 张按 192×108 坐标缩放 q60 4:4:4 JPEG + 4-bit alpha RLE（全部 soft alpha） |
| 标题/logo | 2 张（192×108 / 108×108 q45） |
| OP | 由 5 fps / 768 cue tick 重采样得 670 张唯一帧（源 799 cue），192×108 q38，153,570 ms |
| 音频 | 2 条 8 kHz 单声道 IMA ADPCM（2048 样本 / 1028 字节块）：标题 510,916 B / 497 块；OP 616,800 B / 600 块 |
| 节点 / 帧 / 选项 / 结局 | 1,349 / 37,547 / 330 / 11 |
| 章节 / 路线 | 24（23 上游 + 1B extras）/ 8 |
| 画廊 | 7 标签 / 152 组 / 306 项；152 条回想（122 正文 + 30 图鉴-only） |
| 字体 | 16 px + 20 px / 4bpp，2,992 码位，缺字 0、空白非空格字形 0；位图 343,940 B + 536,590 B |

## 发布产物与封面

- 最终 full 镜像：8,155,440 B，SHA-256 `7ba823f48e008f2a1b9901333cd980ce259fed2181c6e46b60093ab71438d870`；app 8,089,904 B，SHA-256 `0d816fefff151f22e32efa9b93909df3d9bc4609fc44bc29df37af31b6273507`。
- 官方竖版封面：Steam app `2850310`（`Kanon`）`library_600x900_2x.jpg`（600×900，214,495 字节，SHA-256 `3ddeb1c31d20ad32c5a1752b323f619941e4fafcfabb9a401dbb9bf9bfa50d31`），居中裁切为 600×800（3:4），Lanczos 放大为 900×1200 PNG `cover.png`（1,411,577 字节，SHA-256 `0c71cc9b2608700f90426451fc60691d25c43cb0174287cd96308c5c0e2c0af7`）。版权归 Visual Arts / Key 及原权利方，公开使用前需确认封面许可。
- 发布源码归档由 `git archive` 从 tag `v1.0.0-kanon` 导出，包含移植源码、脚本、生成字体、文档与测试；不包含 `main/air_data/air_pack.bin`（原作素材）、封面、设备日志、NVS 数据与构建产物。
- 本移植代码沿用本仓库 MIT LICENSE；TJpgDec、LVGL、ESP-IDF、Espressif 组件与上游素材遵循各自许可与权利，详见 GitHub Release 的 `THIRD-PARTY-LICENSES.zip`。
