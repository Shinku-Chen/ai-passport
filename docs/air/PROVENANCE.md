<p align="right"><a href="PROVENANCE.zh_CN.md">简体中文</a> · <strong>English</strong></p>

# AIR port provenance and source closure

- Upstream: https://github.com/xuanyide01/air-rw5
- Pinned commit: 537b0f793794421b2c6d0bf260d75f1098ba442f
- Upstream default branch at audit: main (repository size 26,459 KiB)
- Upstream license: no LICENSE file in the repository; GitHub license metadata is null.
- Original work: AIR (Visual Arts / Key / Prototype). Upstream README states the script, art, music and character rights remain with Visual Arts / Key / Prototype.

## Upstream source payload measured from the Git tree

| Group | Files | Bytes | Unique blobs | Unique bytes |
| --- | ---: | ---: | ---: | ---: |
| Art (images/) | 915 | 12,400,522 | 913 | 12,378,480 |
| Story (story/) | 809 | 5,114,980 | 795 | 5,103,853 |
| OP frames (opening/) | 760 | 7,296,715 | 738 | 7,192,462 |
| Font (air-text.ttf) | 1 | 916,432 | 1 | 916,432 |
| Title audio | 1 | 1,220,727 | 1 | 1,220,727 |
| OP audio | 1 | 921,836 | 1 | 921,836 |
| OP timeline | 1 | 11,615 | 1 | 11,615 |
| Gallery index | 1 | 17,615 | 1 | 17,615 |
| UI and app resources | 39 | 414,290 | 39 | 414,290 |
| Other app files | 9 | 82,084 | 9 | 82,084 |
| Source payload total | 2,537 | 28,396,816 | 2,499 | 28,259,394 |

These are Git blob lengths, not the production pack size. The production pack applies the E4 profile below.

## E4 production pack

- Size: 7,135,836 B
- SHA-256: 767b088a8f0deddb20e52d34afedd73b7502355c7dcaa849a3e622279adccc33
- Nodes 1,089; frames 49,211; pictures 2,799; edges 1,592; choices 266; flags 143; chapters 26; endings 15
- Gallery 151 groups / 295 items; images 1,218; text code points 676,092; audio 1,095,848 B
- OP: 305 frames, 188,560 ms, 2 fps, 240×135, q20, 596,873 B
- Profile: art q40, sprite scale 0.45 / q55, audio 6 kHz, CG full q32, OP 2 fps

## What is excluded from the public source branch

- main/air_data/air_pack.bin
- assets/fonts/air_cjk_16.c
- assets/fonts/air_cjk_symbols.txt
- Any original AIR script, image, audio, OP, title art or cover file
- Build outputs, serial captures, device records, credentials and personal data

The upstream code itself is not vendored. The C reader, pack builder and tests in this branch are the port's own implementation; TJpgDec is included under its own license.

## Reproduction

The build requires a local checkout of the upstream commit and Python packages Pillow, fontTools and imageio-ffmpeg. Commands are in the root README. The generated pack and font are ignored by Git.

## Frozen release binding

- full: 8,336,208 B, SHA-256 1bf122f39eef43c43b9cc8742b5d4a0f58ea74818c10a1a44c65886535174915
- app: 8,270,672 B, SHA-256 9377b2cd55a5d2c49d2534bf48d1bad2154d9c162cfcc2eed1f517b5baf1db3a
- ELF: 17,878,724 B, SHA-256 fff9f1059b81a94736d7407260666e43d87d39642a7c6e5eef6c4d8322c9800b
- ELF build version: c89f6a3f-dirty (worktree based on origin/main c89f6a3f)
- Release preparation branch: release/air-20261208; tag: v1.0.0-air
