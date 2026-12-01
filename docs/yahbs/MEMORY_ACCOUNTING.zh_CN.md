<p align="right"><strong>简体中文</strong> · <a href="MEMORY_ACCOUNTING.md">English</a></p>

# 内存账（R3）

这是目标 ELF 的静态/阶段估算，不是真机高水位；Device 仍为 NOT RUN。R3 最终
app 4,899,152 B，合并镜像 4,964,688 B，factory 剩 3,423,920 B。审计里的 483/131
是 **LVGL/libopus 源码编译单元数量**，不是 UI 对象或堆分配数量。

## 静态 DRAM（目标 ELF）

`idf.py size`：DRAM 已用 169,222 B，剩 152,074 B（51.18%）。关键 BSS 对象：

| 对象 | 字节 |
| --- | ---: |
| `s_vm`（live VM） | 3,056 |
| `s_tx`（候选 VM/事务） | 3,104 |
| `s_load_tmp`（读档静态暂存，避免第二份 VM 上主栈） | 3,056 |
| `s_ch[3]`（每通道 PCM/包/Ogg 状态） | 17,940 |
| 舞台 band / old | 12,800 + 12,800 |
| 立绘 / alpha | 4,800 + 2 x 2,400 |
| 缩略图描述 / 雨丝 | 336 + 4,000 + 1,600 |

主任务栈 3,584 B。音频任务栈 16,384 B 由 `xTaskCreate` 动态分配（栈 + TCB），
不在上表静态区里。

### C3 physical-region arithmetic

SOC_DRAM_LOW = 0x3FC80000 and SOC_DRAM_HIGH = 0x3FCE0000 (393,216 B).

    _iram_start      0x40380000   (alias of 0x3FC80000)
    _data_start      0x3fc90e00
    _bss_end         0x3fca9648
    _heap_start      0x3fca9650

The low 0x3FC80000..0x3FC90E00 span is 69,120 B and contains the IRAM alias.

Static data/bss from _data_start to _bss_end is 100,424 B. The retention

ceiling is 0x3FCDC710; the ROM/reserved tail to 0x3FCE0000 is 14,576 B and is

excluded. Counting the IRAM alias once (inside the low span) and static

data/bss once gives:

    gross heap span = 0x3FCDC710 - 0x3FCA9650 = 209,088 B

This is physical-span arithmetic, not a measured heap high-water. idf.py size

reports 169,222 B used / 152,074 B free on its own DRAM total (321,296 B); do

not quote 152,074 B as a device runtime free value. Allocator metadata, task

stacks, queues, codec handles, LVGL objects and DMA descriptors reduce the

209,088 B span.

## 动态分配点

以下对象不能算进静态 DRAM，也不宣称目标高水位：

- `yahbs_audio_init`：`xQueueCreate(8, sizeof(cmd_t))` 动态分配队列存储
  （本构建约 128 B 载荷）加队列对象。
- `xTaskCreate(audio_task, ..., 16384, ...)`：动态 16 KiB 栈加 TCB。
- `opus_decoder_create`：每个活跃解码器 17,828 B；三路 53,484 B。PCM/包数组
  在静态 `s_ch`，不是每解码器再分配。
- `lvgl_port_add_disp`：`buff_dma` 绘制缓冲 `240*40*2 = 19,200 B`，来自内部 RAM；
  横屏逻辑宽 320，每刷 30 行。
- LVGL `CONFIG_LV_USE_CLIB_MALLOC`：UI 对象、样式和标签文本由 `lv_malloc` 从系统
  heap 分配。**UI 对象数/字节为 OPEN**，需要真实分配钩子；483 只是 LVGL 源码
  编译单元数。
- BSP `i2s_new_channel` / `audio_codec_new_i2s_data` 动态创建 I2S/codec 对象。
  I2S DMA 为 6 描述符 x 240 帧：初始化立体声 per direction 6*240*4=5,760 B，
  TX+RX=11,520 B；单声道稳态 per direction 6*240*2=2,880 B，TX+RX=5,760 B。
  重配可能释放/重分配描述符，临时峰值为 OPEN。
- `esp_codec_dev`/ES8311、I2S TX/RX 驱动对象及队列是动态句柄，不是静态 BSS。
- NVS 页缓存/分区元数据由 IDF 分配；app 的存档记录是固定栈/静态结构，每次存档
  不分配新对象。

## 栈 / 阶段

目标 `.su` 在 `evidence/su`（目标构建 142 个文件）和 `stack_top.txt`。固定点 libopus
解码栈最大项含 `celt_decode_lost` 2,384 B；音频任务 16 KiB。app 最大帧
`refresh_history` 1,168 B，位于 3,584 B 主任务栈内。

1. 启动：静态 DRAM + IDF 主/任务资源；首帧前加 LVGL 绘制缓冲和 UI 分配；
   标题 BGM 可能加一个解码器。
2. 剧情稳定：BGM+雨+通知三解码器 53,484 B，`s_ch` 与舞台缓冲保持静态；
   UI/绘制分配常驻。
3. 读档事务：候选在静态 `s_tx`；音频用同三通道；第二份 VM 不上任务栈。
4. 失败/取消：候选命令按 token 拒绝；解码器/TX-RX 分配可能释放或重建，UI 失败路径
   不隐藏分配。

静态剩余 152,074 B **不是**运行时高水位，不能据此宣称 OOM 安全。真机
heap/栈/DMA/NVS 高水位、面板/codec 行为仍未验证。

