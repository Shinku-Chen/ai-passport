<p align="right">
  <a href="RELEASE-NOTES.zh_CN.md">简体中文</a> · <strong>English</strong>
</p>

# AOI TORI Galgame · v1.0.0-aoitori

AOI TORI is set in a missionary boarding school for girls, hidden in the mountains. Shiratori Ritsu is the only man allowed on campus and the school's priest; he can bring peace to those he touches, but carries a past he cannot undo. When a new transfer student arrives, the quiet order of the academy begins to shift.

This is an unofficial offline landscape port for the FoloToy AI Passport, built from a pinned snapshot of xuanyide01's REDMI Watch 5 conversion. It retains 100 story nodes, 184 script chunks, 46,987 dialogue lines, four endings, CG gallery, three music tracks and the 417-frame opening. Three-key reading, auto-read, fast-forward, three manual save slots and automatic progress all work offline.

This release uses the q9 image pack and includes the recall-return and preview-save guard fixes. A selective q10 variant showed no visible improvement on the same `ev_mr12_01a` image, so q9 remains the default. The complete opening has passed a device run with sound and return; the first-cold-boot Opus stack-guard anomaly remains open. Full four-route device play, all CGs and endings, 30-minute sleep and power-loss writes are not yet individually verified.

## Firmware

| File | Bytes | SHA-256 |
| --- | ---: | --- |
| `FoloToy-AI-Passport-full.bin` | 8,295,976 | `d150c87a2789113d7e8681d7e2e924e0745e4869a51adbc4e6f5cf24a9ce57b3` |
| `FoloToy-AI-Passport.bin` (app only) | 1,571,872 | `7766a58c8c08064b2782fa7d1a7f419ed598cb78c422e284ac0d1d00210c44a5` |
| `aoitori-pack.bin` (q9 pack) | 6,526,504 | `95e9aa60b11aaffb100a3873ba50533268a755aaac40a637bb4fc51e00befe0f` |

The partitioned layout is unchanged: NVS at `0x9000` (0x6000), PHY at `0xF000` (0x1000), factory app at `0x10000` (0x1A0000), and assets at `0x1B0000` (0x650000). The app ends at `0x18FC1F`; the q9 pack ends at `0x7E9627`.

## What is included

- All 100 upstream story nodes, 184 chunks, 46,987 dialogue lines and four choice options; 24,959 lines keep their speaker names.
- Full 320x180 art area and a 60 px dialogue panel; three complete small-font lines or two complete large-font lines.
- Sprite composition from the source `@sp` coordinates plus `sprite-meta` face offsets, with per-pixel 4-bit alpha.
- Three manual save slots plus automatic progress, Continue, history, text size, text speed and auto speed.
- CG gallery, chapter preview, three complete music tracks and an independent 417-frame OP gallery entry.
- Recall return no longer reports a read error; preview disables the save entry and the write path re-checks the preview flag. Normal reading still saves.

## Controls

```
y   0..179   320x180 art
y 158..179   fitted speaker plate
y 180..239   dialogue panel
```

| Key | Short | Long |
| --- | --- | --- |
| OK | complete the page, or next page/line | in-game menu / back |
| UP | advance | fast-forward while held |
| DOWN | advance | toggle auto-read |

The title menu opens the gallery for CGs, chapter previews, music and the OP. Ordinary gallery browsing is silent; explicit music and OP playback have audio. A gallery preview never writes progress or unlocks.

## Install

For a new installation, use the official web flasher at <https://ai-passport.folotoy.cn/tools/web-flasher/> with `FoloToy-AI-Passport-full.bin`, or write the full image at `0x0` with esptool. A full write contains 0xFF over the NVS and PHY regions, so it clears existing settings and saves. The app works offline; no network or account setup is required.

For a board that already carries the q9 pack `95e9aa60` and the matching partition layout, the app-only image can be written to `0x10000..0x18FC1F`. That preserves NVS, PHY and the q9 assets, but it does not install the rebuilt bootloader. If full-image identity is required, use the full image instead.

## Verified scope

- **Build: PASS** — ESP-IDF 5.5.3, repository `./tools/validate.sh --firmware`; merged image layout PASS.
- **Host tests: PASS** — repository static gate and host tests, including the reader walk, real 32-bit LVGL/TJpgDec with the production 16 KiB pool, 2,546 JPEGs / 3,200 composites, the 417-frame OP runtime, audio worker checks, the 30-minute threshold/order model, and four-route/four-ending host coverage.
- **Device tests: PARTIAL** — on the AOI TORI test board, the q9 full image and the app-only update were written. The user reported the recall return and overall use as normal, and the complete OP as complete playback with sound and return normal. The serial log records 121.457 s, 5,830,530/5,830,530 samples and no panic. The 417-frame count is host coverage, not a device frame count. The P0 user checks for music gallery, choice switching and 8–10 s idle remain valid.

## Known issues and unverified scope

- **OPEN: first cold-boot Opus stack-guard anomaly.** The first boot after the q9 full write hit an `ETS_ASSIST_DEBUG` stack-guard interrupt in `aoi_audio` at `silk_decode_frame`; 5/5 subsequent resets were clean. The captured SP was inside the printed bounds. Whether this is a real overflow or a bounds/false-positive issue is not proven.
- Full four-route device play, all CGs and endings, and the complete 417-frame device count are not verified.
- 30-minute device sleep, wake and progress preservation are not verified; only the host threshold/order model passes.
- Target heap high-water/largest block and NVS power-loss atomicity are not verified.
- q10 is not adopted: on the same `ev_mr12_01a` image the user reported no visible difference, so there is no visible-improvement evidence for q10.

## Source and attribution

- Upstream conversion: <https://github.com/xuanyide01/aoitori-rw5>
- Pinned upstream commit: `cdc3c51878b221c16c8699143e751d2913393d3f`
- Reader source: <https://github.com/Shinku-Chen/ai-passport/tree/release/aoitori-20261202>
- Planned release tag: `v1.0.0-aoitori`

This is an unofficial fan port and is not affiliated with Purple software or the upstream author. The original game's text, artwork, music and fonts remain with their respective rights holders. The source commit does not include the generated media pack; it is produced locally from a user-supplied copy of the pinned upstream snapshot. See [Third-party notices](THIRD-PARTY-NOTICES.md) for the software licences and the media/font evidence gaps. Confirm redistribution permission before publishing the firmware or generated font data.
