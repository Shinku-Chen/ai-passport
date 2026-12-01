<p align="right"><strong>English</strong> · <a href="README.md">简体中文</a></p>

# Your account has been suspended · AI Passport offline port

An offline Simplified-Chinese reader for FoloToy AI Passport (ESP32-C3, 8 MB flash, no PSRAM, ESP-IDF 5.5.3): 320×240 landscape, a 320×180 picture stage plus a 60 px text panel, UP/DOWN/OK. It does not use the network at runtime and does not inherit the demo menu.

Original work: **Your account has been suspended / 你的账号已被暂停**, official browser release at <https://gal.bigfatfish.cc/>. The site describes it as an all-ages AI-girl fan visual novel. This branch ports the Simplified-Chinese script only; the site's Traditional-Chinese and English entries show named unsupported gates.

> Unofficial fan port. Story, artwork, audio and characters remain with the original author/rights holders. The frozen site and scripts declare no redistribution license; no author authorization record was found in this repository. Confirm with the rights holder before public redistribution. Prior approvals for other works do not automatically cover this work.

## Current profile

- Six scenes, 1,178 instructions, 828 SAY lines, four choose blocks (10 options), 12 Simplified-Chinese paths and two endings; all 849 text units match the frozen source byte-for-byte.
- 21 backgrounds/CGs (including title), 28 figures, seven BGM tracks, rain/notify effects, title logo; the scripts contain no OP, video, Live2D or character voices.
- Bounded C pack plus a WebGAL-subset VM; strip JPEG plus 4-bit RLE alpha; no resident 320×180 RGB565 full frame.
- Three audio channels (BGM, rain, one-shot SE) with fixed-point libopus, 24 kHz/16-bit/mono sink, start/stop ACK and write-failure reporting.
- Noto Sans SC 13/16/20 px Chinese subset; LVGL 9 pixel-advance pagination; body text starts at a fixed top inset; the borderless name plate auto-fits its text.
- Title/start/continue/load, long-OK menu, history, four manual saves plus auto save, 16/20 px setting, volume, CG/music galleries and about; versioned CRC/pack-identity saves.

## Controls

| Screen | UP | DOWN | OK | long OK |
| --- | --- | --- | --- | --- |
| Title | previous item | next item | activate | — |
| Reading | short: previous page/line; long: hold fast-forward, stop on release | short: next page/line; long: toggle auto | page turn / dismiss intro | menu |
| Choice | previous option | next option | choose | — |
| Menus/lists | previous | next | activate | back |

Fast-forward skips only skippable waits and intermediate drawing; ordered story instructions still execute. It stops at choices, menus and endings.

## Build and validation

Local builds require the frozen pack at `assets/yahbs/yahbs.pack` (3,572,832 B). That pack contains the original script, images and audio; because no redistribution license was found, it is not committed to the source branch, and the original site bundle is not redistributed either. Source manifests, frozen site hashes and original asset URLs are under `docs/yahbs/provenance/` and in the delivery `source-manifest.json`.

```bash
./tools/validate.sh --static
./tools/validate.sh --firmware
```

ESP-IDF 5.5.3 is required. Rebuilding the pack needs Python/Pillow/ffmpeg; scripts live in `tools/yahbs/`. See `docs/yahbs/SOURCE_AND_CLOSURE.md` for build inputs and closure.

## Status

- Build: R13 candidate PASS (app 4,901,296 B; full 4,966,832 B; factory free 3,421,776 B).
- Host: PASS (12 paths/828 SAY, strip/stage references, real LVGL PARTIAL, real libopus, saves, input, rain, intro).
- Device: COM5/R13 user visually confirmed body top alignment, long-UP fast-forward stop on release, and stop at choices. Unnamed items are not promoted to PASS.
- Known unresolved: on stage changes the figure still appears top-to-bottom by display bands; this is not an atomic full-frame update and is not claimed fixed.
- Unverified: this-release visual checks for music/name plate/separator, all CG/music, NVS power loss, long-run heap/stack and per-line flush timing.

## Source and release boundary

- Official release page: <https://gal.bigfatfish.cc/> (frozen HTTP 200 on 2026-11-27).
- Engine semantics: OpenWebGAL/WebGAL commit `10e76365491ce09a8fa222bab4b9c9cf3c04b6ed` (MPL-2.0).
- Font: Noto Sans SC, SIL OFL 1.1; license at `assets/fonts/OFL-1.1.txt`.
- Source branch: `release/yahbs-20261202`; suggested tag: `v1.0.0-yahbs`.
- The official site gives no author identity or redistribution license; author identity, authorization and public redistribution scope of original media remain open questions.

