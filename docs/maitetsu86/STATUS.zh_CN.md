<p align="right"><strong>简体中文</strong> · <a href="STATUS.md">English</a></p>

# 爱上火车八六线移植状态

## 版本矩阵

| 包 | full SHA-256 | full 字节 | app SHA-256 | app 字节 | pack SHA-256 | pack 字节 |
| --- | --- | ---: | --- | ---: | --- | ---: |
| Part1（第 1–15 章） | bf145531219b3d975fbfa4b31adc40dc07222986b1426a3572002b01d2d78b69 | 8,151,072 | fd259ea5413d5ba44ecf57ca6b519460b4b45ff1b5bf1d15cd39c6670e3fd2f7 | 8,085,536 | 359db28d9b15ef81a8baaca3da3bb410eb3150b16b5ee0377dfbe2e0bbd090c3 | 6,956,884 |
| Part2（第 16–32 章） | 271afc737ad9805637a11d85f9a6f8641bf931f4127b136ae8702bac004ed39c | 8,125,072 | e69f12b99b385659769443afb0da4be15877e2520ab5699cfc6f015332ba7c2c | 8,059,536 | c8eed9243f21435e58bca89ca2788443b624d1f25e97d82532c4f9c942e0705a | 6,930,780 |

两包均使用最终的 `maitetsu-text.otf` Regular 400 16 px / 4 bpp 字体版本。9-nine 字体候选已评估但未采用。

## 构建

- PASS。ESP-IDF 5.5.3，ESP32-C3，8 MB Flash，无 PSRAM；两包固件布局均通过校验（bootloader@0x0、分区表@0x8000、app@0x10000、合并 full 镜像）。
- 分区：NVS `0x9000-0xEFFF`，PHY `0xF000-0xFFFF`，factory app `0x10000-0x7EFFFF`（8,323,072 B）；分区表 SHA-256 `420931e3...`。
- app 余量：Part1 原始 237,536 B / 扣 70 KB logo/UI 预留后 167,536 B；Part2 原始 263,536 B / 扣预留后 193,536 B。
- 静态 DRAM（两包相同）：277,600 / 321,296 B（86.40%），剩余 43,696 B；静态 `.data` 7,728 B、`.bss` 199,384 B。最终固件未打印运行期 heap 与最大连续块。
- 两份冻结 full 的 bootloader 因构建时间戳/镜像摘要不同而不同；各自 21,024 B bootloader 与两份分区表均已校验。

## 宿主验证

- PASS。全量路线宿主走通：Part1 15/15 章、6,357/6,357 段；Part2 17/17 章、8,669/8,669 段。每段均通过 16 px 三行与 20 px 大字号两行的实际字宽分页；0 文本丢失、0 超宽行。
- 字形覆盖：`air_cjk_16` 共 3,005 码位，0 缺字；3,004 个主字形来自 `maitetsu-text.otf`，唯一回退 `U+536B` 来自微软雅黑。UI/源码检查 PASS。
- pack 结构校验：两包均 PASS；app 内嵌 pack 与独立 `pack.bin` 的 SHA-256 一致。
- 发布分支 pack 复现：在 `release/maitetsu86-20261214` 上按文档中的 `tools/maitetsu_pack.py` 命令重新生成两包，精确复现冻结 pack SHA-256（Part1 6,956,884 B；Part2 6,930,780 B）。
- 静态门禁：发布分支 `tools/validate.sh --static` 在无 pack（跳过 pack 依赖测试）和分别放入两份生成 pack（Part1 15/15 章与 Part2 17/17 章宿主路线测试 + CG 几何测试）两种状态下均 PASS。
- SSIM（宿主，基准源图 LANCZOS 320×180）：Part1 背景 0.6997、CG 0.7639、立绘 0.9442；Part2 背景 0.6959、CG 0.7598、立绘 0.9193。

## 真机

- 最终版本：COM5（Part1，`fd259ea5...`，8,085,536 B）与 COM8（Part2，`e69f12b9...`，8,059,536 B）各只做一次 app-only 写入 @0x10000；完整读回一致；分区、NVS、PHY 字节在写入前后未变。
- 有界首启日志均匹配归档 ELF 与 pack 大小，正常到标题页；无 panic、WDT、OOM 或分配失败。NVS `maitetsu:prog`/clear 状态保持；Part1 捕获窗口内 `p1auto` 变化为用户现场按键产生的正常自动存档。
- 用户目视验收（2026-12-14）：新 Regular 400 字体在 COM5 Part1 + COM8 Part2 上原话「清晰，正常」。范围仅限上述两块板该字体的可读性观察，详见 `maitetsu86-font-device-20261214/SUMMARY.md`。
- 最终字体版本只做过 app-only 写入；完整最终 full 镜像未在真机写入或启动。社区网页刷机从 0x0 整包写入，可能替换/清除已有存档与设置。

## 未验项

- 两包最终版本的完整镜像（0x0）真机安装与启动；真机跨包 NVS 衔接（共享命名空间与章节落点目前为代码/包数据验证）。
- 真机大字号排版、存读档掉电、长时 soak、OP 2 fps 真机视听、Part2 6 kHz 音频听感。
- 运行期 free heap 与最大连续块；真机全章节通关。
- 冻结固件的「关于」行与 OP 字幕仍保留早期草稿文案 `OP 2fps 192x108`；实际 pack 内 OP 为 240×135 q20、2 fps。这是纯文案差异，不影响播放数据；为保持冻结镜像未修改。

## 真机验收路径

- Part1：标题 → OK（新的故事）进入第 1 章；下×2 → OK 打开从第 1 章开始的章节选择；下×3 → OK 打开 CG 鉴赏；下×4 → OK 播放 2 fps OP（OK 跳过，自然播完回标题）。
- Part2：标题 → OK（新的故事）进入第 16 章；下×2 → OK 打开首行为第 16 章的章节选择；下×3 → OK 打开 CG 鉴赏；下×4 → OK 播放 OP。
- 阅读：OK/上短按推进；长按上快进、松手停；短按下历史回看；长按下切换自动阅读；长按 OK 打开游戏菜单（继续阅读 / 存档 / 读档 / 历史回看 / CG 鉴赏 / 设置 / 返回标题）。列表用上/下选择、OK 确认，长按 OK 返回。
