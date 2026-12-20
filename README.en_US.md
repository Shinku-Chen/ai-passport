# Hamidashi Creative — FoloToy AI Passport 320×240 Landscape Galgame

<p align="right">
  <a href="README.md">简体中文</a> · <strong>English</strong>
</p>

An offline port of xuanyide01's REDMI Watch 5 Simplified-Chinese five-route port of *Hamidashi Creative* (ハミダシクリエイティブ) to FoloToy AI Passport: ESP32-C3, 8 MB Flash, no PSRAM, three-button controls, 240×320 panel used in landscape. The firmware reads embedded flash packs byte-for-byte and needs no filesystem, Wi-Fi, or Bluetooth.

> **Unofficial fan port.** Original scenario, artwork, music, OP, and cover artwork of *Hamidashi Creative* are copyrighted by Madosoft and their respective rights holders. The upstream port is xuanyide01/hamidashi-rw5 (commit `2cebcd752e07d57ad9ecbf60b6f19f60814094e2`, v0.1.0). This source branch excludes the content pack (`main/air_data/air_pack.bin`), cover, device logs, NVS data, and build outputs; redistributing firmware, embedded original assets, the font, or the cover requires the appropriate rights-holder permission. Permissions for other titles do not automatically cover this work.

## Current release: v1.0.0-hamidashi (five packages)

| Package | Scope | Ch. | Nodes / frames | Choices | Memories | Gallery groups / items | pack B | app B | app headroom B | full B |
| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Package | Scope | Ch. | Nodes / frames | Choices | Memories | Gallery groups / items | pack B | app B | app headroom B | full B |
| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| common | Common route (ch. 1–46) + Hiromu normal ending | 46 | 93 / 10,300 | 16 | 0 | 7 / 47 | 7,058,836 | 8,261,264 | 61,808 | 8,326,800 |
| hiy | Izumi Hiyori route (21 ch.) | 21 | 52 / 5,464 | 4 | 6 | 22 / 184 | 6,533,308 | 7,735,968 | 587,104 | 7,801,504 |
| kan | Tokiwa Kano route (20 ch.) | 20 | 50 / 5,638 | 4 | 5 | 21 / 161 | 6,150,584 | 7,353,248 | 969,824 | 7,418,784 |
| asu | Nishiki Asumi route (22 ch.) | 22 | 56 / 5,888 | 8 | 5 | 21 / 176 | 6,479,836 | 7,682,496 | 640,576 | 7,748,032 |
| shi | Kamakura Shio route (20 ch.) | 20 | 42 / 4,805 | 2 | 5 | 22 / 160 | 5,975,884 | 7,178,544 | 1,144,528 | 7,244,080 |

- App headroom is relative to the 8,323,072 B factory partition (`0x10000–0x7F0000`); all five packages fit.
- Full-image SHA-256 values:

| Package | full bytes | full SHA-256 |
| --- | ---: | --- |
| common | 8,326,800 | `02c5f681a0d94d5aaad578b6ce1b9647a6b67bfe64e54e83e6de33706cd0414b` |
| hiy | 7,801,504 | `cc34b36d54241b2c0f685f3e6db1ba3ddfdd99ed0ac5c647036ab1521c384d4c` |
| kan | 7,418,784 | `ab98fe73b65345381a28dac46a9dd8fabadf564712773be77fe79b4141140068` |
| asu | 7,748,032 | `c58cba4f66bff5a1351430b9fad215249c6642672517f2942a971836130ed7b8` |
| shi | 7,244,080 | `da6c01a554da0fbd09221838f15fcdac507008ad4d180dced7f16764823c5035` |

- Full app / ELF / pack / bootloader / partition hashes and verification status are in `docs/hamidashi/STATUS.md`.

## Install order and cross-package progress

