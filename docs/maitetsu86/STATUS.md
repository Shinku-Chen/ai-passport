<p align="right"><a href="STATUS.zh_CN.md">简体中文</a> · <strong>English</strong></p>

# Maitetsu Hachiroku route port status

## Version matrix

| Package | full SHA-256 | full bytes | app SHA-256 | app bytes | pack SHA-256 | pack bytes |
| --- | --- | ---: | --- | ---: | --- | ---: |
| Part 1 (ch. 1-15) | bf145531219b3d975fbfa4b31adc40dc07222986b1426a3572002b01d2d78b69 | 8,151,072 | fd259ea5413d5ba44ecf57ca6b519460b4b45ff1b5bf1d15cd39c6670e3fd2f7 | 8,085,536 | 359db28d9b15ef81a8baaca3da3bb410eb3150b16b5ee0377dfbe2e0bbd090c3 | 6,956,884 |
| Part 2 (ch. 16-32) | 271afc737ad9805637a11d85f9a6f8641bf931f4127b136ae8702bac004ed39c | 8,125,072 | e69f12b99b385659769443afb0da4be15877e2520ab5699cfc6f015332ba7c2c | 8,059,536 | c8eed9243f21435e58bca89ca2788443b624d1f25e97d82532c4f9c942e0705a | 6,930,780 |

Both packages use the final `maitetsu-text.otf` Regular 400 16 px / 4 bpp font build. The 9-nine font candidate was evaluated and not adopted.

## Build

- PASS. ESP-IDF 5.5.3, ESP32-C3, 8 MB Flash, no PSRAM; firmware layout verified for both packages (`bootloader @0x0`, `partition table @0x8000`, `app @0x10000`, merged full image).
- Partition: NVS `0x9000-0xEFFF`, PHY `0xF000-0xFFFF`, factory app `0x10000-0x7EFFFF` (8,323,072 B); partition table SHA-256 `420931e3...`.
- app headroom: Part 1 237,536 B raw / 167,536 B after the 70 KB logo/UI reserve; Part 2 263,536 B raw / 193,536 B after the reserve.
- Static DRAM (both packages): 277,600 / 321,296 B (86.40%), leaving 43,696 B; static `.data` 7,728 B, `.bss` 199,384 B. Runtime heap and largest contiguous block were not printed by the final firmware.
- The frozen full images have different bootloaders because of build timestamps/image digests; both 21,024 B bootloaders and both partitions were verified.

## Host

- PASS. Full-route host walk: Part 1 15/15 chapters and 6,357/6,357 segments; Part 2 17/17 chapters and 8,669/8,669 segments. Every segment passed 16 px three-line pagination and 20 px two-line (large-text) pagination with actual glyph advances; 0 text losses, 0 overflow lines.
- Glyph coverage: 3,005 code points in `air_cjk_16`, 0 missing; 3,004 primary glyphs from `maitetsu-text.otf` and one fallback `U+536B` from Microsoft YaHei. UI/source check: PASS.
- Pack structure verification: PASS for both production packs; embedded pack bytes in each app match the standalone `pack.bin` SHA-256.
- Release-branch pack reproduction: the documented `tools/maitetsu_pack.py` commands on `release/maitetsu86-20261214` reproduced both frozen pack SHA-256 values exactly (6,956,884 B Part 1; 6,930,780 B Part 2).
- Static gate: `tools/validate.sh --static` PASS on the release branch both without a pack (pack-dependent tests skipped) and with each generated pack copied in (Part 1 15/15 chapters and Part 2 17/17 chapters host route checks plus CG geometry check).
- SSIM (host, baseline source LANCZOS 320x180): Part 1 background 0.6997, CG 0.7639, sprites 0.9442; Part 2 background 0.6959, CG 0.7598, sprites 0.9193.

## Device

- Final build: app-only write at `0x10000` on COM5 (Part 1, `fd259ea5...`, 8,085,536 B) and COM8 (Part 2, `e69f12b9...`, 8,059,536 B); full readback matched; partition, NVS, and PHY bytes were unchanged by the writes.
- Bounded boot captures matched each archived ELF and pack size, reached the title screen, and showed no panic, WDT, OOM, or allocation failure. NVS `maitetsu:prog`/clear state remained intact; the Part 1 `p1auto` change in the capture window was a normal autosave caused by user button input.
- User visual acceptance (2026-12-14): the user described the new Regular 400 font as clear and normal (original Chinese wording recorded in the archived device summary) for the new Regular 400 font on COM5 Part 1 + COM8 Part 2. Scope is limited to that font/readability observation on those two boards; see `maitetsu86-font-device-20261214/SUMMARY.md`.
- The final font build was only installed app-only; the complete final full image was not written or booted on a device. The release-stage web-flasher installation would write from 0x0 and may replace/clear saves and settings.

## Unverified

- Full-image (`0x0`) installation and boot of the final two packages on device; cross-package NVS handoff on device (shared namespace and chapter landing are verified in code/pack data only).
- Large-text layout on device; save/load after power loss; long-duration soak; OP 2 fps visual/audio playback on device; Part 2 6 kHz audio listening quality.
- Runtime free heap and largest contiguous block; full all-chapter playthrough on device.
- The frozen build's About row and OP caption retain the earlier draft text `OP 2fps 192x108`; the actual packaged OP is 240x135 q20 at 2 fps. This cosmetic label does not change playback data and was left untouched to preserve the frozen image.

## Device verification paths

- Part 1: title -> OK (New Story) enters chapter 1; Down x2 -> OK opens chapter select starting at chapter 1; Down x3 -> OK opens the CG gallery; Down x4 -> OK plays the 2 fps OP (OK skips, natural end returns to title).
- Part 2: title -> OK (New Story) enters chapter 16; Down x2 -> OK opens chapter select with the first row at chapter 16; Down x3 -> OK opens the CG gallery; Down x4 -> OK plays the OP.
- Reading: OK/Up short advances; Up long fast-forwards and stops on release; Down short opens history; Down long toggles auto-read; OK long opens the game menu (Continue reading / Save / Load / History / CG Gallery / Settings / Return to title). Lists use Up/Down and OK, with long OK to go back.
