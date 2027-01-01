<p align="right"><a href="PROVENANCE.zh_CN.md">简体中文</a> · <strong>English</strong></p>

# TOTONO port provenance and source closure

- Upstream port: https://github.com/xuanyide01/totono-rw5
- Pinned upstream commit: `4cfe2665721c7f555e00ec67190136410af689de` (main tree after the v0.1.5 release; upstream release tag `v0.1.5` is commit `33da943b8546e23b68c1fceb24d41420296d2f3a`). The local source tree used for pack generation matched main's README byte-for-byte; the v0.1.5 tag differs only in the README gallery screenshot update.
- Upstream release: v0.1.5 (REDMI Watch 5 QuickApp package `com.antigravity.totono.rw5`, 20,929,713 bytes).
- Upstream license facts: the repository has no LICENSE file; `package.json` has `"private": true` and no license field. Nothing in the upstream repository grants redistribution rights for the original game script, Simplified Chinese text, images, music, opening frames, title art, font, or cover.
- Original work: *YOU and ME and HER: A Love Story* by Nitroplus. Steam metadata for app 1293820 lists developer Nitroplus and publisher JAST, released 2020-05-25. The upstream README describes the project as an unofficial complete Simplified Chinese port; the Chinese localization is identified there as V1.4 by Gallium Nitride.
- Source font: upstream `src/common/totono-text.ttf` (765,896 bytes, SHA-256 `b2e49bdd22c9f83e236cab8540f0f11916cf25cdf4aba57046bf55a43bd544b0`). Its name table reports `TotonoWatchText / Regular`, version 2.04, and copyright `© 2014-2021 Adobe (http://www.adobe.com/), with Reserved Font Name 'Source'.` The upstream repository ships no font license file.

## Measured upstream source payload (pinned checkout `src/common`)

| Group | Files | Bytes |
| --- | ---: | ---: |
| Total `src/common` | 2,038 | 21,806,074 |
| Images (`images/`) | 979 | 12,501,181 |
| Opening frames (`opening/`) | 393 | 4,386,364 |
| Story chunks (`story/`) | 626 | 1,331,814 |
| UI (`ui/`) | 29 | 186,648 |
| Root common files (graph, gallery, scripts, font, audio, logo) | 11 | 3,400,067 |

The exact measured totals used by the pack are: 632 nodes, 14,864 frames, 241,218 text characters, 229 choices, 712 next edges, 10 endings, 13 upstream chapter entries, 979 images (206 bg, 278 ev, 40 ef, 450 sp, 5 mv), 393 OP frames at 5 fps / 79,650 ms with 393 cues, title BGM 2,279,766 samples / 284.971 s and OP BGM 638,015 samples / 79.752 s (both Opus 48 kHz stereo in the upstream tree), 2,832 font code points, 5 gallery tabs / 209 groups / 407 items.

## Production pack (B192 single-pack build)

| Item | Value |
| --- | --- |
| Bytes | 6,267,488 |
| SHA-256 | `64d3c45224fc7cecafe8fffc957405698318b70d119f0527baff71ea8de368fb` |
| Scenes | 529 at 192x108 q36 JPEG |
| Sprites | 450 at 192x108 q60 4:4:4 JPEG + 4-bit alpha RLE |
| Title/logo | 4 title images + 1 logo at 192x108 q45 |
| OP | 393 frames at 192x108 q38, 5 fps, 79,650 ms, 393 cues |
| Audio | 2 tracks 8 kHz mono IMA ADPCM (2048 samples / 1028-byte blocks) |
| Nodes / frames / choices / endings | 632 / 14,864 / 229 / 10 |
| Chapters | 124 (12 main, 11 radio, 101 unused extras) |
| Gallery | 5 tabs / 209 groups / 407 items |
| Font | 16 px / 4 bpp, 2,832 glyphs, 0 missing, 0 fallback; bitmap 318,993 B |

Pack reachability and 1B notes: the upstream README's "575 reachable" is a static BFS from `z1111` plus the 13 chapter entries ignoring conditions and pre-set flags. Under the real source `engine.js` semantics, natural consecutive playthroughs reach 520/632 nodes, 194/229 choices, and 10/10 endings. The remaining 112 nodes (1,276 frames, 116,745 bytes of story chunks) are unreachable in normal play due to chapter-only radio entries (2), radio flag requirements (10), the `e1151` flag cycle (26), final-select reset (2), trailing edges after unconditional fallbacks (15), and other no-incoming/orphan nodes (57). The pack retains all of them and exposes each through an isolated `chapter`-mode 1B entry (radio 11 + extras 101 = 112); chapter previews suppress global sets, write no NVS/progress, and unlock no endings or CG. The 10 endings remain exclusive to formal playthroughs.

