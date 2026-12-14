<p align="right">
  <a href="README.md">简体中文</a> · <strong>English</strong>
</p>

# Maitetsu: Last Run!! Hachiroku Route - AI Passport 320x240 Landscape GalGame

An unofficial Chinese fan port of xuanyide01's REDMI Watch 5 Maitetsu: Last Run!! Hachiroku route release, adapted for FoloToy AI Passport: 8 MB Flash, no PSRAM, three buttons, and a 240x320 panel used in landscape. The whole game runs offline and reads the embedded pack directly from Flash without a filesystem, Wi-Fi, or Bluetooth.

> **Unofficial fan port.** The original Maitetsu: Last Run!! scenario, artwork, music, opening movie, and cover are copyright Lose / HIKARI FIELD. This public source branch does not contain the original content pack (`main/air_data/air_pack.bin`), cover, device logs, or NVS data. Redistributing the firmware, embedded original assets, or cover requires permission from the rights holder. Permission for other titles does not extend to this work.

## Candidate release: v1.0.0-maitetsu86 (two packages)

| Package | Chapters | Segments | pack | app | full | ELF |
| --- | --- | ---: | ---: | ---: | ---: | ---: |
| Part 1 | Chapters 1-15 | 6,357 | 6,956,884 B | 8,085,536 B | 8,151,072 B | 17,771,388 B |
| Part 2 | Chapters 16-32 | 8,669 | 6,930,780 B | 8,059,536 B | 8,125,072 B | 17,747,024 B |

- Part 1 full SHA-256: `bf145531219b3d975fbfa4b31adc40dc07222986b1426a3572002b01d2d78b69`
- Part 1 app SHA-256: `fd259ea5413d5ba44ecf57ca6b519460b4b45ff1b5bf1d15cd39c6670e3fd2f7`
- Part 1 pack SHA-256: `359db28d9b15ef81a8baaca3da3bb410eb3150b16b5ee0377dfbe2e0bbd090c3`
- Part 2 full SHA-256: `271afc737ad9805637a11d85f9a6f8641bf931f4127b136ae8702bac004ed39c`
- Part 2 app SHA-256: `e69f12b99b385659769443afb0da4be15877e2520ab5699cfc6f015332ba7c2c`
- Part 2 pack SHA-256: `c8eed9243f21435e58bca89ca2788443b624d1f25e97d82532c4f9c942e0705a`
- app headroom after a 70 KB logo/UI reserve: Part 1 167,536 B; Part 2 193,536 B.
- Device verification of the final font build was app-only at 0x10000 (COM5 Part 1 / COM8 Part 2). The full image at 0x0 was not written to a device. A full installation replaces the app and may erase existing saves and settings.

## Coverage and features

- Complete two-package release: Part 1 covers chapters 1-15 with 6,357 segments; Part 2 covers chapters 16-32 with 8,669 segments (32 chapters and 15,026 segments total), each with chapter select.
- Chinese dialogue uses a 16 px / 4 bpp subset generated from upstream `maitetsu-text.otf` Regular 400 (3,005 code points, 0 missing; the single fallback `U+536B` comes from Microsoft YaHei). Reading uses three lines by default, with a two-line large-text mode in Settings.
- 320x180 stage plus a 60 px dialogue panel, with the speaker label outside the panel. CGs are top-aligned at 320x180 with the lower 60 px kept as the footer; the opening is centered at 16:9.
- The title theme "Omoide no Kessho" loops on the title screen. The opening track and the 2 fps / 240x135 / q20 opening (240 frames, 121.95 s) are retained, with a separate OP player in the title menu.
- Title menu: New Story / Continue / Chapter Select / CG Gallery / OP Gallery / Settings / About. The CG gallery has 27 groups and 279 images in Part 1, and 28 groups and 242 images in Part 2.
- Three manual save slots plus one autosave, history review, and settings for text speed, auto speed, volume, dialogue opacity, and large text.
- Both packages share one NVS namespace and shared progress keys; Part 1 uses `p1s0..p1s2/p1auto` and Part 2 uses `p2s0..p2s2/p2auto`. Chapter select lands at chapter 1 or chapter 16 respectively; cross-package NVS readback still requires on-device verification.

## Visual and audio profile

| Item | Part 1 | Part 2 |
| --- | --- | --- |
| Backgrounds | 192x108 q24 | 192x108 q18 |
| CGs | 240x135 q22 | 240x135 q22 |
| Sprites | destcap180 q55 | destcap108 q48 |
| Audio | mono IMA ADPCM 8 kHz | mono IMA ADPCM 6 kHz |
| Opening | 240x135 q20, 2 fps, 240 frames / 121.95 s | same |

These are explicit tradeoffs for the 8 MB target and two-package layout, not silent losses.

## Controls

