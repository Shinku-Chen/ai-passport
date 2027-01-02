<p align="right"><strong>简体中文</strong> · <a href="STATUS.md">English</a></p>

# Kanon B192 单包移植状态

## 版本矩阵（2027-01-02 最终版）

| 产物 | 字节 | SHA-256 |
| --- | ---: | --- |
| full 镜像（`FoloToy-AI-Passport-full.bin`） | 8,155,440 | `7ba823f48e008f2a1b9901333cd980ce259fed2181c6e46b60093ab71438d870` |
| app（`FoloToy-AI-Passport.bin`，@0x10000） | 8,089,904 | `0d816fefff151f22e32efa9b93909df3d9bc4609fc44bc29df37af31b6273507` |
| pack（`air_pack.bin`） | 6,396,972 | `85ca60d86a1ff7f91be3a3c4c4dde703e78dc94a23b4ae47fb9bd20728688c0d` |
| ELF（`FoloToy-AI-Passport.elf`） | 17,842,084 | `2abecdbae0ab40f19044b2afed97451c227cca8ca7737ecbf5f7e7c57c14613b` |
| bootloader | 21,024 | `5856b64cd7e5472af7d5491345ab5b1ea94297f22a627a15ab4ad20bf5148d67` |
| 分区表 | 3,072 | `420931e3f5af072d899b5357c043fd9f283bf165fc9df6113b6d43d82b48a06d` |

- factory 分区 8,323,072 字节（`0x10000-0x7F0000`）；最终 app 余量 233,168 字节（2.8%）。
- `idf.py size` 静态 DRAM：266,600 / 321,296 B（82.98%；`.bss` 188,384 + `.text` 70,488 + `.data` 7,728）；剩余 54,696 B。
- COM8 首启实测堆：`heap before app free=min=52,560 B`；ready 时 `free=37,224 B / min=36,392 B`。
- full 镜像在 0x9000-0xF000 的 NVS 间隔为 0xFF；从 0x0 整包写入会覆盖 NVS、清空存档与设置；只写 app 段到 0x10000 可保留 NVS。

## 内容与编码（整个验收期间 pack 未变）

- 1,349 节点、37,547 帧对白、520,053 字符、330 选项、1,974 条 next 边、11 个结局、24 个章节入口（23 上游 + 1B extras）、8 条路线。
- 688 张内容图（164 背景 + 142 CG + 380 立绘 + 2 张黑白底）、2 张标题/logo 图、670 帧 5 fps / 153,570 ms OP（768 条采样 cue）、2 条标题/OP 8 kHz 单声道 IMA ADPCM 音轨。pack 图像合计 1,360 张。
- 7 个画廊标签（`other` 为空）、152 组、306 项（142 CG + 164 背景）；152 条 CG 回想（122 正文首现 + 30 图鉴-only）。
- B192 单包档位：192×108 q36 场景、192×108 q60 4:4:4 立绘 + 4-bit alpha RLE、192×108 q45 标题/logo、192×108 q38 OP（5 fps）、8 kHz 单声道 IMA ADPCM。
- 字库：由上游 `kanon-text.ttf` 生成的 16 px 与 20 px / 4 bpp 子集，共 2,992 码位（pack chartab 2,989 + UI 专用 `【】版鉴`），缺字 0、空白非空格字形 0；位图 343,940 B（16 px）+ 536,590 B（20 px）；行高/基线 19/3 与 23/3。
- 1B-lite：仅新增 `seen120_156474`（extras 路线 1 章「未采用章回 · 真琴清晨」）隔离试读入口；进入后读该节点 33 帧即返回章节列表，`chapter` 模式不写 NVS/永久进度、不解锁结局/CG。两个 0 帧不可达包装节点（`seen090_154244`、`seen180_135040`）不提供可见入口。
- 真实上游 `engine.js` 语义可达性：成熟周目可达 1,346/1,349 节点、37,514/37,547 帧、330/330 选项、11/11 结局；fresh 周目 1,337 节点 / 326 选项 / 10 结局（`sayuri_end` 需 `maiClear`；`nayukiClear` 另开真琴替代场景）。上游 README 的 1,349 是忽略门条件的静态计数。

## 构建

