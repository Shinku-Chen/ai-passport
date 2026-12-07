<p align="right">
  <a href="README.md">简体中文</a> · <strong>English</strong>
</p>

# AIR · AI Passport 320×240 Landscape GalGame

An offline port of xuanyide01's REDMI Watch 5 Chinese AIR adaptation to the FoloToy AI Passport: 8 MB Flash, no PSRAM, three buttons, 240×320 panel used in landscape. The resource pack is embedded in Flash and read by byte offset; no filesystem, Wi-Fi, or Bluetooth is required.

> **Unofficial fan port.** The original AIR script, art, music, OP and cover remain with Visual Arts / Key / Prototype. This public source tree does not include the original resource pack, generated font, script, images, audio or cover. Redistributing the firmware or those assets requires permission from the rights holders. Approvals for other works do not cover AIR.

## Current release candidate: v1.0.0-air (E4)

- full: 8,336,208 B, SHA-256 1bf122f39eef43c43b9cc8742b5d4a0f58ea74818c10a1a44c65886535174915
- app: 8,270,672 B, SHA-256 9377b2cd55a5d2c49d2534bf48d1bad2154d9c162cfcc2eed1f517b5baf1db3a
- ELF: 17,878,724 B, SHA-256 fff9f1059b81a94736d7407260666e43d87d39642a7c6e5eef6c4d8322c9800b
- app partition free: 52,400 B (0.63%)
- Device: E4 app-only write, readback and boot passed on COM6; the user visually confirmed the Dream / Summer / Air / Hatsukoi route entries, lock notices, and long-OK return to title. The full image and bootloader were not written on the E4 board; a full install replaces existing saves and settings.
- 15/15 endings are host graph-audit and in-engine witness evidence, not a per-ending device walkthrough.

## Coverage

- Complete script: 1,089 nodes, 49,211 frames, 124 choice nodes, 266 choices, 26 chapters, 15 endings. A host graph audit and an in-engine witness suite confirm all 15 endings are reachable.
- Every referenced background (131), CG (164), OTH event image (107) and sprite (495, stored at 0.45 scale); 151 CG gallery groups / 295 variants.
- Chinese dialogue uses a 16 px / 4 bpp subset font: 3,229 code points, 0 missing glyphs.
- Title BGM and OP audio (6 kHz mono IMA ADPCM). The OP animation is 2 fps / 240×135 / q20, 305 frames, 188.56 s; it has a gallery entry and triggers at frame 107 of the Dream opening node seen170.
- The title New Story entry opens a route list: Dream is always available; Summer requires a Dream clear; Air requires a Summer clear; Hatsukoi requires an Air clear. Locked routes are shown as locked; starting one begins a full new game at that route entry. The title BGM continues in the route list, stops on entering the story, and resumes on returning to the title.
- Three manual save slots plus an auto slot, history, text/auto speed, volume, dialogue opacity, chapter unlock, and ending records.

## Visual and audio tradeoffs

- CG gallery/display uses a 320×240 full-screen cover (the 155 4:3 sources are not cropped; the 9 special images are cover-cropped); the story stage remains 320×180 with a 60 px dialogue panel.
- OP frames are 240×135 upscaled to a centered 320×180 letterbox (30 px black bars top and bottom, no stretching).
- Backgrounds are 320×180 JPEG q40, full-screen CGs q32, sprites 0.45 scale / q55, and audio 6 kHz. These are explicit tradeoffs for the 8 MB target, not silent omissions.

## Controls

| Input | While reading | In lists / choices |
| --- | --- | --- |
| OK short | Advance; finish typing first | Confirm |
| OK long | Menu | Back |
| UP short | Advance | Move up |
| UP long | Fast-forward while held | — |
| DOWN short | History | Move down |
| DOWN long | Toggle auto-read | — |

Idle: dim at 60 s, screen off at 300 s, deep sleep at 1800 s; any key wakes to the title.

## Build (bring your own upstream assets)

This repository intentionally does not contain:

- main/air_data/air_pack.bin (original script, images, music, OP)
- assets/fonts/air_cjk_16.c and air_cjk_symbols.txt (generated from the upstream font)

They are ignored because the upstream assets have no confirmed redistribution license. Generate them from the pinned commit:

    git clone https://github.com/xuanyide01/air-rw5 build/upstream-air
    git -C build/upstream-air checkout 537b0f793794421b2c6d0bf260d75f1098ba442f
    python tools/air_pack.py --source build/upstream-air --out main/air_data/air_pack.bin       --manifest build/air_manifest.json --art-quality 40 --sprite-scale 0.45       --sprite-quality 55 --audio-rate 6000 --cg-full-quality 32       --op-fps 2 --op-width 240 --op-height 135 --op-quality 20
    python tools/gal_font.py --font build/upstream-air/src/common/air-text.ttf       --out-dir assets/fonts --pack main/air_data/air_pack.bin
    ./tools/validate.sh

Requires an activated ESP-IDF 5.5.3 environment. Resource generation needs Pillow, fontTools, and imageio-ffmpeg.

## Flashing

Flash the merged image from 0x0. This replaces the application and may erase existing saves and settings:

    python -m esptool --chip esp32c3 -p <PORT> -b 460800 write_flash 0x0       build/FoloToy-AI-Passport-full.bin

An app-only update at 0x10000 preserves NVS/PHY, but is not the standard community install path. Verify the port before flashing an unknown device.

## Source and license facts

- Upstream port: https://github.com/xuanyide01/air-rw5, pinned commit 537b0f793794421b2c6d0bf260d75f1098ba442f.
- The upstream repository has no LICENSE file and GitHub reports license null; its code cannot be assumed MIT.
- The original AIR script, art, music, OP and cover belong to Visual Arts / Key / Prototype. The Visual Arts fan-work guideline allows personal non-profit fan works but treats extracted/copied game script, images and music as prohibited "material quotation"; no AIR-specific redistribution permission was found.
- The FoloToy AI Passport community terms require the uploader to own the rights or have lawful authorization; embedding the original assets in a public firmware needs AIR rights-holder permission.
- This port's code follows the repository root LICENSE (MIT). TJpgDec carries its own permissive license (use, modification and redistribution allowed with the copyright notice).
- The upstream air-text.ttf ships without a license file; its name table identifies an Adobe Source-derived copyright. The generated font is excluded from public source; confirm the font license before redistributing a firmware that embeds it.
- Public source branch: release/air-20261208 (pending push). The community source button should point to this branch.
- See docs/air/PROVENANCE.md for the source/asset inventory and docs/air/STATUS.md for build, host, device and unverified status.
