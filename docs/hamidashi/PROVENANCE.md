<p align="right"><a href="PROVENANCE.zh_CN.md">简体中文</a> · <strong>English</strong></p>

# Hamidashi Creative port provenance and source closure

- Upstream: https://github.com/xuanyide01/hamidashi-rw5
- Pinned commit: `2cebcd752e07d57ad9ecbf60b6f19f60814094e2` (v0.1.0)
- Upstream license facts: the repository has no LICENSE file. `package.json` declares `"license": "MIT"`, but that metadata does not grant redistribution rights for the original game script, images, music, opening, title art, font, or cover.
- Original work: *Hamidashi Creative* (ハミダシクリエイティブ) by Madosoft. Steam metadata for app 1604380 lists developer madosoft and publishers TamaMako gaming and Sekai Project. The upstream README describes the project as an unofficial fan port and states that original rights belong to Madosoft and the respective rights holders.
- Source font: upstream `src/common/hamidashi-text.otf` (1,445,312 B, SHA-256 `cd11ad5f516b423ee34ef3736bd6b6297b8eb300f1a4732d0de7d3e61d5ef94d`). Its name table reports `HamidashiWatchText / Regular`, weight 600, and copyright "Beijing Founder Electronics Co., Ltd."; the upstream README says it was subset from `sourcehansans-medium.otf`. No font license file is shipped.

## Measured upstream source payload (pinned checkout `src/common`)

| Group | Files | Bytes |
| --- | ---: | ---: |
| Images (`images/`) | 2,249 | 15,669,465 |
| Opening frames (`opening/`) | 435 | 3,854,371 |
| Story (`story/`) | 351 | 6,384,133 |
| UI (`ui/`) | 10 | 186,584 |
| Root common files (font, audio, logo, graph/scripts) | 12 | 2,452,308 |
| Total | 3,057 | 28,546,861 |

## Production packs (final five-pack build)

| Package | Nodes | Frames | Choices | Memories | Gallery groups / items | Images | Chartab / text codes | Speakers |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| common | 93 | 10,300 | 16 | 0 | 7 / 47 | 1180 | 2,932 / 340,531 | 53 |
| hiy | 52 | 5,464 | 4 | 6 | 22 / 184 | 937 | 2,515 / 192,089 | 35 |
| kan | 50 | 5,638 | 4 | 5 | 21 / 161 | 856 | 2,470 / 191,332 | 23 |
| asu | 56 | 5,888 | 8 | 5 | 21 / 176 | 982 | 2,293 / 159,847 | 16 |
| shi | 42 | 4,805 | 2 | 5 | 22 / 160 | 800 | 2,530 / 156,485 | 33 |

| Package | Pack bytes | SHA-256 | Serialization |
| --- | ---: | --- | --- |
| common | 7,058,836 | `df78a9b55d0d330550e48ffb682a85a9d7d67735b9cd19fab147e6304608d6e4` | 320x180 q38 art; sprite destcap180 q77 4:4:4 / face 3-bit; title 320x180 q45; OP 320x180 q30 2 fps / 177 frames / 89,690 ms; 8 kHz mono IMA ADPCM |
| hiy | 6,533,308 | `1961820f9d25414ebe3a8565e1469d2bb8c88e857f937f455defaae32cc79253` | same art/OP/audio; sprite q90 4:4:4 / face 4-bit |
| kan | 6,150,584 | `bdffb27b95c06180642468f169559aa8850f25e6f0c1a3c1d2cd95568c1e8b79` | same art/OP/audio; sprite q90 4:4:4 / face 4-bit |
| asu | 6,479,836 | `1a98917ee97e9bd6f19e805354c0c2f8877b666e4fee212391057852da1c4fb1` | same art/OP/audio; sprite q90 4:4:4 / face 4-bit |
| shi | 5,975,884 | `34bf0be74987e6dacae2eff3b4f021d223c1285f24dacbb2ea601a6ba7e0ab69` | same art/OP/audio; sprite q90 4:4:4 / face 4-bit |

Body sprites use 1 bpp masks (threshold 128) with a 1 px edge color bleed to avoid black fringes. Face layers use soft alpha (3-bit for common, 4-bit for route packs) with premultiplied bilinear alpha-over. Title/OP audio uses mono IMA ADPCM at 8 kHz (title 306,344 B / 76.056 s; OP 359,800 B / 89.557 s). OP has 177 frames at 2 fps (89,690 ms). Each pack contains one gallery tab with 7/22/21/21/22 groups and 47/184/161/176/160 items (93 groups / 728 items total), 21 memories (0/6/5/5/5), 293 nodes and 32,095 frames overall. The generated font `air_cjk_16` has 3,500 code points at 16 px / 4 bpp, line height 19, baseline 4, with 0 missing and 0 fallback glyphs.

## What this source branch includes and excludes

Included:

