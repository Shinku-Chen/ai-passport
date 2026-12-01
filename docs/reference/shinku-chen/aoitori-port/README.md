<p align="right">
  <a href="README.zh_CN.md">简体中文</a> · <strong>English</strong>
</p>

# AOI TORI Reader Port

This branch ports *アオイトリ / AOI TORI* to the AI Passport (ESP32-C3, 8 MB
flash, no PSRAM) as an offline landscape reader.

## Source and attribution

- Upstream conversion: <https://github.com/xuanyide01/aoitori-rw5>
- Pinned commit: `cdc3c51878b221c16c8699143e751d2913393d3f`
- The upstream project is an unofficial REDMI Watch 5 quick-app conversion.
  This port is also unofficial and is not affiliated with Purple software or
  the upstream author.
- The original game's text, artwork, music and opening belong to their
  respective rights holders. Nothing in this repository grants a licence to
  redistribute them. The pack is generated locally from a user-supplied copy
  of the pinned upstream snapshot; generated packs and media are not part of
  the source commit.
- No original-PC content was added. Only the converted story nodes, choices,
  progress flags, gallery data and audiovisual assets present in the pinned
  snapshot are used.

## What the port provides

- All 100 upstream story nodes, 184 chunks, 46,987 dialogue lines and four
  choice options; 24,959 lines keep their speaker names.
- Full 320x180 art area and a 60 px dialogue panel at y=180..239.
- Three complete small-font lines or two complete large-font lines, measured
  with the generated CJK font, never by character count.
- Sprite composition from the source `@sp` coordinates plus `sprite-meta`
  face offsets; per-pixel 4-bit alpha independent of palette/colour. Source
  clipping is preserved; the port does not add a crop of its own.
- Save/load (three slots), Continue/auto progress, history, font size,
  text speed, auto speed, CG gallery, chapter preview, music and an
  independent OP gallery entry. Preview never writes progress or unlocks.
- Three complete source tracks and the 417-frame opening. Ordinary gallery
  browsing is silent; explicit music and OP playback have audio.
- The OP renders only the 320x180 video area. Skip and natural end both return
  to the same gallery row and never write VM/NVS progress.

## Layout and controls

```
y   0..179   320x180 art (full stage, no added letterbox strip)
y 158..179   fitted speaker plate (over the art, outside the panel)
y 180..239   feather dialogue panel
```

| Key | Short | Long |
| --- | --- | --- |
| OK | complete the page, or next page/line | in-game menu / back |
| UP | advance | fast-forward while held |
| DOWN | advance | toggle auto-read |

Fast-forward advances at most one sentence per control tick. A release is
processed before the held tick, so releasing never produces an extra click.
Choices, OP, endings and faults stop fast-forward. Any key first exits
auto-read.

## Build

Requirements: ESP-IDF 5.5.3, Python 3 with Pillow, and the pinned upstream
snapshot. The pack is not committed.

```bash
python tools/aoitori_pack.py \
  --source /path/to/aoitori-rw5-cdc3c51878b221c16c8699143e751d2913393d3f/src/common \
  --out build-pack/aoitori.pack \
  --report build-pack/aoitori-report.json \
  --audio-dir build-pack/audio \
  --ffmpeg /path/to/ffmpeg \
  --art-width 256 --art-height 144 --art-quality 9 \
  --op-width 256 --op-height 144 --op-quality 11 \
  --title-width 160 --title-height 180 --title-quality 12 \
  --sprite-quality 14 --face-quality 18 --audio-bitrate 13

python tools/gal_font.py --font /path/to/aoitori-text.otf \
  --pack build-pack/aoitori.pack --source-root main/aoitori \
  --out-dir assets/fonts --line-16 18 --line-20 24

python -m esptool --chip esp32c3 merge_bin \
  -o build/FoloToy-AI-Passport-full.bin \
  --flash_mode dio --flash_freq 80m --flash_size 8MB \
  0x0 build/bootloader/bootloader.bin \
  0x8000 build/partition_table/partition-table.bin \
  0x10000 build/FoloToy-AI-Passport.bin \
  0x1b0000 build/aoitori-pack.bin
```

The factory partition is 0x1a0000 bytes (code plus two compressed 4 bpp CJK
fonts); the `assets` data partition at 0x1b0000 is 0x650000 bytes and holds
the AOTPK001 pack.

## Pack format in one paragraph

