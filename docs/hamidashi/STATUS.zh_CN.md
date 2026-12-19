<p align="right"><strong>简体中文</strong> · <a href="STATUS.md">English</a></p>

# 常轨脱离Creative 移植状态

## 版本矩阵（五包最终构建，2026-12-19）

| 包 | full 字节 / SHA-256 | app 字节 / SHA-256 | pack 字节 / SHA-256 | ELF 字节 / SHA-256 |
| --- | --- | --- | --- | --- |
| common | 8,326,800 / `02c5f681a0d94d5aaad578b6ce1b9647a6b67bfe64e54e83e6de33706cd0414b` | 8,261,264 / `138a45aa9f7d09f9806e6e52b67a96b7dfd32c26478789fd911c2bbb858881d2` | 7,058,836 / `df78a9b55d0d330550e48ffb682a85a9d7d67735b9cd19fab147e6304608d6e4` | 17,981,848 / `fc4f5e95cd381003514e385e1c2e35ed6e2ab191c3738c0860b708ce7c0a050c` |
| hiy | 7,801,472 / `dda64e1d2922f5fc830ee20e7bf9adf0ebd1cad498b0d23a4e5d99227930de8c` | 7,735,936 / `cd2db8cf699821dbbd8d9b5f088253cf66d0258634a668cd9012df1630c6a349` | 6,533,308 / `1961820f9d25414ebe3a8565e1469d2bb8c88e857f937f455defaae32cc79253` | 17,457,968 / `6de82c4deb37086f9e26a4f78af2d0820de6ce2a0007c20d5d771c676c502c0f` |
| kan | 7,418,752 / `46a419cc14e46841a809c62862b037ec603fa06f07e6820a7311323d145a037d` | 7,353,216 / `27c94b8125cada003468ad45b26ff6e32e85605399d0818b36f6e59028ae3096` | 6,150,584 / `bdffb27b95c06180642468f169559aa8850f25e6f0c1a3c1d2cd95568c1e8b79` | 17,072,944 / `f55f34828bd888dd00e77cc59c06fdb8de6492a5bac6a04cf7028f31921f0706` |
| asu | 7,748,000 / `caccaf7ed83442a32d9fc4a9ead1cfbd3d4d9bf063881bcc45c5fbb0aa4d4114` | 7,682,464 / `e09f99a503fb9a4e4ff1c47c2239d5845d40438193937cb2856e69dedafd76b6` | 6,479,836 / `1a98917ee97e9bd6f19e805354c0c2f8877b666e4fee212391057852da1c4fb1` | 17,404,724 / `8d1e85d87b626b34dc9007104a1a77adc161930cef82f140ae0a7691ccedbb34` |
| shi | 7,244,048 / `54919a04b343ba3c3a4cc7b6ba6b905eaf8945931804e0d8908880fb3dfd8533` | 7,178,512 / `c8483fe0bc6586e94bb8df90ca1c2cd9840687df78569df82350a3cda41f732b` | 5,975,884 / `34bf0be74987e6dacae2eff3b4f021d223c1285f24dacbb2ea601a6ba7e0ab69` | 16,900,912 / `3682fe307e4f0dc4bdf141e0127a90fc9ca635b6e9ce0963b7576162723c248a` |

- app 余量（相对 8,323,072 B factory）：common 61,808 B；hiy 587,136 B；kan 969,856 B；asu 640,608 B；shi 1,144,560 B。
- bootloader（五包相同）：21,024 B / `d445c57032dbe0623572cec363ab33a6102b96005f862118f20af46d1c82315a`；分区表（五包相同）：3,072 B / `420931e3f5af072d899b5357c043fd9f283bf165fc9df6113b6d43d82b48a06d`。
- 静态 DRAM（common ELF）：`.dram0.data 7,728 B + .dram0.bss 206,920 B = 214,648 B`（OP 修复未改变静态 RAM）。输入任务栈 6,144 B（原 4,096 B）；common 首启实测堆 free=19,752 B / min=13,160 B。

## 构建