- Port implementation under `main/air`, raw-strip display handoff under `components/bsp`, `main/main.c`, and vendored TJpgDec with its `LICENSE.txt`.
- Build and verification tools: `tools/hamidashi_pack.py`, `tools/hamidashi_font.py`, `tools/gal_font.py`, `tools/hamidashi_analyze.py`, `tools/hamidashi_host_render.py`, and repository validation.
- Host tests: `tests/test_hamidashi_all.c` and `tests/test_hamidashi_op_dma.c`.
- Generated font and character inventory: `assets/fonts/air_cjk_16.c`, `assets/fonts/air_cjk_symbols.txt`, and `main/air/air_font_metrics.h`.
- Documentation and release metadata under `docs/hamidashi/` and `assets/fonts/README.md`.

Excluded:

- `main/air_data/air_pack.bin` and original script, images, audio, OP frames, or title art.
- Release cover and cover candidates.
- Device serial logs, NVS/PHY dumps, build outputs, and exploratory profiling scripts.

## Reproduction

The build requires a local checkout of the pinned upstream commit, Python packages Pillow, fontTools, imageio-ffmpeg, and numpy, and ESP-IDF 5.5.3 for firmware builds. Exact commands are in the root README. Five final pack commands use profile `s320` with sprite `q77/4:4:4/face 3-bit` for common and `q90/4:4:4/face 4-bit` for hiy/kan/asu/shi, with `--routes` scoping each pack's nodes, gallery, and memories. Firmware build definitions are `HAMIDASHI_PKG=0..4` (common, hiy, kan, asu, shi).

## Frozen release binding

Release branch: `release/hamidashi-20261220`; tag: `v1.0.0-hamidashi`; base: `origin/main` `c89f6a3fc4bdd48a78f45f83eb3edb0deb4aacf8`.

| Package | full bytes / SHA-256 | app bytes / SHA-256 | pack bytes / SHA-256 | ELF bytes / SHA-256 |
| --- | --- | --- | --- | --- |
| common | 8,326,800 / `02c5f681a0d94d5aaad578b6ce1b9647a6b67bfe64e54e83e6de33706cd0414b` | 8,261,264 / `138a45aa9f7d09f9806e6e52b67a96b7dfd32c26478789fd911c2bbb858881d2` | 7,058,836 / `df78a9b55d0d330550e48ffb682a85a9d7d67735b9cd19fab147e6304608d6e4` | 17,981,848 / `fc4f5e95cd381003514e385e1c2e35ed6e2ab191c3738c0860b708ce7c0a050c` |
| hiy | 7,801,472 / `dda64e1d2922f5fc830ee20e7bf9adf0ebd1cad498b0d23a4e5d99227930de8c` | 7,735,936 / `cd2db8cf699821dbbd8d9b5f088253cf66d0258634a668cd9012df1630c6a349` | 6,533,308 / `1961820f9d25414ebe3a8565e1469d2bb8c88e857f937f455defaae32cc79253` | 17,457,968 / `6de82c4deb37086f9e26a4f78af2d0820de6ce2a0007c20d5d771c676c502c0f` |
| kan | 7,418,752 / `46a419cc14e46841a809c62862b037ec603fa06f07e6820a7311323d145a037d` | 7,353,216 / `27c94b8125cada003468ad45b26ff6e32e85605399d0818b36f6e59028ae3096` | 6,150,584 / `bdffb27b95c06180642468f169559aa8850f25e6f0c1a3c1d2cd95568c1e8b79` | 17,072,944 / `f55f34828bd888dd00e77cc59c06fdb8de6492a5bac6a04cf7028f31921f0706` |
| asu | 7,748,000 / `caccaf7ed83442a32d9fc4a9ead1cfbd3d4d9bf063881bcc45c5fbb0aa4d4114` | 7,682,464 / `e09f99a503fb9a4e4ff1c47c2239d5845d40438193937cb2856e69dedafd76b6` | 6,479,836 / `1a98917ee97e9bd6f19e805354c0c2f8877b666e4fee212391057852da1c4fb1` | 17,404,724 / `8d1e85d87b626b34dc9007104a1a77adc161930cef82f140ae0a7691ccedbb34` |
| shi | 7,244,048 / `54919a04b343ba3c3a4cc7b6ba6b905eaf8945931804e0d8908880fb3dfd8533` | 7,178,512 / `c8483fe0bc6586e94bb8df90ca1c2cd9840687df78569df82350a3cda41f732b` | 5,975,884 / `34bf0be74987e6dacae2eff3b4f021d223c1285f24dacbb2ea601a6ba7e0ab69` | 16,900,912 / `3682fe307e4f0dc4bdf141e0127a90fc9ca635b6e9ce0963b7576162723c248a` |

- Bootloader (all five): 21,024 B, SHA-256 `d445c57032dbe0623572cec363ab33a6102b96005f862118f20af46d1c82315a`.
- Partition table (all five): 3,072 B, SHA-256 `420931e3f5af072d899b5357c043fd9f283bf165fc9df6113b6d43d82b48a06d`.
- Layout: bootloader @0x0, partition table @0x8000, app @0x10000; partitions NVS 0x9000-0xEFFF, PHY 0xF000-0xFFFF, factory app 0x10000-0x7F0000 (8,323,072 B). Full images contain 0xFF in the 0x9000-0xFFFF gap; flashing full @0x0 overwrites NVS/PHY.
