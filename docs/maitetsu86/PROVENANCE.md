<p align="right"><a href="PROVENANCE.zh_CN.md">简体中文</a> · <strong>English</strong></p>

# Maitetsu Hachiroku route port provenance and source closure

- Upstream: https://github.com/xuanyide01/maitetsu86-rw5
- Pinned commit: `1a015a22ccf70fc94c1b6dece62bae93073deb0e` (v0.1.3, 2026-12-13)
- Upstream license facts: no LICENSE file in the repository; GitHub license metadata is null. `package.json` contains a `"license": "MIT"` field, but no license file accompanies the original game assets and that field does not grant redistribution rights for the script, images, audio, opening, or font.
- Original work: Maitetsu: Last Run!! (Lose / HIKARI FIELD). The upstream README describes itself as an unofficial fan port for REDMI Watch 5 and states that the original rights belong to Lose.

## Upstream source payload measured from the pinned checkout

These are source-file sizes from `parts/<part>/src/common`, not the production pack sizes.

| Group | Part 1 files | Part 1 bytes | Part 2 files | Part 2 bytes |
| --- | ---: | ---: | ---: | ---: |
| Images (`images/`) | 1,356 | 15,166,409 | 1,881 | 11,787,895 |
| Opening frames (`opening/`) | 478 | 3,859,443 | 478 | 3,859,443 |
| Audio (`audio/`, title + opening) | 2 | 1,722,153 | 2 | 1,722,153 |
| Title art (`title/`) | 26 | 1,275,549 | 76 | 3,656,675 |
| Story text (`story/`) | 43 | 832,714 | 62 | 1,293,718 |
| UI assets (`ui/`) | 5 | 39,937 | 5 | 39,937 |
| Font (`maitetsu-text.otf`) | 1 | 655,012 | 1 | 655,012 |
| Logo (`logo.png`) | 1 | 85,298 | 1 | 85,298 |
| Other common files (graph, gallery, image map, scripts) | 19 | 197,553 | 19 | 252,637 |
| Total common files | 1,931 | 23,834,068 | 2,525 | 23,352,768 |

## Production packs

| Item | Part 1 | Part 2 |
| --- | --- | --- |
| Chapters / segments | 1-15 / 6,357 | 16-32 / 8,669 |
| Pack bytes / SHA-256 | 6,956,884 / `359db28d9b15ef81a8baaca3da3bb410eb3150b16b5ee0377dfbe2e0bbd090c3` | 6,930,780 / `c8eed9243f21435e58bca89ca2788443b624d1f25e97d82532c4f9c942e0705a` |
| Background | 192x108 q24 | 192x108 q18 |
| CG | 240x135 q22 | 240x135 q22 |
| Sprite | destcap180 q55 | destcap108 q48 |
| Audio | 8 kHz mono IMA ADPCM; 1,576,952 B | 6 kHz mono IMA ADPCM; 1,183,228 B |
| Opening | 240x135 q20, 2 fps, 240 frames, 121,950 ms, 551,852 B | same |
| Images | 1,597 (1,000 scene/BG, 355 sprites, 2 title, 240 OP) | 2,125 (1,297 scene/BG, 583 sprites, 5 title, 240 OP) |
| Gallery | 27 groups / 279 items | 28 groups / 242 items |
| Chartab / text code points | 2,484 / 144,985 | 2,656 / 207,060 |
| Speakers | 43 | 64 |

Both packs use the generated 16 px / 4 bpp font `air_cjk_16` with 3,005 code points (3,004 primary glyphs plus the `U+536B` fallback from Microsoft YaHei), 0 missing code points, line height 19, baseline 3.

## What is included and excluded in this source branch

Included:

- The port implementation under `main/air`, the raw strip display path in `components/bsp`, `main/main.c`, and the vendored TJpgDec decoder with its `LICENSE.txt`.
- Build and verification tools: `tools/maitetsu_pack.py`, `tools/maitetsu_font.py`, `tools/gal_font.py`, `tools/maitetsu_verify.py`, and repository validation.
- Host tests: `tests/test_maitetsu_route.c` and `tests/test_maitetsu_cg_geometry.c`.
- Generated font and character inventory: `assets/fonts/air_cjk_16.c`, `assets/fonts/air_cjk_symbols.txt`, and `main/air/air_font_metrics.h` (see the font README for the unresolved license boundary).

Excluded:

- `main/air_data/air_pack.bin` and the original script, images, audio, opening frames, or title art.
- The release cover image and cover source candidates.
- Device serial captures, NVS/PHY dumps, build outputs, and exploratory profiling scripts.

## Reproduction

The build requires a local checkout of the pinned upstream commit and Python packages Pillow, fontTools, and imageio-ffmpeg, plus ESP-IDF 5.5.3 for firmware builds. Exact pack generation, font regeneration, and firmware build commands are in the root README. The two final pack profiles are `t192q45_op240` (Part 1) and `t192q33_op240` (Part 2). Regenerating both packs from the documented commands on the release branch reproduced the exact frozen pack SHA-256 values recorded below.

## Frozen release binding

Release branch: `release/maitetsu86-20261214`; planned tag: `v1.0.0-maitetsu86`; base: `origin/main` `c89f6a3fc4bdd48a78f45f83eb3edb0deb4aacf8`.

| Artifact | Part 1 | Part 2 |
| --- | --- | --- |
| full | 8,151,072 B / `bf145531219b3d975fbfa4b31adc40dc07222986b1426a3572002b01d2d78b69` | 8,125,072 B / `271afc737ad9805637a11d85f9a6f8641bf931f4127b136ae8702bac004ed39c` |
| app | 8,085,536 B / `fd259ea5413d5ba44ecf57ca6b519460b4b45ff1b5bf1d15cd39c6670e3fd2f7` | 8,059,536 B / `e69f12b99b385659769443afb0da4be15877e2520ab5699cfc6f015332ba7c2c` |
| ELF | 17,771,388 B / `cc327f6c63a644bf97dd5061355cb38b852880b5336492e7c1d034a6b3266817` | 17,747,024 B / `1e5c9f6fbfe54e2d3ff41b12ee64510f0c3c7338ca0727719e590c60f7fa2544` |
| bootloader | 21,024 B / `dc743f32c2a6b7731f1de903060c7bd892712f9590cd0b18943424a0033f1af2` | 21,024 B / `c950b4d3486b6c622f6b2cb2258934be84a0af5a48ac6a3df3f30a6c6dd488f2` |
| partition table | 3,072 B / `420931e3f5af072d899b5357c043fd9f283bf165fc9df6113b6d43d82b48a06d` | same |
