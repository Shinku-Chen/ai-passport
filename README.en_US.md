# Kanon — FoloToy AI Passport Offline Port (B192 Single Pack + 1B-lite)

<p align="right">
  <a href="README.md">简体中文</a> · <strong>English</strong>
</p>

An offline port of xuanyide01's REDMI Watch 5 Simplified-Chinese port of *Kanon* (Key, 1999) to FoloToy AI Passport: ESP32-C3, 8 MB Flash, no PSRAM, three-button controls, 240×320 panel used in landscape. The firmware reads an embedded flash pack byte-for-byte and needs no filesystem, Wi-Fi, or Bluetooth.

> **Unofficial fan port.** Original scenario, artwork, music, opening, font and cover artwork of *Kanon* are copyrighted by Visual Arts / Key / Prototype and their respective rights holders; the Simplified Chinese text comes from the official Chinese assets integrated by the upstream port. The upstream port is [xuanyide01/kanon-rw5](https://github.com/xuanyide01/kanon-rw5) (`main` / tag `v0.1.0`, commit `d5108e1faa821a69f9bf44d7b0f365fda7dfe5ba`; its `package.json` declares MIT for the project code, with no standalone LICENSE file). This source branch excludes the content pack (`main/air_data/air_pack.bin`), cover, device logs, NVS data, and build outputs; redistributing firmware, embedded original assets, the font, or the cover requires the appropriate rights-holder permission.

## Current release: v1.0.0-kanon (B192 single pack)

| Artifact | Bytes | SHA-256 |
| --- | ---: | --- |
| full image `FoloToy-AI-Passport-full.bin` | 8,155,440 | `7ba823f48e008f2a1b9901333cd980ce259fed2181c6e46b60093ab71438d870` |
| app (@0x10000) | 8,089,904 | `0d816fefff151f22e32efa9b93909df3d9bc4609fc44bc29df37af31b6273507` |
| pack `air_pack.bin` | 6,396,972 | `85ca60d86a1ff7f91be3a3c4c4dde703e78dc94a23b4ae47fb9bd20728688c0d` |
| ELF | 17,842,084 | `2abecdbae0ab40f19044b2afed97451c227cca8ca7737ecbf5f7e7c57c14613b` |
| bootloader | 21,024 | `5856b64cd7e5472af7d5491345ab5b1ea94297f22a627a15ab4ad20bf5148d67` |
| partition table | 3,072 | `420931e3f5af072d899b5357c043fd9f283bf165fc9df6113b6d43d82b48a06d` |

- App headroom is 233,168 B relative to the 8,323,072 B factory partition (2.8%); static DRAM is 266,600 / 321,296 B (82.98%, 54,696 B free); COM8 boot `heap before app free=min=52,560 B`, ready `free=37,224 / min=36,392 B`.
- See [`docs/kanon/STATUS.md`](docs/kanon/STATUS.md) for the full version matrix, host/device verification and scope; see [`docs/kanon/PROVENANCE.md`](docs/kanon/PROVENANCE.md) for provenance, licensing and source closure.

## Contents and features

- **Complete content**: 1,349 nodes, 37,547 dialogue frames, 520,053 characters, 330 choices, 1,974 next edges, 11 endings; 688 content images (164 backgrounds + 142 CGs + 380 sprites + 2 black/white roots) + 2 title/logo images (690 non-OP images; 1,360 including 670 OP frames); 7 gallery tabs (`other` empty) / 152 groups / 306 items (142 CG + 164 backgrounds); 799 upstream OP cue keyframes resampled at 5 fps into **768 cue ticks → 670 unique frames**; 2 tracks of 8 kHz mono IMA ADPCM (title theme "Tracks of a Dream" / 《梦的足迹》127.013 s, 510,916 B; OP theme "Last regrets" 153.580 s, 616,800 B).
- **B192 single-pack profile**: 192×108 q36 scenes (4:2:0, upscaled to 320×180); 192×108 q60 4:4:4 sprites with **4-bit alpha RLE** (all 380 soft alpha); 192×108 q45 title/logo; 670 OP frames at 192×108 q38, 5 fps. All sprite differentials, CGs, backgrounds, sentences and OP frames are retained with no cuts.
- **Reading layout**: 320×180 stage plus a **60 px dialogue band / 3 lines**; dual 16 px / 4 bpp and 20 px / 4 bpp fonts (2,992 codepoints, 0 missing, 0 blank glyphs), with a "Large Text" setting switching the reading text to 20 px; single-sprite compositing without white halos (standard alpha-over `out=(fg*a+bg*(255-a)+127)/255`); 4:3 CGs letterboxed per upstream `contain`, never stretched.
- **OP and audio**: dual-strip DMA streaming OP (look-ahead decode of the next frame, no full-frame RGB565); story opening and standalone OP gallery; audio task priority 6, I2S 6 descriptors × 240 frames (180 ms buffering at 8 kHz mono), with audio DMA/task initialized before LVGL.
- **1B-lite unused-chapter entry**: one isolated preview entry `seen120_156474` (extras route / one chapter "Unused Chapter · Makoto Morning"). It reads the node's 33 frames then shows the preview-end page and returns to the chapter list; `chapter` mode isolates it from NVS/permanent progress and unlocks no ending or CG; main-line graph and gates are unchanged.
  - Upstream reachability under real engine semantics: of 1,349 nodes, **1,346 are reachable** (mature progress: Nayuki clear + Mai clear), **330/330 choices**, **11/11 endings**; fresh progress reaches 1,337 nodes / 326 choices / 10 endings (Sayuri route requires `maiClear` from the Mai route; Nayuki clear opens the alternate Makoto scene). The 3 unreachable nodes are `seen090_154244`, `seen180_135040` (both zero-frame wrappers) and `seen120_156474` (33 frames, exposed only as the 1B preview entry); all are retained in the pack.
- **UI and saves**: start page (logo + press OK), title (New Story / Continue / Chapter Select / CG & Extras / Settings / About), chapter select (8 routes / 24 chapters), CG & Extras (gallery 7 tabs / 152 groups / 306 items; CG Recall 152 entries = 122 story first-occurrence + 30 image-only; music appreciation with 2 tracks; chapter select; OP animation; About; Return to Title), game menu, 16-line history, settings (text speed / auto speed / volume / dialogue opacity / Large Text); NVS namespace `kanon`, **30 manual slots + 1 autosave**, keys `cfg` / `prog` / `k00…k29` / `k_auto`, CRC32 checks and corruption notice, saves separated from permanent progress; idle dim 60 s, screen off 300 s, deep sleep 1800 s.

## Three-button controls

| Action | Reading | List / menu |
| --- | --- | --- |
| OK short | Advance; while typing, page/next immediately | Confirm / enter |
| OK long | Open game menu | Back |
| UP short | Advance | Move cursor up |
| UP long | Fast-forward while held; release stops with no extra advance; stops at choices/endings/OP without selecting | — |
| DOWN short | Advance (same as short OK/UP) | Move cursor down |
| DOWN long | Toggle auto-read (a short press while auto is on exits auto and advances) | — |

## Verification

- **Build: PASS.** ESP-IDF 5.5.3, ESP32-C3, 8 MB Flash, no PSRAM; app 8,089,904 B (factory headroom 233,168 B), full 8,155,440 B; `tools/verify_firmware.py` layout/merged verification PASS; `validate.sh --static` PASS on the release commit (actionlint via offline cache).
- **Host tests: PASS.** `KANON_PACK_TESTS_OK` (1,349 nodes / 37,547 frames / 330 choices / 1,974 edges reconciled against source; all 1,360 images probed and decoded; 4-bit alpha blend; OP 768 cues → 670 frames; 11 ending witnesses 855 picks / 140,661 steps; 1B preview and 152 recall groups), `KANON_APP_TESTS_OK` (three-key semantics, page/cursor/page-index restore, 30 slots, dual fonts, gallery lock, recall/preview isolation, formal `ayu_bad` ending unlock), `KANON_AV_TESTS_OK` (670-frame dual-strip OP, full 8k ADPCM FNV checks, underrun model), `KANON_STORE_TESTS_OK` (`kanon` namespace, 30 slots + auto, CRC/corruption bits); pack audit PASS; fonts 2,992 codepoints with 0 missing / 0 blank glyphs.
- **Device tests: PASS (2027-01-02 final user device acceptance, COM8).** Full image flashed from 0x0 with `Hash of data verified.` (NVS reset); boot `ready @1931 ms`, `heap free=37,224 min=36,392`, ES8311 / audio task priority=6, landscape LVGL 320×240, no panic/WDT. The user passed all re-tests: Chinese title/screen normal, title BGM "梦的足迹" audible with no stutter, OP smooth with no freeze/interruption, dialogue short-press/long-press fast-forward/auto normal, sprites without white edges, B192 visual accepted, CG gallery and recall enter/exit normal, extras preview works without writing progress, 20px font switching and save/load normal.
- **Unverified beyond scope**: long soak, thermal/battery runtime, save/load power loss, on-device NVS physical corruption recovery, deep-sleep wake current, and other settings paths outside this acceptance.

## Build (requires upstream source/assets)

This repository contains port source, scripts, generated fonts (16px + 20px) and symbol inventory, but excludes:

- `main/air_data/air_pack.bin` (original script, images, audio, OP frames, title art)
- release covers/candidates, device/serial logs, NVS/PHY data, build outputs

```bash
# 1. Fetch upstream https://github.com/xuanyide01/kanon-rw5 (src/common)
python tools/kanon_pack.py --source <kanon-rw5>/src/common --stage1 <kanon-stage1-analysis> \
  --out main/air_data/air_pack.bin --manifest build/kanon-pack-manifest.json
# 2. Regenerate fonts + metrics (after pack or UI copy changes)
python tools/kanon_font.py --font <kanon-rw5>/src/common/kanon-text.ttf \
  --pack main/air_data/air_pack.bin
# 3. Host tests (needs python3 / gcc / offline actionlint)
CC=gcc ACTIONLINT=offline ./tools/validate.sh --static
# 4. ESP-IDF 5.5.3 firmware (target esp32c3, 8 MB)
idf.py build
```

`tools/audit_kanon_pack.py` and `tools/check_kanon_font_media.py` reconcile pack and fonts; `tests/test_kanon_*.c` cover pack/engine, app state machine, AV sync and NVS store. `main/air/` holds the reader and media layer (reusing the verified TJpgDec, dual-strip OP, ADPCM and NVS 3-store design); the `main/gal/` framework skeleton has been removed to reflect the delivered state.

## Credits and license

- Original *Kanon* (Key, 1999) scenario, artwork, music, opening, font and cover artwork are copyrighted by Visual Arts / Key / Prototype and their respective rights holders; this repository and the released firmware are an unofficial fan port. Please support the official release.
- Upstream port: [xuanyide01/kanon-rw5](https://github.com/xuanyide01/kanon-rw5). Its `package.json` declares `"license": "MIT"` (no standalone LICENSE file in the upstream repository); its README states it only contains reader project source, conversion scripts and tests, with original copyright held by Visual Arts / Key / Prototype.
- Upstream `kanon-text.ttf` reports `© 2014-2021 Adobe (http://www.adobe.com/), with Reserved Font Name 'Source'.`; upstream ships no font license file. The generated fonts are included in the source archive; regenerate locally or remove them if redistribution rights are not cleared.
- The official vertical cover comes from Steam `Kanon` (app 2850310) `library_600x900_2x.jpg` (600×900), center-cropped to 3:4 and resized to a 900×1200 PNG; copyright Visual Arts / Key and the respective rights holders; confirm cover permission before public use.
- Port code follows this repository's MIT LICENSE; TJpgDec, LVGL, ESP-IDF and upstream components follow their respective licenses, detailed in the release asset `THIRD-PARTY-LICENSES.zip`.
