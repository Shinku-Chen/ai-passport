# YOU and ME and HER: A Love Story — FoloToy AI Passport Offline Port (B192 Single Pack + 1B)

<p align="right">
  <a href="README.md">简体中文</a> · <strong>English</strong>
</p>

An offline port of xuanyide01's REDMI Watch 5 Simplified-Chinese port of *YOU and ME and HER: A Love Story* to FoloToy AI Passport: ESP32-C3, 8 MB Flash, no PSRAM, three-button controls, 240×320 panel used in landscape. The firmware reads an embedded flash pack byte-for-byte and needs no filesystem, Wi-Fi, or Bluetooth.

> **Unofficial fan port.** Original scenario, artwork, music, opening, and cover artwork of *YOU and ME and HER: A Love Story* are copyrighted by Nitroplus and their respective rights holders; the Simplified Chinese text comes from the upstream-integrated localization patch V1.4 (Gallium Nitride). The upstream port is [xuanyide01/totono-rw5](https://github.com/xuanyide01/totono-rw5) at pinned commit `4cfe2665721c7f555e00ec67190136410af689de` (v0.1.5 release material; tag `v0.1.5` is `33da943b8546e23b68c1fceb24d41420296d2f3a`). This source branch excludes the content pack (`main/air_data/air_pack.bin`), cover, device logs, NVS data, and build outputs; redistributing firmware, embedded original assets, the font, or the cover requires the appropriate rights-holder permission.

## Current release: v1.0.0-totono (B192 single pack)

| Artifact | Bytes | SHA-256 |
| --- | ---: | --- |
| full image `Totono-B192-full.bin` | 7,427,728 | `934477403093ffd8e93a8f20d1bef1dab4719488b251e7873eca7ad39c41138a` |
| app (@0x10000) | 7,362,192 | `9ac3a1934f9b162e39d7b3bab7075588283c09b317b9449eacebe301d41c742f` |
| pack `air_pack.bin` | 6,267,488 | `64d3c45224fc7cecafe8fffc957405698318b70d119f0527baff71ea8de368fb` |
| ELF | 17,086,892 | `0dd4aa54df5bbdcb4b13013f31e8c376aef124e20f440ce999c5f2fba78230bd` |
| bootloader | 21,024 | `37a11372c4eee79236562afe168a02cb0226edbc2805b72798fbdf5e9fc148e8` |
| partition table | 3,072 | `420931e3f5af072d899b5357c043fd9f283bf165fc9df6113b6d43d82b48a06d` |

- App headroom is 960,880 B relative to the 8,323,072 B factory partition; `.dram0.bss` is 188,272 B (225,000 B before the memory fixes).
- See [`docs/totono/STATUS.md`](docs/totono/STATUS.md) for the full version matrix, host/device verification, and scope; see [`docs/totono/PROVENANCE.md`](docs/totono/PROVENANCE.md) for provenance, licensing, and source closure.

## Contents and features

- **Complete content**: 632 nodes, 14,864 dialogue frames, 241,218 characters, 229 choices, 10 endings; 979 content images (529 scenes + 450 sprites) + 5 title/logo images; 5 gallery tabs / 209 groups / 407 items; 393 OP frames at 5 fps / 79.65 s (393 cues); 2 tracks of 8 kHz mono IMA ADPCM (title theme "Ai no Yume" 284.971 s + OP theme 79.752 s).
- **B192 single-pack profile**: 192×108 q36 scenes; 192×108 q60 4:4:4 sprites with 4-bit alpha RLE; 192×108 q45 title/logo; 393 OP frames at 192×108 q38, 5 fps; all sprite differentials, gallery items, and sentences are retained with no cuts.
- **Reading layout**: 320×180 stage plus a 60 px dialogue strip; speaker plate outside the strip; 16 px / 4 bpp font, 2,832 glyphs, 0 missing, 0 fallback; three-line pages without page numbers; up to 3 sprite layers; sprite white-edge fix uses standard alpha-over (`fg*a + bg*(1-a)`).
- **OP and audio**: dual-strip DMA streaming OP with look-ahead frame decode (all 393 frames at 5 fps retained); OP gallery and story OP; audio task priority 6, six I2S descriptors per direction (180 ms buffering at 8 kHz mono); title theme plays only on title/subpages and stops on entering the story; returning from OP restores it.
- **Four-stage title**: four title images switch by progress: initial / `c_route` / true ending / complete.
- **1B extras / unused chapters**: 124 chapter entries (12 main, 11 radio, 101 unused extras). Each of the 112 upstream nodes unreachable under natural new-game conditions gets a direct isolated preview entry; previews use `chapter` mode, write no NVS/permanent progress, and unlock no ending or CG. The 10 endings remain exclusive to formal playthroughs.
  - Upstream reachability note: the upstream README's "575 reachable" is a static BFS from `z1111` plus the 13 chapter entries that ignores conditions and pre-set flags; under the real source `engine.js` semantics, natural consecutive playthroughs reach 520/632 nodes, 194/229 choices, and 10/10 endings. The 112 unreachable nodes consist of chapter-only radio entries (2), radio flag requirements (10), the `e1151` flag cycle (26), final-select reset (2), trailing edges after unconditional fallbacks (15), and other no-incoming/orphan nodes (57); their 1,276 frames and 116,745 bytes of story chunks are all retained.
- **UI and saves**: title, chapter select (3 routes / 124 chapters), CG and extras (gallery 5 tabs / 209 groups / 407 differentials, chapter select, OP gallery, about, return), game menu, 16-line history, settings; NVS namespace `totono`, 3 manual saves + 1 autosave with CRC checks and corruption notice; saves separated from permanent progress; idle dim 60 s, screen off 300 s, deep sleep 1800 s.

## Three-button controls

| Action | Reading | List / menu |
| --- | --- | --- |
| OK short | Advance; while typing, advances/completes immediately | Confirm / enter |
| OK long | Open game menu | Back / previous level |
| UP short | Advance | Move cursor up |
| UP long | Fast-forward while held (stops at choices/endings without selecting) | — |
| DOWN short | Advance (same as short OK/UP) | Move cursor down |
| DOWN long | Toggle auto-read | — |

## Verification

- **Build: PASS.** ESP-IDF 5.5.3, ESP32-C3, 8 MB Flash, no PSRAM; `tools/verify_firmware.py build_totono` passes; pack reproduces byte-for-byte from the pinned upstream source (SHA-256 `64d3c452…68fb`).
- **Host: PASS.** 14,864-frame reconciliation; 1,377 image probes; all 450 sprites fully decoded/composited; packed 4-bit alpha matches across 450 sprites / 3,441,915 pixels with 0 mismatches; alpha-over regression; 393 frames / 5,895 strips OP pipeline; ADPCM full-track FNV checks; 10 ending witnesses; 1B preview isolation; three-key/page/cursor regression; `TOTONO_HOST_TESTS_OK` / `TOTONO_APP_TESTS_OK` / `TOTONO_AV_TESTS_OK`.
- **Device: PASS (final user acceptance, 2027-01-02, COM8).** Final full image flashed from 0x0 with `Hash of data verified.`; boot reached `ready @1919 ms`, `heap free=42944 min=36360`, audio priority=6, ES8311/codec 8000 Hz OK, no I2S failure or panic/WDT; captured OP stats `max_decode_ms=95 max_tick_ms=108 decode_fail=0`, audio `late_gaps=0 max_gap_ms=0 write_err=0`. Final user re-listening passed: title BGM no stutter; OP completed all 393 frames naturally with no stutter or interruption; title BGM resumed normally; together with title Chinese text, three-key semantics, no sprite white edges, 1B extras entry enter/exit, and dialogue advance / fast-forward / auto, the B192 single-pack version passed final device acceptance.
- **Unverified beyond scope**: long soak, thermal/battery runtime, save/load power loss, NVS corruption recovery on hardware, deep-sleep wake current, and other non-listed edge cases.

## Build (bring your own upstream assets)

This repository contains the port source, build scripts, generated font, and character inventory, but not:

- `main/air_data/air_pack.bin` (original scenario, images, audio, OP frames, and title art)
- release cover, cover candidates, device/serial logs, NVS/PHY data, or build outputs

`main/air_data/air_pack.bin` is ignored by Git and the build stops with a clear error until it exists. Prepare the pinned upstream checkout (Python dependencies: Pillow, fontTools, imageio-ffmpeg, numpy):

```bash
git clone https://github.com/xuanyide01/totono-rw5 build/upstream-totono
git -C build/upstream-totono checkout 4cfe2665721c7f555e00ec67190136410af689de

python tools/totono_pack.py \
  --source build/upstream-totono/src/common \
  --out main/air_data/air_pack.bin

python tools/hamidashi_font.py \
  --font build/upstream-totono/src/common/totono-text.ttf \
  --out-dir assets/fonts \
  --pack main/air_data/air_pack.bin \
  --metrics-header main/air/air_font_metrics.h \
  --report assets/fonts/totono-font-report.json
```

Expected pack: 6,267,488 bytes / SHA-256 `64d3c45224fc7cecafe8fffc957405698318b70d119f0527baff71ea8de368fb`. Firmware build (ESP-IDF 5.5.3):

```bash
idf.py -B build_totono build
python -m esptool --chip esp32c3 merge_bin \
  -o build_totono/FoloToy-AI-Passport-full.bin \
  --flash_mode dio --flash_freq 80m --flash_size 8MB \
  0x0 build_totono/bootloader/bootloader.bin \
  0x8000 build_totono/partition_table/partition-table.bin \
  0x10000 build_totono/FoloToy-AI-Passport.bin
python tools/verify_firmware.py build_totono
```

Host tests (after generating the pack and pointing at the local upstream source):

```bash
TOTONO_SRC=build/upstream-totono/src/common \
  bash tools/run_host_tests.sh build/host-evidence
```

Font generation and licensing notes: [`assets/fonts/README.md`](assets/fonts/README.md); pack notes: [`main/air_data/README.md`](main/air_data/README.md).

## Release source and archive

- Port branch: `feature/port-totono`; tag: `v1.0.0-totono`; base `origin/main` `c89f6a3fc4bdd48a78f45f83eb3edb0deb4aacf8`.
- The complete source archive is exported by `git archive` from the tag and contains port code, scripts, docs, generated font, and tests, excluding the content pack, original assets, cover, device logs, NVS, and build outputs.

## Credits and license

- Unofficial fan port. Original *YOU and ME and HER: A Love Story* scenario, artwork, music, opening, title art, and cover are copyright Nitroplus and the respective rights holders; the Simplified Chinese text is copyright Gallium Nitride and the localization authors.
- The upstream repository has no LICENSE file; `package.json` is private with no license field and does not grant redistribution rights for the original assets.
- The official portrait cover comes from Steam `YOU and ME and HER: A Love Story` (app 1293820) `library_600x900_2x.jpg` (600×900), center-cropped to 3:4 and resized to a 900×1200 PNG; copyright Nitroplus / the respective rights holders; confirm cover permission before public use.
- The upstream `totono-text.ttf` name table reports `© 2014-2021 Adobe ... Reserved Font Name 'Source'` and the upstream repository ships no font license file; the generated font is included in this source branch, and you should regenerate locally or remove it if rights are not cleared.
- Port code follows this repository's MIT LICENSE; TJpgDec, LVGL, ESP-IDF, and upstream components follow their respective licenses, listed in the release attachment `THIRD-PARTY-LICENSES.zip`.
