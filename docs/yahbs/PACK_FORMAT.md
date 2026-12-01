<p align="right"><a href="PACK_FORMAT.zh_CN.md">简体中文</a> · <strong>English</strong></p>

# Pack and VM contract (YHBS v1)

The pack is a little-endian, read-only container embedded in the application
image. Every offset, count, string and target is validated once at boot; the VM
never parses JSON, HTML, JPEG headers or text files.

## Header (64 bytes)

| off | type | field |
| --- | --- | --- |
| 0 | 4s | `YHBS` |
| 4 | u16 | format version = 1 |
| 6 | u16 | header size = 64 |
| 8 | u32 | total bytes |
| 12 | u32 | section count = 10 |
| 16 | u32 | instruction count |
| 20 | u32 | scene count |
| 24 | u32 | asset count |
| 28 | u32 | string bytes |
| 32 | u32 | build id |
| 36 | u32 | CRC-32 (IEEE) of all bytes after the header |
| 40 | u32 | source-manifest CRC-32 |
| 44 | u32 | flags (0) |
| 48 | 16B | source-manifest SHA-256 prefix |

The CRC implementation is `yahbs_crc32()` in `main/yahbs_pack.c`, deliberately
not the ROM helper, so host tools and the device share one definition.

## Sections

Each directory entry is `{u32 kind, u32 offset, u32 count, u32 size}` (16 B).
Offsets are absolute in the pack; all data is 4-byte aligned.

| kind | section | entry |
| --- | --- | --- |
| 1 | strings | NUL-separated UTF-8, 962 non-empty strings |
| 2 | instructions | 24 B each, 1,178 entries |
| 3 | scenes | 16 B `{name, first, count, label_first}` |
| 4 | labels | 12 B `{name, scene, pc}` |
| 5 | choices | 16 B `{text, scene, pc, flags}` |
| 6 | assets | 64 B, see below |
| 7 | media | strip tables/JPEG/alpha/Ogg bytes |
| 8 | meta | seven u32 string offsets |
| 9 | CG table | 12 B `{asset, name, series}` |
| 10 | variables | u32 name offsets |

## Instructions (24 B)

`{u8 op, u8 flags, u16 source_line, u32 a, u32 b, u32 c, u32 d}`

| op | name | fields |
| --- | --- | --- |
| 0 | end | — |
| 1 | say | a=speaker string, b=text string, c=UTF-8 byte length |
| 2 | changeBg | a=asset, d=fade ms |
| 3 | changeFigure | a=slot 0/1/2, b=asset or 0xFFFFFFFF to clear, d=fade ms |
| 4 | bgm | a=asset or 0xFFFFFFFF, c=volume, d=enter/fade ms |
| 5 | playEffect | a=SE asset, b=id string, c=volume |
| 6 | stop effect | b=id string |
| 7 | intro | a=text with `\|`, c=0/1/2 small/medium/large |
| 8 | choose | a=first option, b=count |
| 9 | setVar | a=variable id, b=value string |
| 10 | jumpLabel | a=target pc, b=target scene, c=condition var, d=value string |
| 11 | changeScene | a=target scene |
| 12 | unlockCg | a=asset, b=name, c=series |
| 13 | pixi | a=0 stop/init, a=1 rain |

Flags: bit0 `-next` (block until the fade completes), bit1 `-hold`, bit2
`-userForward`, bit3 jump condition, bit5 looped effect. `-when` is only encoded
on `jumpLabel`; the parser rejects other expressions and `!=`.

A label sentence is not emitted as an instruction: label pcs are resolved to the
non-label instruction index. Scene ranges are contiguous and cover the
instruction stream exactly once.

## Assets (64 B on disk, 44 B fields + 20 B zero padding)

`{name_off, data_off, data_len, crc32, w, h, src_w, src_h, anchor_x,
anchor_y, strip_h, strip_count, samples, pre_skip, kind, flags, rate, bitrate}`

Kinds: 1 background, 2 figure, 3 BGM, 4 SE, 5 CG, 6 title, 7 logo mark, 8 raw
RGB565 thumbnail. Images keep the encoded geometry (`w/h`) and the original
source geometry (`src_w/h`); backgrounds use the WebGAL `cover` crop of
1536×1024 → 320×180 (80 source rows removed top and bottom), figures are
120×180 with slot x = 3 / 100 / 197.

Image blob: `u16 0x5453, u8 strip_h, u8 strip_count, u16 w, u16 h` followed by
16-byte strip records `{u32 colour_off, u16 colour_len, u32 alpha_off,
u16 alpha_len, u8 rows, u8 pad, u16 reserved}`. Alpha is 4-bit RLE
`(count, value)` pairs; colour is an independent JPEG per strip. Audio blobs are
Ogg Opus with a fixed stream serial for reproducible packs.

## Save record

NVS namespace `yahbs`, keys `s0..s3` and `auto`. Record: magic `YSAV`, version 2,
payload length, CRC-32 over the payload after the CRC field, pack digest/build
id, scene/pc/page/page byte anchor, variables, stage bg/figures/BGM/rain, font
size, master volume, unlock bitmap, elapsed ms. Loading re-paginates the target
SAY and rejects a mismatched page anchor or any out-of-range target before the
live VM/stage is changed.
