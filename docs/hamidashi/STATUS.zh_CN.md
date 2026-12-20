<p align="right"><strong>简体中文</strong> · <a href="STATUS.md">English</a></p>

# 常轨脱离Creative 移植状态

## 版本矩阵（2026-12-20：路线包独立可玩更新）

| 包 | full 字节 / SHA-256 | app 字节 / SHA-256 | pack 字节 / SHA-256 | ELF 字节 / SHA-256 |
| --- | --- | --- | --- | --- |
| common | 8,326,800 / `02c5f681a0d94d5aaad578b6ce1b9647a6b67bfe64e54e83e6de33706cd0414b` | 8,261,264 / `138a45aa9f7d09f9806e6e52b67a96b7dfd32c26478789fd911c2bbb858881d2` | 7,058,836 / `df78a9b55d0d330550e48ffb682a85a9d7d67735b9cd19fab147e6304608d6e4` | 17,981,848 / `fc4f5e95cd381003514e385e1c2e35ed6e2ab191c3738c0860b708ce7c0a050c` |
| hiy | 7,801,504 / `cc34b36d54241b2c0f685f3e6db1ba3ddfdd99ed0ac5c647036ab1521c384d4c` | 7,735,968 / `8ba69673eff440a995e835c3e256ba9ad4db925cbea1936e22611709d12fffa2` | 6,533,308 / `1961820f9d25414ebe3a8565e1469d2bb8c88e857f937f455defaae32cc79253` | 17,459,668 / `6ca18b4d7eeb3692dcee8c6bd041272ae714fd8d05b368336eb83439e1d17f06` |
| kan | 7,418,784 / `ab98fe73b65345381a28dac46a9dd8fabadf564712773be77fe79b4141140068` | 7,353,248 / `26a9e791d49413d32bb8de7ed3ae7ad580c3a5e3a495e5b98e11c3359284791d` | 6,150,584 / `bdffb27b95c06180642468f169559aa8850f25e6f0c1a3c1d2cd95568c1e8b79` | 17,074,644 / `7a9658650427357a32fda7f68ad3d8810bb1c9cd5be9c8baf37725c0bc13f88e` |
| asu | 7,748,032 / `c58cba4f66bff5a1351430b9fad215249c6642672517f2942a971836130ed7b8` | 7,682,496 / `1d773b745fc8cc1794d474c83765d74e1111927a3b02079f9f7d37f1c3683d51` | 6,479,836 / `1a98917ee97e9bd6f19e805354c0c2f8877b666e4fee212391057852da1c4fb1` | 17,406,420 / `f6c89386592e17d8ff3edc32d33ebb5b1be9398f95122ea1ce030b6a3f7ea721` |
| shi | 7,244,080 / `da6c01a554da0fbd09221838f15fcdac507008ad4d180dced7f16764823c5035` | 7,178,544 / `9487e65066feb7a6ec83bfc44bad9e7b970c4ace915fdd8a877dc84e38c8f314` | 5,975,884 / `34bf0be74987e6dacae2eff3b4f021d223c1285f24dacbb2ea601a6ba7e0ab69` | 16,902,612 / `eaff27e834a5b1c207253c2dc37158b3b690dd91a2da978c3bc4931452413256` |

- common 保持 2026-12-19 冻结构建不变；本次只重建四条路线包。app 余量（相对 8,323,072 B factory）：common 61,808 B；hiy 587,104 B；kan 969,824 B；asu 640,576 B；shi 1,144,528 B。
- common 与旧构建 bootloader 21,024 B / `d445c57032dbe0623572cec363ab33a6102b96005f862118f20af46d1c82315a`；四条独立路线包 full 使用本次构建 bootloader 21,024 B / `ea072402ac0536eae96c42b8c3090999b33e93d1e21dd702fe83046909f694ae`（同一 IDF 版本与配置，仅构建时间戳/校验不同）。五包分区表相同：3,072 B / `420931e3f5af072d899b5357c043fd9f283bf165fc9df6113b6d43d82b48a06d`。
- 静态 DRAM（common ELF）：`.dram0.data 7,728 B + .dram0.bss 206,920 B = 214,648 B`（路线独立更新未改静态 RAM）。输入任务栈 6,144 B；common 首启实测堆 free=19,752 B / min=13,160 B。
- 对修改后源码重建 common 做代码一致性核对（未发布该次构建）：与冻结 common app 仅 72 字节 app descriptor（日期/时间/ELF SHA 与尾部摘要）不同，其余 8,261,192 字节完全一致；因此 common 附件继续使用冻结件。

## 构建

- **Build: PASS**（ESP-IDF 5.5.3，ESP32-C3，8 MB Flash，无 PSRAM）。common 保持冻结构建；hiy / kan / asu / shi 由同一套新源码以 `HAMIDASHI_PKG=1..4` 重建 app/full/ELF；`tools/verify_firmware.py` 校验布局、full 的 app 段与 app 二进制一致、内嵌 pack 与独立 pack 一致；四包 pack SHA-256 与冻结值逐字节相同。
- 独立路线改动：`main/air/air_route_policy.h` 定义路线可玩规则；路线包编译分支中，本包自身路线始终可玩（不再检查 `unlocked_mask`），common 编译分支保持原版判定与 handoff 解锁代码不变。`air_app.c` 中标题状态、`start_new_game`、`continue_game`、章节选择列表与进入检查均按该规则处理；共享 `prog`（`clear_mask/unlocked_mask/selected_route/handoff`）读写逻辑不变。
- 最终链路：S320 五包构建 -> 立绘黑边修复（common q77 / 路线 q90，JPEG 4:4:4，body 1bpp + 1px bleed，face 3/4-bit 软 alpha）-> OP 结束栈/所有权修复 -> 路线包独立可玩更新（仅 engine/app 判定与测试；pack 未变）。

