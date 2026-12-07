<p align="right"><strong>简体中文</strong> · <a href="STATUS.md">English</a></p>

# AIR 移植状态

## 版本矩阵

| 候选 | full SHA-256 | full 字节 | app SHA-256 | app 字节 | 设备范围 |
| --- | --- | ---: | --- | ---: | --- |
| E2 | 5cfa715099410d90084e5103291eca1e341fc1a9d492a634795c45455b02714a | 8,335,504 | dcb65fee3293a0aa2d0e1ba97ee7ac328eae283551befe6091454f33491bc27b | 8,269,968 | 整包写入 PASS；用户目视 PASS：标题/按键、CG 全屏/颜色、OP 停标题曲并起 OP 音乐、2 fps OP、回标题恢复标题曲。 |
| E3 | e664ac7c738b2cad6b3d92c9e190fcd481eccfcd0716546452583e5ce4c29306 | 8,335,504 | 47f2e76f701dfd5e0e113504680ca46073702d3dce07c87a4a0321746bfa02ff | 8,269,968 | 整包写入与首启 PASS；立绘 mask stride 修复的用户目视未记录。该修复已带入 E4。 |
| E4 | 1bf122f39eef43c43b9cc8742b5d4a0f58ea74818c10a1a44c65886535174915 | 8,336,208 | 9377b2cd55a5d2c49d2534bf48d1bad2154d9c162cfcc2eed1f517b5baf1db3a | 8,270,672 | app-only 写入 0x10000、读回与首启 PASS；用户菜单验收 PASS：四个路线入口、锁定提示、长按 OK 返回。未在 E4 板写 full/bootloader。 |

## 构建

- PASS。E4 源码标准固件门禁：app 8,270,672 B；merged full 8,336,208 B；verify/archive 1bf122f39eef43c43b9cc8742b5d4a0f58ea74818c10a1a44c65886535174915。
- 静态 RAM：DRAM 261,144 / 321,296（81.28%），.bss 183,912，.data 7,340。
- full 段布局：bootloader @0x0（21,024 B）、partition @0x8000（3,072 B）、app @0x10000（8,270,672 B）。full 内是 E4 重建的 bootloader 45d9c929...；E4 板只写 app，因此板上 bootloader 仍为旧版本。
- app 分区余量：52,400 B（0.63%）。

## 宿主

- PASS。静态门禁：440 个文本文件，仓库检查与宿主测试通过。
- 路线解锁矩阵：unlock_flag 0/1/2/3/4 × clear 0..15；PASS。
- 四个路线入口：Dream/Summer/Air/初空 entry 节点、首帧、章节标题、节点 ID 与 OP 帧唯一性；PASS。
- 15/15 结局：宿主图审计与 C 引擎见证；PASS。不是真机逐结局走通。
- pack/engine、mask stride、音频切换/停止/恢复、存档快照、节点 ID 抽查、字形覆盖（152 个 UI 码位）与 actionlint；PASS。
- 路线入口并集：1,001/1,089 节点；章节选择并集 1,010/1,089；79 个上游不可达节点不变。

## 设备

- E4 COM6 / MAC 4c:11:ae:30:b9:78：唯一一次 app-only 写入 0x10000，Hash verified，完整读回 SHA 与冻结 app 一致；写前写后 partition/NVS/PHY 字节不变。有界首启捕获：ELF fff9f1059...、pack 7,135,836 B、LVGL 320×240，无 NO_MEM/panic/WDT/额外复位。
- E4 用户菜单验收（2026-12-08）：四个路线入口可见、锁定提示正常、长按 OK 返回标题。原话「四个入口、锁定提示和返回都正常」。
- E2 的设备验收记录对应 E2 构建；E3 有刷写/首启证据，但没有立绘修复的用户目视记录。

## 未验证

- 在 E4 板进入各路线正文；靠实际通关解锁；NVS 存读档掉电；长时 soak；6 kHz 音质；ES8311 6 kHz/MCLK 告警的长期影响。
- 在 E4 板整包安装与整包首启；full 的 bootloader/partition 未写入。完整刷写可能清除现有存档与设置。
- 真机逐结局通关。