`AOTPK001` is a little-endian section file with a 32-byte header, a 24-byte
section directory, version/length/CRC checks, and UTF-16LE text blocks cut
only at string boundaries. Images store only the entropy stream plus shared
JPEG APP/DQT/SOF/SOS segments and a pooled DHT; the device feeds the segments
to TJpgDec through a bounded virtual stream rather than rebuilding a whole
JPEG in RAM. Sprite alpha is independent per-pixel 4-bit data compressed with
raw deflate. Opus tracks store complete 60 ms packets, pre-skip and the exact
playable sample count.

## Validation

The production reader is also exercised on the host:

```bash
cc -std=c11 -Wall -Wextra -Werror -Imain/aoitori \
  tests/aoitori_reader_test.c main/aoitori/aoitori_pack.c \
  main/aoitori/aoitori_text.c main/aoitori/miniz_tinfl.c \
  -o /tmp/aoitori_reader_test
/tmp/aoitori_reader_test build-pack/aoitori.pack
```

It walks every frame, checks non-empty text and both font layouts, every
visual/sprite reference, image/alpha/OP CRC, and every audio packet range.
Device status is recorded below; this is a partial device acceptance, not a
claim for the complete route or all content.

The static gate additionally runs `tools/aoitori_host_check.py` and
`tools/aoitori_audio_check.py` when the generated pack is present. On Windows,
the former uses Python's `ziglang` package to run a real PE32 LVGL/TJpgDec
framebuffer with the production 16 KiB pool. It compares 6,506 actual decoded
font glyphs with the raster reference, checks all 46,987 lines with real font
advances, and compares 2,546 JPEGs / 3,200 composites against independent
source-pixel mapping. Other native hosts run a logical UI check with native
pointers and a proportional pool; that is not 32-bit RAM evidence. The latter
uses GCC, GNU ar/ld and pthreads with the production audio worker and vendored
Opus for exact full-track samples, stop/switch/replay, in-flight cancellation,
arena ownership and sink/format/timeout faults.

The hardening round fixes MCU gaps/edges, compressed-font RLE, integer-pixel
font advances, selected-slot/menu actions, small settings/unlock payload reads,
startup GUI ownership/audio ordering and OP fault precedence. All media bytes
remain unchanged. The unused default LVGL theme is disabled; application styles
remain explicit. The 12 KiB audio stack replaces the insufficient 6 KiB stack.
Its in-place Opus decoder borrows the 26,000-byte text/alpha arena under a bounded
lease. Reading waits for decoder-release ACK before inflating, and alpha retains
its lease until composition completes. `app_main` returns after startup; the
input owner runs the idle/sleep policy, releasing the 8 KiB startup stack. Target
heap/largest-block/stack summaries are bounded. Actual device peak RAM, stack
high-water, audio continuity and sleep/wake remain partially unverified; see
the release status below.

## Release status (2026-12-02)

Release: `v1.0.0-aoitori`, branch `release/aoitori-20261202`. The release
candidate is the frozen full image
`d150c87a2789113d7e8681d7e2e924e0745e4869a51adbc4e6f5cf24a9ce57b3`
(8,295,976 bytes), app
`7766a58c8c08064b2782fa7d1a7f419ed598cb78c422e284ac0d1d00210c44a5`,
q9 pack `95e9aa60b11aaffb100a3873ba50533268a755aaac40a637bb4fc51e00befe0f`,
and partition table
`f75524f6e6d526a82bb8af5426c6ee20dd18988a63955f5a5dc06172ff0e446b`.

Device evidence on the AOI TORI board:

- The q9 full image and the app-only update were written. The user reported the
  recall return and overall use as normal; this is an overall
  visual observation, not a per-slot or per-CG checklist.
- The preview save guard was verified on the host with a pre-fix reproduction:
  preview -> menu -> save overwrote manual slot 0; the fix disables the save
  entry during preview and re-checks the preview flag before writing. Normal
  story saves still pass.
- The complete OP played to its natural end on device; the user reported
  complete playback with sound and return normal. The serial log records 121.457 s,
  5,830,530/5,830,530 samples, 2,025 packets and no panic. The 417-frame count
  is host coverage, not a device frame counter. Skip remains untested.
- q10 comparison: on the same `ev_mr12_01a` image the user reported
  no visible difference; q9 remains the baseline and q10 is not adopted.

OPEN: the first cold boot after the q9 full write hit an `ETS_ASSIST_DEBUG`
stack-guard interrupt in `aoi_audio` at `silk_decode_frame`; the captured SP was
inside the printed bounds and 5/5 subsequent resets were clean. Whether this is
a real overflow or a bounds/false-positive issue is not proven.

Unverified: full four-route device play, all CGs/endings, 30-minute device
sleep/wake, target heap high-water/largest block, and NVS power-loss atomicity.

Assisted-by: Cindy (https://cindy.app)