- **Build: PASS**（ESP-IDF 5.5.3，ESP32-C3，8 MB Flash，无 PSRAM）。五包共用同一套源码，各自内嵌本包 pack；`tools/verify_firmware.py` 校验布局、full 的 app 段与 app 二进制一致、内嵌 pack 与独立 pack 一致。
- 最终链路：S320 五包构建 -> 立绘黑边修复（common q77 / 路线 q90，JPEG 4:4:4，body 1bpp + 1px bleed，face 3/4-bit 软 alpha）-> OP 结束栈/所有权修复（重绘移到 LVGL 任务 + 6,144 B 输入栈；pack 未变）。

## Host

- 全量路线宿主验证 **PASS**：5/5 结局、34/34 选项、21/21 回想、129/129 章节、93 组 / 728 项画廊、32,095 帧双字号分页、5 层立绘、CG 320×180 顶部对齐、OP 2fps 几何与触发、跨包 handoff、存读档恢复、全部图像探针与 body 1bpp / face 软 alpha 标志。
- OP DMA 宿主测试 **PASS**（帧序、双条带所有权、失败路径、drain/release）；common 实际 pack 177 帧自然结束模拟 **PASS**（frames=177、strips=2,655、decode_failures=0、fault=0、outstanding=0）。
- 三条路线代码走读/真实 pack 宿主复核 **PASS**：common 按 FINAL-REPORT 序列及章节跳转均命中正确 handoff，优先级 hiy->kan->asu->shi 不串线；hiy/kan/asu 包读取共享 prog、检查 unlocked_mask、入口为 hiy_01/kan_01/asu_01，正常模式均可到本线结局；章节/回想/画廊均仅本线。
- 字体覆盖：3,500 码位，0 缺字，0 回退；由上游 `hamidashi-text.otf` 生成的 16 px / 4 bpp 子集。

## 真机

- COM5 仅做 app-only @0x10000 写入（未写 full @0x0，未写 boot/table/NVS/PHY，未整擦）：
  - common edge-fix 版：完整读回匹配；30s 首启 ELF/pack 匹配、无 panic/WDT/OOM；用户目视原话「黑边没了，清晰正常」。
  - shi 路线包：完整读回匹配；30s 首启匹配 shi ELF（pkg=4）；NVS `unlocked_mask=0x0010` 保留；用户目视原话「解锁显示和正文正常」。
  - common OP 修复版（最终）：完整读回匹配；30s 首启 ELF fc4f5e95c… / pkg=0 / pack 7,058,836 B；用户重播串口捕获 OP finished (natural) -> OP finish input_hwm=3008，无 panic/重启；用户目视原话「正常回到列表，没重启」。
- 当前 COM5 运行最终 common app，NVS 保留 shi 解锁位（0x0010）；hiy/kan/asu 仅代码/宿主验证，未刷写。
- 完整镜像 full @0x0 未在真机写入，完整安装及 NVS 影响仍属未验项。

## 未验项

- hiy / kan / asu 真机解锁显示与正文、真机通关/clear_mask、存读档掉电、跨包换刷真机复验、大字号真机、长时 soak、OP 音画长时观感。
- 完整镜像 @0x0 真机安装/启动；full 镜像在 0x9000-0xFFFF 区间为 0xFF，整包写入会覆盖 NVS/PHY 并可能清空进度和存档。
- 长时运行期 heap/最大连续块（common 首启 free=19,752 B / min=13,160 B 已测）。

## 验收路径

- common：标题 -> OK「新的故事」进入 `com_01`；DOWN×2 -> OK 打开 46 章章节选择；DOWN×3 -> OK 打开「CG 与特典」（7 组 47 张 CG、OP 鉴赏、篇章目录、返回）。在 com_45 达成路线选择后短 OK 回标题。
- 路线包：共享 prog 已置位时标题显示「<路线> · 已解锁」；OK「新的故事」从本线节点 0 入口开始（`hiy_01` / `kan_01` / `asu_01` / `shi_01`）；章节选择只列本线章节（hiy 21 / kan 20 / asu 22 / shi 20）；「CG 与特典」只列本线回想与画廊。
