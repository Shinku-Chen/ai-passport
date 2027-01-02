<p align="right"><a href="PROVENANCE.zh_CN.md">简体中文</a> · <strong>English</strong></p>

# Kanon port provenance and source closure

- Upstream port: https://github.com/xuanyide01/kanon-rw5
- Pinned upstream commit: `d5108e1faa821a69f9bf44d7b0f365fda7dfe5ba` (`main` and tag `v0.1.0`; downloaded source archive `kanon-rw5-main.zip` 27,305,617 bytes, SHA-256 `7d8a367b3e3a0a7124393a8faa35549dfa332eb18c0e6728d439a0de0a434a7d`).
- Upstream version: REDMI Watch 5 Vela QuickApp `com.antigravity.kanon.rw5`, version 0.1.0; upstream README states the project contains reader source, asset-conversion scripts and tests, built as a non-official Simplified Chinese port of Key's *Kanon*.
- Upstream license facts: `package.json` declares `"license": "MIT"` and `"private": true`; the upstream repository has no standalone LICENSE file. Its README copyright section states that all script, artwork, music and character rights of *Kanon* belong to Visual Arts / Key / Prototype, and contains no grant for redistributing original assets.
- Original work: *Kanon* (Key, 1999; Visual Arts / Key / Prototype). Steam store app `2850310` lists developer VISUAL ARTS/Key, publisher VISUAL ARTS, release date 2024-06-19.
- Source font: upstream `src/common/kanon-text.ttf` (835,376 bytes, SHA-256 `6e46b8b8791891395390a9346bed2aad378b1314c59f8abfa630ab8a1c5f2d19`). Its name table reports `KanonWatchText / Regular` and copyright `© 2014-2021 Adobe (http://www.adobe.com/), with Reserved Font Name 'Source'.` The upstream repository ships no font license file.

## Measured upstream source payload (pinned checkout `src/common`)

| Group | Files | Bytes |
| --- | ---: | ---: |
| Total `src/common` | 2,281 | 25,479,854 |
| Images (`images/`) | 688 | 11,185,342 |
| Story chunks (`story/`) | 768 | 2,690,564 |
| Opening frames (`opening/`) | 799 | 8,243,996 |
| UI (`ui/`) | 14 | 156,512 |
| Root common files (graph, gallery, opening.js, font, logo, audio, scripts) | 12 | 3,203,440 |

Exact measured totals used by the pack: 1,349 nodes, 37,547 frames, 520,053 text characters, 330 choices, 1,974 next edges, 79 flags, 11 endings; 688 content images (164 backgrounds + 142 CGs + 380 sprites + 2 black/white roots); 7 gallery tabs (`other` empty), 152 groups, 306 items; 799 OP cue keyframes at 432×243 / 153,570 ms; title BGM 127.013 s (1,040,165 B Opus) and OP BGM 153.580 s (810,552 B Opus); font cmap 2,999 codepoints / 3,000 glyphs.

## Production pack (B192 single-pack build)

| Item | Value |
| --- | --- |
| Bytes | 6,396,972 |
| SHA-256 | `85ca60d86a1ff7f91be3a3c4c4dde703e78dc94a23b4ae47fb9bd20728688c0d` |
| Scenes | 308 at 192×108 q36 JPEG (164 backgrounds + 142 CGs + 2 roots) |
| Sprites | 380 at scaled 192×108-space q60 4:4:4 JPEG + 4-bit alpha RLE (all soft alpha) |
| Title/logo | 2 at 192×108 / 108×108 q45 |
| OP | 670 unique frames from 5 fps / 768 cue ticks (source 799 cues) at 192×108 q38, 153,570 ms |
| Audio | 2 tracks 8 kHz mono IMA ADPCM (2048 samples / 1028-byte blocks): title 510,916 B / 497 blocks; OP 616,800 B / 600 blocks |
| Nodes / frames / choices / endings | 1,349 / 37,547 / 330 / 11 |
| Chapters / routes | 24 (23 upstream + 1B extras) / 8 |
| Gallery | 7 tabs / 152 groups / 306 items; 152 recall entries (122 story + 30 image-only) |
| Fonts | 16 px + 20 px / 4 bpp, 2,992 codepoints, 0 missing, 0 blank glyphs; bitmaps 343,940 B + 536,590 B |

## Release artifacts and cover

- Final full image: 8,155,440 B, SHA-256 `7ba823f48e008f2a1b9901333cd980ce259fed2181c6e46b60093ab71438d870`; app 8,089,904 B, SHA-256 `0d816fefff151f22e32efa9b93909df3d9bc4609fc44bc29df37af31b6273507`.
- Official vertical cover: Steam app `2850310` (`Kanon`) `library_600x900_2x.jpg` (600×900, 214,495 B, SHA-256 `3ddeb1c31d20ad32c5a1752b323f619941e4fafcfabb9a401dbb9bf9bfa50d31`), center-cropped to 600×800 (3:4) and Lanczos-resized to 900×1200 PNG `cover.png` (1,411,577 B, SHA-256 `0c71cc9b2608700f90426451fc60691d25c43cb0174287cd96308c5c0e2c0af7`). Copyright Visual Arts / Key and the respective rights holders; confirm cover permission before public use.
- Release source archive is produced by `git archive` from tag `v1.0.0-kanon` and contains port source, scripts, generated fonts, docs and tests; it excludes `main/air_data/air_pack.bin` (original game assets), cover, device logs, NVS data and build outputs.
- Port code follows this repository's MIT LICENSE; TJpgDec, LVGL, ESP-IDF, Espressif components and upstream materials follow their respective licenses and rights; see `THIRD-PARTY-LICENSES.zip` in the GitHub Release.