- **Build: PASS**（ESP-IDF 5.5.3，ESP32-C3，8 MB Flash，无 PSRAM，160 MHz CPU）。
- 链路：B192 打包（`tools/kanon_pack.py`）→ `kanon` 命名空间 30 槽 NVS → 16/20 px 双字库与度量 → 逐帧视觉 delta + OP 5 fps cue 重采样 → LVGL 前初始化音频、音频任务优先级 6、I2S 6 描述符（8 kHz 单声道 180 ms 缓冲）→ 最终构建 `7ba823f4…`。
- `tools/verify_firmware.py` PASS：bootloader @0x0、分区表 @0x8000、app @0x10000、merged full 8,155,440 B。
- pack SHA-256 可由固定上游源码与 `tools/kanon_pack.py` 复现；`tools/audit_kanon_pack.py` 对账全部段并逐字节重建 1,360 张图像 BLOB。

## 宿主测试

- **Host: PASS**（`CC=gcc ACTIONLINT=offline ./tools/validate.sh --static`；证据见交付目录 `kanon-stage2-20270102/evidence/host-tests.log`）。
- `tests/test_kanon_all.c`：1,349 节点 / 37,547 帧 / 330 选项 / 1,974 边对账；全部 1,360 图经 TJpgDec probe 与解码；alpha-over 公式；OP 768 cue→670 帧时间线；11 结局见证（855 次选择、140,661 步 / 139,784 行）；1B 试读节点与 122/30 回想划分；recall 任意帧视觉 delta；320×180+60px/3 行与 20px 2 行版式常量。
- `tests/test_kanon_app.c`：开始页与标题 BGM；三键语义（短按推进/双击/松手不推进/长按 UP 快进停 OP/选项/结局且不代选/长按 DOWN 自动开关、短按退出并同次推进；菜单/历史保持页码与选项光标）；30 槽+自动档；双字库切换；画廊锁定/解锁；图片与正文 CG 回想隔离；1B 33 帧试读结束回列表且不写进度/不解锁；章节试读到结局不写进度/不解锁；音乐鉴赏；正式 `ayu_bad` 通关（75 次选择、12,277 tick）解锁结局 mask 与 CG 进度位。
- `tests/test_kanon_av.c`：670 帧 / 5 fps / 768 cue OP 时间线；670 帧双条带 DMA 提交（几何/bswap/解码失败 0）；两轨 8 kHz IMA ADPCM 全曲解码（标题 1,017,856 样本 / 1988 chunk FNV `27a1fd99c0b796f8`；OP 1,228,800 样本 / 2400 chunk FNV `aa1981c9b8202526`）；OP 音画差 30 ms；6×30 ms 描述符欠载模型。
- `tests/test_kanon_store.c`：命名空间 `kanon`、`cfg`/`prog`/`k00…k29`/`k_auto`、CRC32、损坏位 0..29 与 30、槽/自动/进度损坏恢复与分离。
- `tools/check_kanon_font_media.py` 与 `tools/check_glyphs.py`：0 缺字；U+3000 归一，U+50A8/U+5E27/U+690D 不在 pack 与 UI 文案中；`kanon-font-report.json` 一致。

## 真机

- **Device: PASS（2027-01-02 最终用户真机验收，COM8）。** MAC `4c:11:ae:32:6f:50`；full 8,155,440 B 从 0x0 写入 29.8 s，`Hash of data verified.`，NVS 重置。
- 首启 1,931 ms ready：pack=6,396,972 B；ES8311 / 音频任务 priority=6 于 1,494 ms；显示 1,626 ms；横屏 LVGL 320×240 1,662 ms；按键 1,692 ms；heap before app 52,560 B / ready free=37,224 B min=36,392 B；15 s 采集窗口无 panic/WDT。raw OP 回调链注册产生 1 条 `lcd_panel.io.spi` callback overwrite 警告；用户复验未发现功能异常。
- 用户最终复验全部通过：标题中文/画面正常；标题 BGM《梦的足迹》有声不卡；OP 流畅无卡顿无中断；对白短按/长按快进/自动正常；立绘无白边；B192 观感可接受；CG 鉴赏与回想可进可退；extras 试读正常不写进度；20px 字库切换与存读档正常。
- **验收范围外未验证**：长时 soak、温升/续航、掉电存读档、真机 NVS 物理损坏恢复、深睡唤醒电流及非本轮路径的其他设置组合。

## 发布绑定

- GitHub Release：分支 `feature/port-kanon` 上的 `v1.0.0-kanon`；源码归档不含 pack、原作素材、封面、日志、NVS 与构建产物。附件校验值与社区投稿预览见交付目录 `kanon-release-20270102/`。
