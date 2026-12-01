<p align="right"><a href="README.zh_CN.md">简体中文</a> · <strong>English</strong></p>

# Your account has been suspended — AI Passport offline port

Target: FoloToy AI Passport (ESP32-C3, 8 MiB flash, no PSRAM, ESP-IDF 5.5.3,
320×240 landscape, 320×180 picture + 60 px text panel, UP/DOWN/OK).

This branch is a native offline reader/VM for the Simplified-Chinese WebGAL
story at <https://gal.bigfatfish.cc/>. It does not run a browser, does not use
the network at runtime, and does not inherit the demo menu.

## What is implemented

- Frozen six-scene Simplified-Chinese flow, both endings, all choices, all
  referenced backgrounds/CG, 28 figures, 7 BGM tracks, rain/notify effects,
  title and logo.
- A bounded C pack + VM for the WebGAL subset actually used by the scripts:
  `choose`, `label`, `jumpLabel` (with `-when` equality), `setVar`,
  `changeScene`, `changeBg`, `changeFigure` (left/center/right, clear),
  `bgm` (enter fade/stop), `playEffect` (one-shot, looped `-id`), `intro`
  (hold/userForward/large), `unlockCg`, `pixiInit`, `pixiPerform: rain`, `end`.
- Real 13/16/20 px Chinese fonts (Noto Sans SC, OFL-1.1); intro uses 13/16/20,
  paginated with LVGL 9 `adv_w` in pixels, names fitted above the text panel.
- A bounded strip stage: 20-row JPEG strips (320×20 backgrounds, 120×20
  figures) + 4-bit RLE alpha. The flush path never keeps a 320×180 RGB565 frame
  in RAM.
- Source-derived rain: 50 foreground / 150 background PIXI particles, one-degree
  container, five weighted source frames, background/foreground layers and a
  bounded 8x40 atlas.
- Source intro timing: per-line 1500 ms delays, CSS ease-out fade, hold/userForward,
  and the old-last-delay click edge.
- Three audio channels (BGM loop, rain loop, one-shot SE) decoded with the
  fixed-point libopus build; Ogg pre-skip, tail trim, loop restart, start/stop
  ACK, and write-error propagation. Sink contract: 24 kHz, 16-bit, mono.
- Bounded input FIFO: callbacks only enqueue; one owner drains under the GUI
  lock in order (LONG before its RELEASE), keeps keys when the lock is missed,
  and stops auto-advance with a visible banner when events are lost.
- Title/start/continue/load, long-OK menu, history, four manual save slots +
  auto slot, 16/20 px setting, volume, CG gallery, music gallery, about.
- Transactional saves: magic/version/length/CRC, pack digest/build id, scene,
  instruction index, page anchor; a failed load leaves the live state unchanged.
- Hard gates for unsupported branches/assets. The `en/` and `zh_TW/` language
  entries are intentionally not ported and display a named gate instead of
  entering a translated script or silently falling back.

## Controls

| Screen | UP | DOWN | OK | long OK |
| --- | --- | --- | --- | --- |
| Title | previous item | next item | activate | — |
| Reading | short: previous page/sentence; long: hold fast-forward | short: next page/sentence; long: toggle auto | next page / dismiss intro | menu |
| Choice | previous option | next option | choose | — |
| Menu/lists | previous | next | activate | back |
| Gate | — | — | return | — |

## Build

```bash
# 1) freeze sources (see ../deliveries/yahbs-port-20261126/tools/fetch_source.py)
# 2) build pack (needs ffmpeg; the delivery uses imageio-ffmpeg)
python tools/yahbs/build_pack.py --ffmpeg <ffmpeg> --out assets/yahbs/yahbs.pack
python tools/yahbs/verify_pack.py
python tools/yahbs/stage_reference.py build/yahbs.pack build/stage_ref
# 3) firmware
idf.py build
idf.py merge-bin -o build/FoloToy-AI-Passport-full.bin
python tools/verify_firmware.py build
python tools/yahbs/verify_merge.py
```

The pack is a generated artifact and is not committed. It contains the original
script, images and audio; no redistribution license was found, so the pack and
the original site bundle stay out of the public source branch. The delivery
directory contains the exact frozen pack, its hashes and the source manifest.
The repository map and site hashes are in `provenance/`.

## Current status (R13 release candidate)

- Build: R13 PASS (app 4,901,296 B; merged 4,966,832 B; factory free
  3,421,776 B). The local gate rebuild is a separate artifact; see the release
  report for its hash.
- Host: PASS (pack/text/VM closure, image strips, stage reference, real LVGL
  PARTIAL framebuffer, real fixed-point libopus owner, saves, input, rain
  trace/raster, intro timing/hold/userForward). Host timing is not a device
  measurement.
- Device: COM5 / R13 PARTIAL. The user visually confirmed body text top
  alignment, long-UP fast-forward stopping on release, and stopping at a
  choice. Other items are not promoted to PASS.
- Known unresolved: on stage changes the figure still appears top-to-bottom by
  display bands; this is not an atomic full-frame update and is not claimed
  fixed.
- Unverified: this release's visual checks for music, the name plate and the
  separator; all CG/music entries; NVS power loss; long-run heap/stack; and
  per-line flush timing.

See `PACK_FORMAT.md`, `SOURCE_AND_CLOSURE.md`, `STATUS.md` and `provenance/`
for the exact contracts, counts and open items.
