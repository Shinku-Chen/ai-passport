<p align="right"><strong>简体中文</strong> · <a href="STATUS.md">English</a></p>

# 状态与证据（R13 发布候选，2026-12-02）

本文是滚动证据日志。下方 R1-R8 条目保留当时的结论；顶部摘要与哈希描述
当前 R13 候选及本轮发布准备。

| 项 | 结果 |
| --- | --- |
| 源冻结 | 完成（R1 source manifest + R6 site bundle：5 文件，1,680,156 B，SHA-256） |
| 资源包构建/校验 | PASS（3,572,832 B、71 资源、1,178 指令、849 文本单元逐字节一致） |
| 字体覆盖 | PASS（1,203 码位；13/16/20 px 表 0 缺字/0 空字形） |
| Host tests | PASS（见下） |
| 固件构建 | PASS（R13 app 4,901,296 B；factory 余 3,421,776 B） |
| 合并 + 切片核对 | PASS（R13 4,966,832 B；app/bootloader/分区表切片逐字节一致） |
| Device tests | **PARTIAL**（COM5/R13：三项用户目视 PASS；见 R13 节；其余 NOT RUN） |

## 冻结产物与哈希

| 产物 | 字节 | SHA-256 |
| --- | ---: | --- |
| pack | 3,572,832 | `205cb7cb7f5f3a2e84462268943bf3613afaf21bc2aeaf816be18e5b5015d925` |
| app | 4,901,296 | `b851e110835c80263ac6bd8b9e9d87df0b2c54f01dc6fb509fc31062abff2a93` |
| 合并镜像 | 4,966,832 | `d5a3e8999b802898fb95ce29d2c06815e5eb5dbae44224fc693fc166ca4b3b6c` |
| bootloader | 21,024 | 4325b8aa429925ace2149eb1a85b0ce427a49e683f3649f1829e59d512943c84 |
| 分区表 | 3,072 | `420931e3f5af072d899b5357c043fd9f283bf165fc9df6113b6d43d82b48a06d` |

证据：交付目录 audit-r13-20261129（R13_REPORT.zh_CN.md、DEVICE-R13-COM5-RECORD.zh_CN.md、
firmware-identity-r13.json、layout-r13.log、reader-r13.log、timing-r13.log）；
发布门禁与精确镜像日志见发布目录。更早的 R1-R8 证据仍在 build/r6-* 与
build/capsule-*。

## Host tests（运行真实实现，不是给被测单元打桩）

1. `reader_test`：真实包加载；849 文本单元 13/16/20 px 重拼、行宽 ≤308；12 条选择
   路径；828/828 SAY 可达；6/6 结局；存档往返含 20 px 与篡改页锚点拒绝。
2. `stage_test`：真 TJpgDec + 包内条带；49 个图像资源/441 条带全验证；与独立
   Pillow 参考比整幅（PSNR 36.43/35.16/37.05/34.77 dB）、子 ROI 精确、重复生成
   一致、坏候选被拒且 live 舞台不变、坏 alpha 被拒。
3. `lvgl_stage_test`：**真 LVGL 9 PARTIAL 绘制缓冲**。整幅 320×180 flush；局部
   invalidate 只重绘该矩形；姓名牌矩形在舞台上方的像素被保留。
4. `audio_test`：**真固定点 libopus**（解码器 17,828 B）+ 真 Ogg owner + BGM/雨/
   音效并发、start/stop ACK、24 kHz/16bit/单声道 sink 契约、非静音、无削波；注入
   I2S 写失败会以 ERROR/fault 上报。
5. `save_test`：版本/长度/CRC、包摘要、非法 pc、擦除、设置、CG 解锁持久化。
6. `input_test`：FIFO 顺序（LONG 先于 RELEASE）、溢出/丢 RELEASE 诊断、未释放掩码。
7. rain_test: fixed-seed 50/150 trace at 0/1000/3000/6000 ms, 800 exact rows, bounded raster and inactive negative control.
8. intro_test: CSS ease-out alpha, 1500 ms line delay, 1000+1500*lines blocking, hold/userForward, old-last-delay click edge.

`tools/yahbs/check_font.py`：生成的 LVGL 表按 `(adv_w+8)>>4` 转像素后与 Pillow
advance 比较，1,203 字形 × 13/16/20 px 全部 0 误差。

## 实现取舍/缺口

- Rain: frozen PIXI 50/150 particles and one-degree container; the 8x40 atlas is a documented sampling approximation; audio rain/stop commands are preserved.
- Intro: source line delay, ease-out, blocking, hold/userForward and 13/16/20 px; source font and 4em padding are not reproduced.
- 长按 UP 快进、长按 DOWN 自动阅读、短按 UP/DOWN 翻页/上一句、音量是阅读器 UI 增项；剧情状态仍以 VM 为准。
- `en/`、`zh_TW/` 是门控，不是翻译。
- 检查到的脚本没有 OP、语音、Live2D 或视频。
- 阅读记录是 64 条内存环形；存档恢复位置/页/变量/舞台，但不恢复历史。
- 音乐鉴赏经环境声通道试听；本作没有 `unlockBgm` 指令，因此列出全部 7 首。

