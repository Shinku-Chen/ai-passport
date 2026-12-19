<p align="right"><a href="STATUS.zh_CN.md">简体中文</a> · <strong>English</strong></p>

# Hamidashi Creative port status

## Version matrix (final five-pack build, 2026-12-19)

| Package | full bytes / SHA-256 | app bytes / SHA-256 | pack bytes / SHA-256 | ELF bytes / SHA-256 |
| --- | --- | --- | --- | --- |
| common | 8,326,800 / `02c5f681a0d94d5aaad578b6ce1b9647a6b67bfe64e54e83e6de33706cd0414b` | 8,261,264 / `138a45aa9f7d09f9806e6e52b67a96b7dfd32c26478789fd911c2bbb858881d2` | 7,058,836 / `df78a9b55d0d330550e48ffb682a85a9d7d67735b9cd19fab147e6304608d6e4` | 17,981,848 / `fc4f5e95cd381003514e385e1c2e35ed6e2ab191c3738c0860b708ce7c0a050c` |
| hiy | 7,801,472 / `dda64e1d2922f5fc830ee20e7bf9adf0ebd1cad498b0d23a4e5d99227930de8c` | 7,735,936 / `cd2db8cf699821dbbd8d9b5f088253cf66d0258634a668cd9012df1630c6a349` | 6,533,308 / `1961820f9d25414ebe3a8565e1469d2bb8c88e857f937f455defaae32cc79253` | 17,457,968 / `6de82c4deb37086f9e26a4f78af2d0820de6ce2a0007c20d5d771c676c502c0f` |
| kan | 7,418,752 / `46a419cc14e46841a809c62862b037ec603fa06f07e6820a7311323d145a037d` | 7,353,216 / `27c94b8125cada003468ad45b26ff6e32e85605399d0818b36f6e59028ae3096` | 6,150,584 / `bdffb27b95c06180642468f169559aa8850f25e6f0c1a3c1d2cd95568c1e8b79` | 17,072,944 / `f55f34828bd888dd00e77cc59c06fdb8de6492a5bac6a04cf7028f31921f0706` |
| asu | 7,748,000 / `caccaf7ed83442a32d9fc4a9ead1cfbd3d4d9bf063881bcc45c5fbb0aa4d4114` | 7,682,464 / `e09f99a503fb9a4e4ff1c47c2239d5845d40438193937cb2856e69dedafd76b6` | 6,479,836 / `1a98917ee97e9bd6f19e805354c0c2f8877b666e4fee212391057852da1c4fb1` | 17,404,724 / `8d1e85d87b626b34dc9007104a1a77adc161930cef82f140ae0a7691ccedbb34` |
| shi | 7,244,048 / `54919a04b343ba3c3a4cc7b6ba6b905eaf8945931804e0d8908880fb3dfd8533` | 7,178,512 / `c8483fe0bc6586e94bb8df90ca1c2cd9840687df78569df82350a3cda41f732b` | 5,975,884 / `34bf0be74987e6dacae2eff3b4f021d223c1285f24dacbb2ea601a6ba7e0ab69` | 16,900,912 / `3682fe307e4f0dc4bdf141e0127a90fc9ca635b6e9ce0963b7576162723c248a` |

- App headroom vs 8,323,072 B factory: common 61,808 B; hiy 587,136 B; kan 969,856 B; asu 640,608 B; shi 1,144,560 B.
- Bootloader all five: 21,024 B / `d445c57032dbe0623572cec363ab33a6102b96005f862118f20af46d1c82315a`; partition table all five: 3,072 B / `420931e3f5af072d899b5357c043fd9f283bf165fc9df6113b6d43d82b48a06d`.
- Static DRAM (common ELF): .dram0.data 7,728 B + .dram0.bss 206,920 B = 214,648 B (unchanged by the OP-end fix). The input task stack is 6,144 B (was 4,096 B); runtime boot heap free 19,752 B / min 13,160 B on common.

## Build