1. **Route packages are standalone playable.** With shared progress all zero (`unlocked_mask=0`, `clear_mask=0`), each route package (hiy / kan / asu / shi) shows "妃爱线 / 华乃线 / 亚澄线 / 诗樱线 · 可游玩" on the title screen. New Story starts at that route's first entry node (`hiy_01` / `kan_01` / `asu_01` / `shi_01`), Continue with no autosave also starts the route, Chapter Select lists and enters only that route's chapters, and Extras lists only that route's memories and gallery. Routes not installed in the current package still show "需切换路线包" (switch route package).
2. **The common package keeps the original route gating and handoff unlock.** In the common package, advance through the common route (or use Chapter Select → Common) to the `com_45` handoff branch. The screen shows the unlocked route and asks you to switch to the corresponding route package; OK returns to title. The unlock bit is written to the shared NVS `hamidashi/prog` key `unlocked_mask`.
3. **Shared progress remains readable and writable.** All packages share NVS namespace `hamidashi`; save keys are still prefixed per package (`c_* / hiy_* / kan_* / asu_* / shi_*`). Finishing a route still writes `clear_mask`, and switching back to the common package still reflects the unlocked/cleared record; `unlocked_mask / clear_mask` is simply no longer a gate for the route package's own route.
4. **Important: all five attachments are full images.** Writing a full image from 0x0 overwrites the NVS/PHY region and may erase shared progress, saves, and settings. To preserve progress across packages, write only the app region at `0x10000` (slice the full image from `0x10000` onward and use e.g. `write_flash 0x10000 app.bin`). After a full-image write, route packages remain directly playable, but existing saves and clear/unlock records are cleared.
5. Full images were not installed from 0x0 on a physical device. Verification covers app-only writes/readbacks/boot captures on COM5 plus user visual checks for common and shi (see `docs/hamidashi/STATUS.md`). This standalone-route update is offline build and host verification only; no device was changed.

### Reference route unlock choices (common package; non-spoiler; route packages are standalone playable)

- hiy (Izumi Hiyori): 喜欢 → 和锦一起 → 先去说服常磐 → 雅典娜式 → 和常磐一起走 → 养我一辈子 → 去钓鱼
- kan (Tokiwa Kano): 喜欢 → 和锦一起 → 先去说服常磐 → 斯巴达式 → 和常磐一起走 → 我总有一天要独立 → 去钓鱼
- asu (Nishiki Asumi): 喜欢 → 和锦一起 → 先去挽留锦 → 斯巴达式 → 和常磐一起走 → 我总有一天要独立 → 去钓鱼
- shi (Kamakura Shio): 喜欢 → 和锦一起 → 先去说服常磐 → 斯巴达式 → 和诗樱学姐一起走 → 去 → 我总有一天要独立 → 去钓鱼

(Chapter Select can start from chapter 12 to cover the early choices; kan/asu can also start at chapter 25 with shorter paths; see `docs/hamidashi/STATUS.md`.)

## Features

- **Five routes and five endings**: Common 46 chapters + Hiyori 21 + Kano 20 + Asumi 22 + Shio 20 chapters; 129 chapters, 293 nodes, 32,095 dialogue frames, 34 choices, 21 memories, 93 gallery groups / 728 items, including Hiromu's normal ending and each heroine's ending.
- **Reading layout**: 320×180 stage plus a 60 px dialogue panel, speaker plate outside the panel, 16 px three-line text by default and a 20 px two-line large-text setting; no page indicator on pages.
- **Visuals**: backgrounds/EV/SD/CG at 320×180 q38; full-screen CG is 320×180 top-aligned with the bottom 60 px retained as panel/black; sprites are encoded at on-screen destcap180 with up to five simultaneous layers.
- **Sprite edge-fix build**: body JPEG 4:4:4 direct color + 1 bpp mask (threshold 128) + 1 px color bleed; face soft alpha (3-bit for common, 4-bit for route packs) with premultiplied bilinear alpha-over; sprite JPEG quality q77 for common and q90 for route packs.
- **Audio**: 8 kHz mono IMA ADPCM; the 76.06 s title theme (306,344 B) and 89.56 s OP theme (359,800 B) are retained; no per-line voice acting.
- **OP**: 320×180 q30, 2 fps, 177 frames, 89,690 ms using 2 fps timing, look-ahead decode, and dual-strip DMA; a standalone entry exists under Extras → OP Animation, and the story triggers OP at `com_24` frame 192.
- **Font**: 16 px / 4 bpp `air_cjk_16` generated from upstream `hamidashi-text.otf`, 3,500 code points with 0 missing; the NotoSansSC variable-font Thin default is not used.
- **UI**: title, chapter select (5 routes / 129 chapters), CG gallery, memory recall per route, directory, OP gallery, settings, about; 3 manual save slots plus autosave, history; idle dim at 60 s, screen off at 300 s, deep sleep at 1800 s.
- **Cross-package saves**: all packages share NVS namespace `hamidashi`; save keys are prefixed per package (`c_* / hiy_* / kan_* / asu_* / shi_*`), while `prog` stores `clear_mask / unlocked_mask / selected_route / handoff`. Route packages no longer gate their own route on `unlocked_mask` and are standalone playable; finishing a route still writes `clear_mask`.