| Input | While reading | In lists / menus |
| --- | --- | --- |
| OK short | Advance; finish typing first | Confirm / enter |
| OK long | In-game menu | Back |
| UP short | Advance | Move up |
| UP long | Fast-forward; release to stop | - |
| DOWN short | History | Move down |
| DOWN long | Toggle auto-read | - |

Idle dims at 60 s, turns the screen off at 300 s, and enters deep sleep at 1800 s; any key wakes to the title screen.

## Build (bring your own upstream assets)

This branch contains the port source, build scripts, generated font, and character inventory, but not the generated content pack:

- `main/air_data/air_pack.bin` (original script, images, audio, opening, and title art)
- cover art, device/serial logs, NVS data, or build outputs

`main/air_data/air_pack.bin` is ignored by Git and the build stops with a clear error until it exists. Generate the two packs from the pinned upstream commit:

```bash
git clone https://github.com/xuanyide01/maitetsu86-rw5 build/upstream-maitetsu
git -C build/upstream-maitetsu checkout 1a015a22ccf70fc94c1b6dece62bae93073deb0e

python tools/maitetsu_pack.py --part part1-route --profile t192q45_op240 \
  --out-dir build/packs/part1 --bg-w 192 --bg-h 108 --bg-q 24 \
  --cg-w 240 --cg-h 135 --cg-q 22 --sprite-mode destcap --sprite-h 180 --sprite-q 55 \
  --audio-rate 8000 --op-fps 2

python tools/maitetsu_pack.py --part part2-after --profile t192q33_op240 \
  --out-dir build/packs/part2 --bg-w 192 --bg-h 108 --bg-q 18 \
  --cg-w 240 --cg-h 135 --cg-q 22 --sprite-mode destcap --sprite-h 108 --sprite-q 48 \
  --audio-rate 6000 --op-fps 2
```

Outputs are `build/packs/part1/t192q45_op240/maitetsu_part1-route.bin` and `build/packs/part2/t192q33_op240/maitetsu_part2-after.bin`. Build each package with ESP-IDF 5.5.3 activated:

```bash
# Part 1
cp build/packs/part1/t192q45_op240/maitetsu_part1-route.bin main/air_data/air_pack.bin
idf.py -B build-part1 -DMAITETSU_PART=1 build
idf.py -B build-part1 merge-bin -o FoloToy-AI-Passport-full.bin

# Part 2
cp build/packs/part2/t192q33_op240/maitetsu_part2-after.bin main/air_data/air_pack.bin
idf.py -B build-part2 -DMAITETSU_PART=2 build
idf.py -B build-part2 merge-bin -o FoloToy-AI-Passport-full.bin
```

`merge-bin` writes `build-partN/FoloToy-AI-Passport-full.bin`. Pack generation needs Pillow, fontTools, and imageio-ffmpeg. The static gate is `./tools/validate.sh --static` (pack-dependent host route tests are skipped when no pack is present). Font regeneration is described in `assets/fonts/README.md`.

## Flashing

The merged image is written from 0x0, replaces the installed app, and may erase existing saves and settings. Install Part 1 first, then Part 2:

```bash
python -m esptool --chip esp32c3 -p <PORT> -b 460800 write_flash 0x0 \
  FoloToy-AI-Passport-full.bin
```

An app-only update at 0x10000 preserves NVS/PHY but is not the standard community installation method. Verify the port before flashing; do not flash an unknown device.

## Sources, font, and license facts

- Upstream port: https://github.com/xuanyide01/maitetsu86-rw5, pinned commit `1a015a22ccf70fc94c1b6dece62bae93073deb0e` (v0.1.3).
- The upstream repository has no LICENSE file (GitHub license metadata is null). Although `package.json` has a `"license": "MIT"` field, it does not establish redistribution rights for the original script, images, audio, opening, or font.
- Original rights belong to Lose / HIKARI FIELD. The FoloToy AI Passport community terms require uploaders to own the rights or have lawful authorization; confirm permission before public firmware or community distribution.
- The official portrait cover comes from the Steam store page for Maitetsu:Last Run!! (app 1434480), copyright Lose / HIKARI FIELD; confirm cover permission before public use.
- The generated font `air_cjk_16.c` is derived from upstream `maitetsu-text.otf` (family Maitetsu86WatchText Regular, name-table copyright (c) 2014-2021 Adobe; upstream provides no font license file). It is included in this source branch; if rights are not cleared, regenerate locally with `tools/maitetsu_font.py` or remove it. The single fallback glyph `U+536B` comes from a local Microsoft YaHei installation and is not redistributed here.
- Port code follows this repository's root MIT license. TJpgDec uses its own license (use, modification, and redistribution allowed with the copyright notice retained); ESP-IDF, LVGL, and upstream components follow their respective licenses.
- This project is not affiliated with or endorsed by Lose, HIKARI FIELD, or xuanyide01.