## 未执行

未开 COM、未刷写/擦除、未 Git 提交/推送/合并、未发布/投稿，未新建其他 Worker。
真机按键时序、面板旋转/镜像方向、面板刷新延迟、codec 实际出声、NVS 掉电、长跑堆水位仍为
**Unverified**，在另行授权前必须继续记为 NOT RUN。
## R2 Lead 审查修复

| 发现 | R2 结果 |
| --- | --- |
| F1 失败读档改变舞台 | PASS：候选舞台先 `yahbs_stage_validate`，音频批全部 ACK 后才提交；坏类别/队列满/真实 sink 失败均保持 stage、generation、VM、正文和 NVS 不变。 |
| F2 音频未 ACK 就提交正文 | PASS：VM 停在 `YAHBS_VM_AUDIO_WAIT`，请求带通道/资产绑定的 token；正文、历史、unlock、自动存档只在真实 owner ACK 后发布。解码/格式/写失败、超时、外代覆盖都在原命令失败，保留旧 live。 |
| F3 输入 loss 在派键之后 | PASS：拿锁后、每次 dispatch 之间、tick 前检查 sticky loss；锁存后丢弃不完整批次并停 tick；锁失败时保留队列/loss/RELEASE。 |
| F4 首次标题没有 BGM | PASS：首次标题、回标题、鉴赏/音乐返回都通过同一 owner 请求 `title.mp3`；起播失败可见。 |

R2 同时跑通成功路径：`load-success` 只在批次 ACK 后提交，目标背景变为 live。日志见
`lead-review-r2-20261127/app-pending-start.log`、`app-load-pending.log`、
`app-load-success.log`、`app-overflow.log`、`app-title-audio.log`、`bad-kind.log`、
`queue-full.log`、`reader.log`、`stage.log`、`save.log`、`input.log`、`lvgl-stage.log`。

R2 证据为 `build/capsule-r2/`（810 个文件，含生产/工具/测试实际字节、真实
`sdkconfig`、`dependencies.lock`、第三方许可、目标 `.su` 和 `SHA256SUMS`）。
R1 胶囊与失败日志保留在 `build/capsule/`、`lead-review-r1-20261127/` 不变。

内存账（含目标 `.su` 与阶段/静态估算）见 [`MEMORY_ACCOUNTING.zh_CN.md`](MEMORY_ACCOUNTING.zh_CN.md)。

## R3 音频代际/取消修复

- A1 **PASS**：`apply_cmd` 在 owner 锁内先发布新 token、清掉旧 ACK，再创建解码器；
  `chan_open` 在新解码器存在后才发布 STARTING。阻塞 `opus_decoder_create` 时
  `req_poll=0`，不提交正文/历史/NVS，新 sink 写为 0；旧 start ACK 不可能配新 token。
- A2 **PASS**：`yahbs_audio_cancel` 按 token 记录取消，不依赖普通队列余量；
  `apply_cmd` 拒绝已取消的排队命令，audio task 在填充/写之前取消已应用 token。
  队列满 + 5s 读档超时后释放 sink，旧 daily 继续，放弃的 airport+title 候选不会
  迟到起播；恢复入队失败写进 gate reason，不冒充回滚成功。
- 证据：`lead-audit-r3-20261127/app-stale-start-ack.log`、
  `app-timeout-queue-full.log`，以及原 F1–F4/pending-start/load-pending/
  load-success/positive/bad-kind/queue-full/overflow 日志，均 rc0。
- `MEMORY_ACCOUNTING` 已更正：483/131 是源码编译单元，不是 UI 对象；UI 对象/heap
  为 OPEN。动态分配按 `xQueueCreate`、`xTaskCreate`、`opus_decoder_create`、
  LVGL draw/UI、I2S/codec 句柄、NVS 分列。I2S 初始化立体声 TX+RX 11,520 B，
  单声道稳态 TX+RX 5,760 B；静态剩余 156,866 B 不是运行时高水位。

R3 胶囊：`build/capsule-r3/`（实体源码/配置/许可/`.su`、R3 日志）。
R1/R2 胶囊和失败日志保持不变。

## R4 解码边界取消

- A3 **PASS**：`chan_fill/opus_decode` 返回后、mix/write 前再检查
  `cancel_requested`，已解码候选 PCM 直接丢弃。真实解码屏障运行得到
  `first_sink_nonzero=0`、`asset=-1`、`state=IDLE`、`ack=0`，PC/history/NVS 不变。
- 放弃 pending 的统一路径现在都调用同一 token 取消：input loss、return title、
  gate/事务失败；`input-loss-pending` 与 `return-title-pending` 均 `poll=-1`，无迟到候选。
- audio owner 另加“sink 内已接受一个块后再取消”的分界测试：已写样本不倒退，
  但通道转 IDLE 且不再产出；正常连续 BGM/雨/SE 仍 PASS。
