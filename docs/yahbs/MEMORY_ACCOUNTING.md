<p align="right"><a href="MEMORY_ACCOUNTING.zh_CN.md">简体中文</a> · <strong>English</strong></p>

# Memory accounting (R6)

This is a linked/static and phase estimate, not a device high-water measurement.
Device tests remain NOT RUN. Final R6 image: app 4,899,152 B, merged
4,964,688 B; factory free 3,423,920 B. The 483/131 figures in the audit are
**source compilation units** for LVGL/libopus, not UI object or heap counts.

## Static DRAM (target ELF)

idf.py size: DRAM used 169,222 B / free 152,074 B (52.67%). Key BSS objects:

| Object | Bytes |
| --- | ---: |
| `s_vm` (live VM) | 3,056 |
| `s_tx` (candidate VM/transaction) | 3,104 |
| `s_load_tmp` (read-load scratch, avoids a second VM stack copy) | 3,056 |
| `s_ch[3]` (PCM/packet/Ogg state per channel) | 17,940 |
| stage band / old | 12,800 + 12,800 |
| stage figure / alpha | 4,800 + 2 x 2,400 |
| thumbnail descriptors / rain particles + atlas | 336 + 4,000 + 1,600 |

Main task stack is 3,584 B. The audio task stack is 16,384 B and is allocated by
`xTaskCreate` (dynamic stack/TCB), not by the static table above.

### C3 physical-region arithmetic

The target map uses SOC_DRAM_LOW = 0x3FC80000 and SOC_DRAM_HIGH = 0x3FCE0000
(393,216 B). The ELF symbols for this image are:

    _iram_start      0x40380000   (alias of 0x3FC80000)
    _iram_text_start 0x403802da
    _data_start      0x3fc90e00
    _data_end        0x3fc92a38
    _bss_start       0x3fc92a40
    _bss_end         0x3fca9648
    _heap_start      0x3fca9650

The low 0x3FC80000..0x3FC90E00 span is 69,120 B and contains the IRAM alias
region. The static data/bss span from _data_start to _bss_end is 100,424 B.
The user-available retention ceiling is 0x3FCDC710, so the ROM/reserved tail
0x3FCDC710..0x3FCE0000 is 14,576 B and is excluded. Counting the IRAM alias
once (inside the low span) and static data/bss once gives:

    gross heap span = 0x3FCDC710 - 0x3FCA9650 = 209,088 B

This is a physical-span arithmetic result, not a measured heap high-water.
idf.py size reports 169,222 B used / 152,074 B free using its own DRAM total
(321,296 B), which is not the same accounting basis: it excludes part of the
physical region and includes IRAM text in used. Do not quote 152,074 B as a
device runtime free value. Heap allocator metadata, task stacks, queues, codec
handles, LVGL objects and DMA descriptors further reduce the 209,088 B span.

## Dynamic allocation points

These must not be read as part of the static DRAM figure, and no target
high-water is claimed:

- `yahbs_audio_init`: `xQueueCreate(8, sizeof(cmd_t))` allocates queue storage
  (roughly 128 B payload on this build) plus the queue object.
- `xTaskCreate(audio_task, ..., 16384, ...)`: dynamic 16 KiB stack plus TCB.
- `opus_decoder_create`: 17,828 B per active decoder; up to three = 53,484 B.
  PCM/packet arrays are in static `s_ch`, not per decoder.
- `lvgl_port_add_disp`: the `buff_dma` draw buffer is `240*40*2 = 19,200 B`
  from internal RAM; landscape uses 320-wide logical strips of 30 rows.
- LVGL uses `CONFIG_LV_USE_CLIB_MALLOC`; UI objects, styles and label text are
  allocated by `lv_malloc` from the system heap. **UI object count/bytes are
  OPEN** until a real allocation hook is run; 483 is only the LVGL source-file
  compilation-unit count.
- BSP `i2s_new_channel` and `audio_codec_new_i2s_data` create dynamic channel /
  codec objects. I2S DMA is 6 descriptors x 240 frames: stereo init is
  6*240*4 = 5,760 B per direction, TX+RX = 11,520 B; mono steady is
  6*240*2 = 2,880 B per direction, TX+RX = 5,760 B. Reconfiguration may free
  and reallocate descriptors; the temporary peak is OPEN.
- `esp_codec_dev`/ES8311, the I2S/TX-RX driver objects and their queues are
  dynamic handles, not static BSS.
- NVS page/cache and partition metadata are allocated by IDF; the app's save
  record is a fixed stack/static struct and allocates no per-save object.

## Stack / phase

Target `.su` files are in `evidence/su` (142 files from the target build) and
`stack_top.txt`. Fixed-point libopus decoder stack maxima include
`celt_decode_lost` 2,384 B; the audio task has 16 KiB of stack. The largest app
frame is `refresh_history` 1,168 B, inside the 3,584 B main task. R6 intro layout uses 8 pointers plus a 1,025 B static split buffer; rain state is static, not a task stack frame.

1. Boot: static DRAM + IDF main/task resources; LVGL draw buffer and UI
   allocations are added before the first title frame; title BGM may add one
   decoder.
2. Story steady: BGM+rain+notify use three decoders (53,484 B), while `s_ch`
   and stage buffers stay static; UI/draw allocations remain live.
3. Load transaction: candidate lives in static `s_tx`; load audio uses the same
   three channels; no second VM copy is on the task stack.
4. Failure/cancel: candidate commands are rejected by token; decoder/TX-RX
   allocations may be released or re-created; no allocation is hidden in the UI
   failure path.

Static free 152,074 B is **not** a runtime high-water and does not establish
OOM safety. Device heap/stack/DMA/NVS high-water and panel/codec behavior remain
unverified.

