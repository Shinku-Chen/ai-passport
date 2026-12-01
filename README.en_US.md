<p align="right"><a href="README.md">简体中文</a> · <strong>English</strong></p>

# WITCH ON THE HOLY NIGHT · AI Passport port

A Chinese reader for FoloToy AI Passport (ESP32-C3, 8 MB flash, no PSRAM), 320×240 landscape with three buttons.
Data source: [xuanyide01/mahoyo-rw5](https://github.com/xuanyide01/mahoyo-rw5), pinned at `921ce071c533934854aa017b886bb1e77f7f59a8`; original work © TYPE-MOON.
Branch `release/mahoyo-20261201` is based on `b9909c13605413142fb35f28aabcc494a666fa00`.

## Current profile

- All 23,093 lines, 244 nodes, 100 options, 29 chapters and 401 CG entries; history, auto, fast-forward, 30 save slots and settings remain.
- All 1,619 background/CG images use 224×126 JPEG, normally q22 for backgrounds and q30 for CGs, retaining the lower-error setting per image. The two title images follow the same rule. Portraits/faces use 16 colors with independent per-pixel four-bit alpha and palettes fitted to sampled regions.
- The 80 identified torso/severely cropped source groups use reviewed same-character alternatives; only three yellow-shirt images have user-approved outfit changes. Bodies and face viewports move together below the header, with shorter alternatives anchored at the stage bottom. Poses/expressions may differ; slight original hair cropping remains in a few alternatives.
- Only the OP animation and its gallery playback row are removed. Both the title and opening songs remain available for explicit play/stop in Music Gallery, as 24 kbps mono Opus with 48 kHz output.
- A 320×180 reading image above a 60 px text panel, three 16 px lines or two 20 px lines; a 19 px translucent top bar contains chapter/status.
- The upstream data has no per-line speaker field; no speaker is guessed. Tea Time has only the upstream's 13 title cards; character voices and sound effects are absent upstream.

This release keeps the run-39 accepted application bytes (the same app is also inside the full image). User acceptance covered a 001 long press crossing 030, stop on release, 037/401 opening, 401→400→401 and the 001/401 boundaries, return keeping the current selection, and continuous CG BGM. Per-image traversal of all 401 entries, sleep/deep-sleep audio and serial-instrumented keys remain unverified. See the [port notes](docs/development/engineering/mahoyo-port.md).

## Controls

| Screen | Short press | Long press |
| --- | --- | --- |
| Title/lists | Up/down select, OK activates | OK returns |
| Reading | OK/up/down complete the page and turn it, then advance at the last page | Up fast-forwards until release; down toggles auto; OK opens the menu |
| Choices | Up/down select, OK confirms | OK opens the menu |
| Save/load | Select a slot and confirm; overwrite requires a second confirmation | OK returns |
| CG viewer | OK returns to the list | OK returns |

Use the reading menu's return-to-cover row to reach the title. Fast-forward evaluates each line and stops at choices, endings or faults.

## Build and validation

ESP-IDF 5.5.3 is required. Generate a pack from the pinned upstream checkout:

```bash
python3 -m pip install -r tools/requirements-mahoyo-pack.txt
python3 tools/mahoyo_pack.py --source /path/to/mahoyo-rw5 --out build-pack \
  --source-commit 921ce071c533934854aa017b886bb1e77f7f59a8
./tools/validate.sh --static
./tools/validate.sh --firmware
```

The pinned quality profile is `tools/mahoyo_quality_profile.json`. Zopfli runs only during offline packing; target zlib/JPEG decoders stay in use. AUDT2 restores every original Opus packet byte-for-byte, preserving bitrate, sample counts, speed and pitch. Partitions: NVS/PHY, factory at `0x10000` size `0x17a000`, assets at `0x18a000` size `0x676000`.
Deliver a verified full 8 MiB image with matching ELF/MAP. Compilation is separate from hardware acceptance; flashing and publishing require their own authorization.