## Final source branch contents

Included:

- Port implementation under `main/air`, raw-strip display/audio support under `components/bsp`, `main/main.c`, and vendored TJpgDec with its `LICENSE.txt`.
- Build and verification tools: `tools/totono_pack.py`, `tools/hamidashi_font.py`, `tools/gal_font.py`, `tools/audit_totono_pack.py`, `tools/check_totono_alpha.py`, `tools/check_totono_font_media.py`, `tools/totono_render_frame.c`, `tools/make_totono_edge_samples.py`, `tools/run_host_tests.sh`, and `tools/data/reachability.json`.
- Host tests: `tests/test_totono_all.c`, `tests/test_totono_app.c`, `tests/test_totono_av.c`, `tests/totono_witness_plans.h`, and `tests/hamidashi_app_stubs/`.
- Generated font and character inventory: `assets/fonts/air_cjk_16.c`, `assets/fonts/air_cjk_symbols.txt`, `assets/fonts/totono-font-report.json`, and `main/air/air_font_metrics.h`.
- Documentation under `docs/totono/`, `main/air_data/README*.md`, and `assets/fonts/README*.md`.

Excluded:

- `main/air_data/air_pack.bin` and original script, images, audio, opening frames, or title art.
- Release cover and cover candidates.
- Device serial logs, NVS/PHY dumps, build outputs, and scratch evidence.

## Reproduction

Requirements: a local checkout of `xuanyide01/totono-rw5` at the pinned commit, Python 3 with Pillow, fontTools, numpy, and imageio-ffmpeg, and ESP-IDF 5.5.3 for firmware builds.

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

Pack generation reproduces 6,267,488 bytes / SHA-256 `64d3c45224fc7cecafe8fffc957405698318b70d119f0527baff71ea8de368fb`. Firmware builds use ESP-IDF 5.5.3 (`idf.py -B build_totono build`), then merge with `esptool merge_bin` and verify with `tools/verify_firmware.py build_totono`.

## Cover provenance

- Official Steam vertical cover for app 1293820: https://store.steampowered.com/app/1293820/ ; source image https://shared.akamai.steamstatic.com/store_item_assets/steam/apps/1293820/library_600x900_2x.jpg (600x900 JPEG, 174,553 bytes, SHA-256 `35e2d09d0113a7861326633a1cf454358e498b05722ec1223c07e26084814cd7`).
- Prepare the 3:4 community cover by center-cropping 600x800 (y=50..849) and Lanczos-resizing to 900x1200 PNG (1,210,342 bytes, SHA-256 `bfa2fd34211d966338e5f34d37f2a72fc97f4f64ee8c027cd3ce6e7e33e5dff4`).
- Copyright Nitroplus / respective rights holders; no public redistribution license was found. Confirm cover rights before public release.

## Frozen release binding

- Release branch: `feature/port-totono`
- Tag: `v1.0.0-totono`
- Base: `origin/main` `c89f6a3fc4bdd48a78f45f83eb3edb0deb4aacf8`

| Artifact | Bytes / SHA-256 |
| --- | --- |
| full | 7,427,728 / `934477403093ffd8e93a8f20d1bef1dab4719488b251e7873eca7ad39c41138a` |
| app | 7,362,192 / `9ac3a1934f9b162e39d7b3bab7075588283c09b317b9449eacebe301d41c742f` |
| pack | 6,267,488 / `64d3c45224fc7cecafe8fffc957405698318b70d119f0527baff71ea8de368fb` |
| ELF | 17,086,892 / `0dd4aa54df5bbdcb4b13013f31e8c376aef124e20f440ce999c5f2fba78230bd` |
| bootloader | 21,024 / `37a11372c4eee79236562afe168a02cb0226edbc2805b72798fbdf5e9fc148e8` |
| partition table | 3,072 / `420931e3f5af072d899b5357c043fd9f283bf165fc9df6113b6d43d82b48a06d` |

- Layout: bootloader @0x0, partition table @0x8000, app @0x10000; partitions NVS 0x9000-0xEFFF, PHY 0xF000-0xFFFF, factory app 0x10000-0x7F0000 (8,323,072 bytes). Full images contain 0xFF in the 0x9000-0xFFFF gap; flashing full @0x0 overwrites NVS/PHY.
