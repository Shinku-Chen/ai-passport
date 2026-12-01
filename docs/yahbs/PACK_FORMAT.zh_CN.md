<p align="right"><strong>简体中文</strong> · <a href="PACK_FORMAT.md">English</a></p>

# 资源包与 VM 契约（YHBS v1）

资源包是小端只读容器，嵌入应用镜像。所有偏移、计数、字符串和目标在启动时校验一次；
VM 不解析 JSON/HTML/JPEG 头，也不读文本文件。

## 头（64 字节）

| 偏移 | 类型 | 字段 |
| --- | --- | --- |
| 0 | 4s | `YHBS` |
| 4 | u16 | 格式版本 = 1 |
| 6 | u16 | 头长度 = 64 |
| 8 | u32 | 总字节数 |
| 12 | u32 | 段数 = 10 |
| 16 | u32 | 指令数 |
| 20 | u32 | 场景数 |
| 24 | u32 | 资源数 |
| 28 | u32 | 字符串字节数 |
| 32 | u32 | 构建号 |
| 36 | u32 | 头之后的 CRC-32（IEEE） |
| 40 | u32 | 源清单 CRC-32 |
| 44 | u32 | flags（0） |
| 48 | 16B | 源清单 SHA-256 前缀 |

CRC 使用 `main/yahbs_pack.c` 的 `yahbs_crc32()`，故意不用 ROM 版本，保证 host 工具与
设备共用同一定义。

## 段

目录项为 `{u32 kind, u32 offset, u32 count, u32 size}`（16 B），偏移为包内绝对偏移，
数据 4 字节对齐。

| kind | 段 | 内容 |
| --- | --- | --- |
| 1 | 字符串 | NUL 分隔 UTF-8，962 个非空串 |
| 2 | 指令 | 每条 24 B，共 1,178 条 |
| 3 | 场景 | 16 B `{name, first, count, label_first}` |
| 4 | 标签 | 12 B `{name, scene, pc}` |
| 5 | 选项 | 16 B `{text, scene, pc, flags}` |
| 6 | 资源 | 64 B，见下 |
| 7 | 媒体 | 条带表/JPEG/alpha/Ogg |
| 8 | 元信息 | 7 个字符串偏移 |
| 9 | CG 表 | 12 B `{asset, name, series}` |
| 10 | 变量 | u32 名称偏移 |

## 指令（24 B）

`{u8 op, u8 flags, u16 源码行, u32 a, u32 b, u32 c, u32 d}`

| op | 名称 | 字段 |
| --- | --- | --- |
| 0 | end | — |
| 1 | say | a=姓名串, b=正文串, c=UTF-8 字节数 |
| 2 | changeBg | a=资源, d=淡入 ms |
| 3 | changeFigure | a=槽 0/1/2, b=资源或 0xFFFFFFFF 清除, d=淡入 ms |
| 4 | bgm | a=资源或 0xFFFFFFFF, c=音量, d=淡入/淡出 ms |
| 5 | playEffect | a=音效资源, b=id 串, c=音量 |
| 6 | 停止效果音 | b=id 串 |
| 7 | intro | a=含 `\|` 的文本, c=0/1/2 小/中/大 |
| 8 | choose | a=首选项, b=数量 |
| 9 | setVar | a=变量 id, b=值串 |
| 10 | jumpLabel | a=目标 pc, b=目标场景, c=条件变量, d=值串 |
| 11 | changeScene | a=目标场景 |
| 12 | unlockCg | a=资源, b=名称, c=系列 |
| 13 | pixi | a=0 停止/init, a=1 雨 |

flags：bit0 `-next`（等淡入完成）、bit1 `-hold`、bit2 `-userForward`、bit3 跳转条件、
bit5 循环音效。`-when` 只编码在 `jumpLabel`；解析器拒绝其他表达式和 `!=`。

`label` 语句不生成指令：标签 pc 解析为非 label 指令下标；场景区间连续且恰好覆盖
整条指令流一次。

## 资源（磁盘 64 B = 44 B 字段 + 20 B 零填充）

`{name_off, data_off, data_len, crc32, w, h, src_w, src_h, anchor_x,
anchor_y, strip_h, strip_count, samples, pre_skip, kind, flags, rate, bitrate}`

kind：1 背景、2 立绘、3 BGM、4 音效、5 CG、6 标题、7 logo、8 原始 RGB565 缩略图。
图像同时记录编码几何（`w/h`）与原始几何（`src_w/h`）；背景按 WebGAL `cover`
从 1536×1024 裁到 320×180（上下各去 80 源行），立绘 120×180，槽位 x=3/100/197。

图像 blob：`u16 0x5453, u8 strip_h, u8 strip_count, u16 w, u16 h`，随后每条 16 B
条带记录 `{u32 颜色偏移, u16 颜色长度, u32 alpha 偏移, u16 alpha 长度, u8 行数,
u8 pad, u16 保留}`。alpha 为 4bit RLE `(count, value)`；颜色为独立 JPEG 条带。
音频为 Ogg Opus，流序号固定以保证资源包可复现。

## 存档记录

NVS 命名空间 `yahbs`，键 `s0..s3`、`auto`。记录含 magic `YSAV`、版本 2、载荷长度、
CRC-32（从 CRC 字段之后起算）、包摘要/构建号、场景/pc/页/页字节锚点、变量、舞台
背景/立绘/BGM/雨、字号、主音量、解锁位图、elapsed ms。载入会重新分页目标 SAY；
页锚点不符或目标越界时，在改动 live VM/舞台之前拒绝。