## Three-button controls

| Action | Reading | List / menu |
| --- | --- | --- |
| OK short | Advance; complete typewriter first | Confirm / enter |
| OK long | Open game menu | Back / previous level |
| UP short | Advance | Move cursor up |
| UP long | Fast-forward while held | — |
| DOWN short | History | Move cursor down |
| DOWN long | Toggle auto-read | — |

## Build (bring your own upstream assets)

This repository contains the port source, build scripts, generated font, and character inventory, but not:

- `main/air_data/air_pack.bin` (original scenario, images, audio, OP frames, and title art)
- release cover, cover candidates, device/serial logs, NVS/PHY data, or build outputs

`main/air_data/air_pack.bin` is ignored by Git and the build stops with a clear error until it exists. Generate five packs from the pinned upstream checkout (Python packages: Pillow, fontTools, imageio-ffmpeg, numpy):

```bash
git clone https://github.com/xuanyide01/hamidashi-rw5 build/upstream-hamidashi
git -C build/upstream-hamidashi checkout 2cebcd752e07d57ad9ecbf60b6f19f60814094e2

# common: sprite q77 / 4:4:4 / face 3-bit
python tools/hamidashi_pack.py --profile s320 --source build/upstream-hamidashi \
  --out build/final5_bleed/common/hamidashi.bin \
  --sprite-q 77 --sprite-subsampling 0 --face-alpha-bits 3 --routes com

# route packs: sprite q90 / 4:4:4 / face 4-bit
for r in hiy kan asu shi; do
  python tools/hamidashi_pack.py --profile s320 --source build/upstream-hamidashi \
    --out build/final5_bleed/$r/hamidashi.bin \
    --sprite-q 90 --sprite-subsampling 0 --face-alpha-bits 4 --routes $r
done
```

Build one package at a time in an activated ESP-IDF 5.5.3 environment (`HAMIDASHI_PKG`: common=0, hiy=1, kan=2, asu=3, shi=4):

```bash
cp build/final5_bleed/common/hamidashi.bin main/air_data/air_pack.bin
idf.py -B build/common -DHAMIDASHI_PKG=0 build
idf.py -B build/common merge-bin -o FoloToy-AI-Passport-full.bin
```

Font regeneration is documented in `assets/fonts/README.md`; pack profiles, source payload measurements, and version matrix are in `docs/hamidashi/PROVENANCE.md` and `docs/hamidashi/STATUS.md`.

## Source, verification, and licensing

- Release source branch: `release/hamidashi-20261220` (tag `v1.0.0-hamidashi`); the source archive contains the complete port code, scripts, generated font, docs, and tests, without packs, cover art, logs, or NVS.
- Upstream port: https://github.com/xuanyide01/hamidashi-rw5/tree/2cebcd752e07d57ad9ecbf60b6f19f60814094e2
- Build / host / device verification status and unverified items: `docs/hamidashi/STATUS.md`.
- Provenance, licenses, and rights gaps: `docs/hamidashi/PROVENANCE.md` and `THIRD-PARTY-LICENSES.zip` attached to the release.