## Host

- 全量路线宿主验证 **PASS**：5/5 结局、34/34 选项、21/21 回想、129/129 章节、93 组 / 728 项画廊、32,095 帧双字号分页、5 层立绘、CG 320×180 顶部对齐、OP 2fps 几何与触发、跨包 handoff、存读档恢复、全部图像探针与 body 1bpp / face 软 alpha 标志。
- OP DMA 宿主测试 **PASS**（帧序、双条带所有权、失败路径、drain/release）；common 实际 pack 177 帧自然结束模拟 **PASS**（frames=177、strips=2,655、decode_failures=0、fault=0、outstanding=0）。
- 路线策略单测 **`test_hamidashi_route_policy` PASS**：common 包保持原版门禁（route 1–4 需 `unlocked_mask` 或 `clear_mask` 位）；路线包 1–4 自身路线在 prog 全零时恒可玩；其他路线仍按共享记录与是否安装判定。
- 真实 `air_app.c` 宿主测试 **`test_hamidashi_route_app`（pkg=1..4）PASS**：prog 全零（`unlocked_mask=0`、`clear_mask=0`、`selected_route=0`、`handoff=0`）时，标题显示「<路线> · 可游玩」；(a) OK「新的故事」从本线入口节点开始；(b) 「继续游戏」无自动档时从本线入口开始；(c) 章节选择本线可进入、其它路线显示「需切换路线包」；(d) 正常模式从入口一路推进到本线结局（hiy 10,748 / kan 10,728 / asu 11,009 / shi 9,320 次按键），结局写入 `clear_mask`（0x0002 / 0x0004 / 0x0008 / 0x0010），`unlocked_mask` 保持 0x0000，回标题显示「已通关」。
- 全量 pack 测试 **`test_hamidashi_all` PASS**：新增「standalone zero-prog route」小节，四路线包在 prog 全零下入口→结局全部 PASS；5/5 结局、129/129 章节、21/21 回想、34/34 选项、画廊 93/728 全部通过；common handoff 1/1/1/1 不变。
- 字体覆盖：3,500 码位，0 缺字，0 回退；由上游 `hamidashi-text.otf` 生成的 16 px / 4 bpp 子集。
- 静态门禁（`tools/validate.sh --static`，release 分支含上述测试）：PASS；证据见交付目录 `evidence/static-gate-release-branch.log`。

## 真机

- 以下真机记录均为 2026-12-18 至 2026-12-20 早先的「解锁门禁」构建；本次独立路线更新**未改设备、未刷机、未开串口**，新四包仅做离线构建与宿主验证。
- COM5 仅做 app-only @0x10000 写入（未写 full @0x0，未写 boot/table/NVS/PHY，未整擦）：
  - common edge-fix 版：完整读回匹配；30s 首启 ELF/pack 匹配、无 panic/WDT/OOM；用户目视原话「黑边没了，清晰正常」。
  - shi 路线包（旧解锁门禁版 c8483fe0…）：完整读回匹配；30s 首启匹配 shi ELF（pkg=4）；NVS `unlocked_mask=0x0010` 保留；用户目视原话「解锁显示和正文正常」。
  - common OP 修复版（最终，仍为当前发布件）：完整读回匹配；30s 首启 ELF fc4f5e95c… / pkg=0 / pack 7,058,836 B；用户重播串口捕获 OP finished (natural) -> OP finish input_hwm=3008，无 panic/重启；用户目视原话「正常回到列表，没重启」。
- 当前 COM5 运行最终 common app，NVS 保留 shi 解锁位（0x0010）；hiy/kan/asu 与本次重建的四条独立路线包均未刷写。
- 完整镜像 full @0x0 未在真机写入，完整安装及 NVS 影响仍属未验项。

## 未验项

- 本次重建的四条独立路线包（app/full/ELF）均未做真机启动、标题「可游玩」显示、章节选择、入口→结局或存档测试；需后续真机验收。
- 真机存读档掉电、跨包换刷真机复验、大字号真机、长时 soak、OP 音画长时观感。
- 完整镜像 @0x0 真机安装/启动；full 镜像在 0x9000-0xFFFF 区间为 0xFF，整包写入会覆盖 NVS/PHY 并可能清空共享进度、解锁记录和存档（路线包本身仍可直接游玩）。
- 长时运行期 heap/最大连续块（common 首启 free=19,752 B / min=13,160 B 已测）。

## 验收路径

- common：标题 -> OK「新的故事」进入 `com_01`；DOWN×2 -> OK 打开 46 章章节选择；DOWN×3 -> OK 打开「CG 与特典」（7 组 47 张 CG、OP 鉴赏、篇章目录、返回）。在 com_45 达成路线选择后短 OK 回标题。
- 路线包（独立可玩）：prog 全零时标题显示「<路线> · 可游玩」；OK「新的故事」从本线节点 0 入口开始（`hiy_01` / `kan_01` / `asu_01` / `shi_01`）；「继续游戏」在无自动档时同样从入口开始；「章节选择」本线章节显示「可进入」，其它路线显示「需切换路线包」；「CG 与特典」只列本线回想与画廊；通关后回标题显示「<路线> · 已通关」并写入共享 `clear_mask`。