- 证据：`lead-audit-r4-20261127/app-cancel-during-decode.log`、
  `app-input-loss-pending.log`、`app-return-title-pending.log`，加 A1/A2 与 R3 F1–F4；
  均 rc0。R4 胶囊 `build/capsule-r4/`（787 文件，实体源码/配置/许可/`.su`）。
  R1–R3 胶囊和失败日志未改；Device/heap/stack 高水位仍 NOT RUN。
## R5 帧准入原子裁决

A3/after-fill 现在共用同一把锁做准入：

- 解码期间取消得到 `CANCELED_BEFORE_ADMIT`，解码块丢弃，候选贡献 0 样本
  （`app-cancel-during-decode.log`）。
- 准入先赢得到 `ALREADY_ADMITTED`，当前 10 ms 块最多写入一次（实测 232 非零），
  随后 owner 转 IDLE/ack0，不再写下一块（`app-cancel-after-fill.log`，
  `cancel_state=2`）。
- status 暴露 `cancel_state` 与 `in_flight`；PLAY ACK 仍只代表该代首成功写。
- input-loss / return-title pending 测试现在会释放 barrier 后等待，并观察
  owner 稳定与无迟到候选（`INPUT_LOSS_STABLE`、`RETURN_TITLE_STABLE`）。

R5 胶囊 `build/capsule-r5/`（794 文件）（实体源码/配置/许可/`.su`、A1–A3 与 input/title
日志）。R1–R4 胶囊和失败日志未改；target heap/stack/I2S/NVS 高水位仍 NOT RUN。


## R6 源语义雨景与 intro

- 雨景采用冻结 PIXI 参数：前景 50 / 背景 150 粒子，速度 30/20 源像素/秒，
  缩放 0.4/0.3，容器旋转 1 度，五个 128x640 帧权重 10:5:2:2:1，保留源 alpha。
  背景雨在背景之后、人物之前合成；前景雨在人物之后。站点 PNG、站点包、atlas
  生成器和独立轨迹生成器已冻结在 source/site 与 tools/yahbs。
- 设备仍在 20 行条带缓冲内渲染，使用 8x40 alpha atlas、固定种子 0x59484253、
  16 ms 步进和源重生规则。tests/yahbs/rain_test.c 对
  t=0/1000/3000/6000 ms 的 800 行逐字段比较。
- intro 使用源分行、每行 1500 ms delay、CSS cubic-bezier(0,0,.58,1) ease-out、
  1000+1500*lines 阻塞计时、hold/userForward，并保留“旧最后一行 delay”点击
  边界。新增真实 13 px Noto 子集；设备 13/16/20 对应源 small/medium/large，
  是可读性映射而非逐像素等价。
- 真实 app 审计 build/audit-r6-20261127：到达源 start intro，3 行、16 px；
  750 ms 时 line0 opacity=175、line1=0；雨景 stage 改变 1,609 个 framebuffer
  像素，active 计数 50/150，tick 推进，stop 后 inactive。
- Host gate 8 组 PASS。R6 构建 app 4,896,624 B，合并 4,962,160 B，factory
  余 3,426,448 B。Device 仍 NOT RUN。

限制：源字体资源不可得；intro 采用 296 px 阅读宽度和 22 px 顶部 inset，不是
源 4em/3em 内边距逐像素复刻。雨 atlas 与固定种子 PRNG 是已记录近似，不是 PIXI
GPU 逐像素复刻；浏览器每次随机流不同。

## R8 交互收口

- 音乐鉴赏使用 AMB 通道 STOP/ACK/START 事务；停止失败/超时保留旧曲且绝不启动替代曲；STOP_WAIT 连续选择只更新 latest target；离开页面前等待 STOP ACK。
- 阅读键：短 UP 上一页/上一句（save+history 快照），短 DOWN 下一页/下一句，长 UP 按住快进（释放停止，选项/菜单/读取/结局停止），长 DOWN 自动阅读（选项暂停、选择后恢复；菜单/读取/返回/结局/错误取消），长 OK 菜单不变。
- 标题页直接绘制源 title 图；不再叠加会遮挡中文标题/英文名的居中 opaque logo 块。Host 标题全帧静置 30 tick changed=0。
- Host：app_paths 12 路径/8126 可见 SAY/462 音频接线/0 failures；app_interaction 标题/音乐/按键/自动/快进 0 failures；真实固定点 libopus music owner 0 failures。
- R8 新 C3 候选：app 4,899,152 B 3590506e76ea037e7c3f9701221188a46e5f3ad5a88c4d032178f2447caba4ff；full 4,964,688 B 238b41acb79fc01acb06e2e1c91864415055a97b67b48503c546eb9d532fad53；pack 仍为 205cb7cb7f5f3a2e84462268943bf3613afaf21bc2aeaf816be18e5b5015d925。
- R8 尚未刷写；该候选 Device 仍为 NOT RUN，设备当前仍是 R6。