- PASS (ESP-IDF 5.5.3, ESP32-C3, 8 MB Flash, no PSRAM). Five packages built from the same source; each app embeds its own pack; full images verified with `tools/verify_firmware.py` (layout, full app segment equals app, embedded pack equals standalone pack).
- Final build chain: initial S320 five-pack build -> sprite edge-fix (common q77 / routes q90, JPEG 4:4:4, body 1bpp + 1px bleed, face 3/4-bit soft alpha) -> OP-end stack/ownership fix (async redraw + 6,144 B input stack; packs unchanged).
- Static gate on the final port build: PASS. Host full-route verification: PASS.

## Host

- Full-route host verification: PASS (5/5 endings, 34/34 choices, 21/21 memories, 129/129 chapters, 93 gallery groups / 728 items, 32,095 frames with 16 px three-line and 20 px two-line pagination, 5-layer scenes, top-aligned 320x180 CG, OP 2 fps geometry/trigger, cross-package handoff, save/restore, all image probes and body 1bpp/face soft-alpha flags).
- OP DMA host tests: PASS (frame order, two-strip ownership, failure paths, drain/release). Full common pack 177-frame natural-end simulation PASS (frames=177, strips=2,655, decode_failures=0, fault=0, outstanding=0).
- Route review (real packs): common FINAL-REPORT sequences and chapter-select jumps reach the correct handoff with no cross-wire; hiy/kan/asu route packs read shared prog, check unlocked_mask, start at hiy_01/kan_01/asu_01, and reach their endings; chapters/memories/gallery are route-scoped.
- Font coverage: 3,500 code points, 0 missing, 0 fallback; generated 16 px / 4 bpp subset from upstream `hamidashi-text.otf`.

## Device

- COM5 app-only writes at 0x10000 (never full @0x0; no boot/table/NVS/PHY writes, no erase-all):
  - common edge-fix app: full readback matched; 30 s boot log ELF/pack matched, no panic/WDT/OOM; user visual acceptance (English rendering: portrait edges gone, clear and normal; original Chinese wording is in the Chinese status page).
  - shi route pack app: full readback matched; 30 s boot log matched shi ELF with pkg=4; NVS unlocked_mask=0x0010 preserved; user visual acceptance (English rendering: unlock display and main text normal; original Chinese wording is in the Chinese status page).
  - common OP-fix app (final): full readback matched; 30 s boot log matched ELF fc4f5e95c... and pkg=0 / pack 7,058,836 B; user replay produced OP finished (natural) -> OP finish input_hwm=3008, no panic/reboot; user visual acceptance (English rendering: returned to the list normally without reboot; original Chinese wording is in the Chinese status page).
- The final common app is currently on COM5; NVS retains the shi unlock bit (0x0010). hiy/kan/asu have only code/host verification and were not flashed.
- Full images were not installed from 0x0 on a device; complete full-image installation and NVS behavior remain unverified on hardware.

## Unverified

- hiy / kan / asu real-device unlock display and main-text playback; real-device clearing/ending and save/load power-loss behavior; cross-package switching on device beyond app-only writes; large-text layout on device; long soak; OP audio/visual quality beyond the COM5 OP natural-end test.
- Full-image @0x0 installation/boot and the effect of full-image flashing on NVS (the merged full image contains 0xFF in the NVS/PHY gap, so it can erase progress/saves).
- Runtime heap/largest free block under long play (boot free heap 19,752 B / min 13,160 B measured on common).

## Verification paths

- Common: title -> OK (New Story) enters `com_01`; Down x2 -> OK opens chapter select (46 chapters); Down x3 -> OK opens Extras (CG 7 groups / 47 items, OP gallery, directory, return). Route handoff: reach `com_45` via the route choices, then OK returns to title.
- Route packs: title shows the route as unlocked after the shared prog bit is set; OK on New Story enters route node 0 (`hiy_01` / `kan_01` / `asu_01` / `shi_01`); chapter select lists only that route's chapters (hiy 21, kan 20, asu 22, shi 20); Extras shows that route's memories and gallery.
