<p align="right"><a href="STATUS.zh_CN.md">简体中文</a> · <strong>English</strong></p>

# Hamidashi Creative port status

## Version matrix (2026-12-20: standalone route packages update)

| Package | full bytes / SHA-256 | app bytes / SHA-256 | pack bytes / SHA-256 | ELF bytes / SHA-256 |
| --- | --- | --- | --- | --- |
| common | 8,326,800 / `02c5f681a0d94d5aaad578b6ce1b9647a6b67bfe64e54e83e6de33706cd0414b` | 8,261,264 / `138a45aa9f7d09f9806e6e52b67a96b7dfd32c26478789fd911c2bbb858881d2` | 7,058,836 / `df78a9b55d0d330550e48ffb682a85a9d7d67735b9cd19fab147e6304608d6e4` | 17,981,848 / `fc4f5e95cd381003514e385e1c2e35ed6e2ab191c3738c0860b708ce7c0a050c` |
| hiy | 7,801,504 / `cc34b36d54241b2c0f685f3e6db1ba3ddfdd99ed0ac5c647036ab1521c384d4c` | 7,735,968 / `8ba69673eff440a995e835c3e256ba9ad4db925cbea1936e22611709d12fffa2` | 6,533,308 / `1961820f9d25414ebe3a8565e1469d2bb8c88e857f937f455defaae32cc79253` | 17,459,668 / `6ca18b4d7eeb3692dcee8c6bd041272ae714fd8d05b368336eb83439e1d17f06` |
| kan | 7,418,784 / `ab98fe73b65345381a28dac46a9dd8fabadf564712773be77fe79b4141140068` | 7,353,248 / `26a9e791d49413d32bb8de7ed3ae7ad580c3a5e3a495e5b98e11c3359284791d` | 6,150,584 / `bdffb27b95c06180642468f169559aa8850f25e6f0c1a3c1d2cd95568c1e8b79` | 17,074,644 / `7a9658650427357a32fda7f68ad3d8810bb1c9cd5be9c8baf37725c0bc13f88e` |
| asu | 7,748,032 / `c58cba4f66bff5a1351430b9fad215249c6642672517f2942a971836130ed7b8` | 7,682,496 / `1d773b745fc8cc1794d474c83765d74e1111927a3b02079f9f7d37f1c3683d51` | 6,479,836 / `1a98917ee97e9bd6f19e805354c0c2f8877b666e4fee212391057852da1c4fb1` | 17,406,420 / `f6c89386592e17d8ff3edc32d33ebb5b1be9398f95122ea1ce030b6a3f7ea721` |
| shi | 7,244,080 / `da6c01a554da0fbd09221838f15fcdac507008ad4d180dced7f16764823c5035` | 7,178,544 / `9487e65066feb7a6ec83bfc44bad9e7b970c4ace915fdd8a877dc84e38c8f314` | 5,975,884 / `34bf0be74987e6dacae2eff3b4f021d223c1285f24dacbb2ea601a6ba7e0ab69` | 16,902,612 / `eaff27e834a5b1c207253c2dc37158b3b690dd91a2da978c3bc4931452413256` |

- common remains the frozen 2026-12-19 build; only the four route packages were rebuilt. App headroom vs 8,323,072 B factory: common 61,808 B; hiy 587,104 B; kan 969,824 B; asu 640,576 B; shi 1,144,528 B.
- common and the earlier frozen builds use bootloader 21,024 B / `d445c57032dbe0623572cec363ab33a6102b96005f862118f20af46d1c82315a`; the four rebuilt route full images use this build's bootloader 21,024 B / `ea072402ac0536eae96c42b8c3090999b33e93d1e21dd702fe83046909f694ae` (same IDF version and configuration; differs only by build timestamp/checksum). Partition table is identical in all five: 3,072 B / `420931e3f5af072d899b5357c043fd9f283bf165fc9df6113b6d43d82b48a06d`.
- Static DRAM (common ELF): `.dram0.data 7,728 B + .dram0.bss 206,920 B = 214,648 B` (unchanged by the standalone-route update). Input task stack 6,144 B; runtime boot heap free 19,752 B / min 13,160 B on common.
- The modified source was also compiled as common for a code-identity check (not published): compared with the frozen common app, only the 72-byte app descriptor differs (build date/time, ELF SHA, trailing digest); the remaining 8,261,192 bytes are identical. The frozen common attachment is therefore kept.

## Build

- **Build: PASS** (ESP-IDF 5.5.3, ESP32-C3, 8 MB Flash, no PSRAM). common stays frozen; hiy / kan / asu / shi were rebuilt (app/full/ELF) from the same new source with `HAMIDASHI_PKG=1..4`; `tools/verify_firmware.py` checked layout, full app segment equals app, and embedded pack equals the standalone pack; the four pack SHA-256 values are byte-identical to the frozen packs.
- Standalone-route change: `main/air/air_route_policy.h` defines route playability; in route-package builds the package's own route is always playable (no `unlocked_mask` gate), while common builds keep the original gating and handoff code unchanged. Title state, `start_new_game`, `continue_game`, chapter-list and chapter-entry checks in `air_app.c` follow that rule; shared `prog` (`clear_mask/unlocked_mask/selected_route/handoff`) read/write logic is unchanged.
- Final build chain: initial S320 five-pack build -> sprite edge-fix (common q77 / routes q90, JPEG 4:4:4, body 1bpp + 1px bleed, face 3/4-bit soft alpha) -> OP-end stack/ownership fix -> standalone route packages update (engine/app gating and tests only; packs unchanged).

## Host

- Full-route host verification: PASS (5/5 endings, 34/34 choices, 21/21 memories, 129/129 chapters, 93 gallery groups / 728 items, 32,095 frames with 16 px three-line and 20 px two-line pagination, 5-layer scenes, top-aligned 320x180 CG, OP 2 fps geometry/trigger, cross-package handoff, save/restore, all image probes and body 1bpp/face soft-alpha flags).
- OP DMA host tests: PASS (frame order, two-strip ownership, failure paths, drain/release). Full common pack 177-frame natural-end simulation PASS (frames=177, strips=2,655, decode_failures=0, fault=0, outstanding=0).
- Route policy unit test `test_hamidashi_route_policy` PASS: common keeps the original gating (routes 1–4 need `unlocked_mask` or `clear_mask` bits); route packages 1–4 always allow their own route with all-zero progress; other routes still follow shared records and installed state.
- Real `air_app.c` host test `test_hamidashi_route_app` (pkg=1..4) PASS: with prog all zero (`unlocked_mask=0`, `clear_mask=0`, `selected_route=0`, `handoff=0`), the title shows the route progress as playable; (a) New Story starts at the route entry node; (b) Continue with no autosave also starts the entry; (c) Chapter Select enters the route's chapters while other routes show the switch-route-package prompt; (d) normal-mode play from entry reaches the route ending (hiy 10,748 / kan 10,728 / asu 11,009 / shi 9,320 key presses), writes `clear_mask` (0x0002 / 0x0004 / 0x0008 / 0x0010), leaves `unlocked_mask` at 0x0000, and returns to a title showing the cleared state.
- Full pack test `test_hamidashi_all` PASS: the added "standalone zero-prog route" section passes entry-to-ending for all four route packs with prog all zero; 5/5 endings, 129/129 chapters, 21/21 memories, 34/34 choices, 93/728 gallery; common handoff 1/1/1/1 unchanged.
- Font coverage: 3,500 code points, 0 missing, 0 fallback; generated 16 px / 4 bpp subset from upstream `hamidashi-text.otf`.
- Static gate (`tools/validate.sh --static` on the release branch including the new tests): PASS; evidence: `evidence/static-gate-release-branch.log` in the delivery directory.

## Device

- All device records below are from the earlier 2026-12-18 to 2026-12-20 "unlock-gated" builds. This standalone-route update did **not** change any device, flash firmware, or open a serial port; the four rebuilt packages are offline build + host verified only.
- COM5 app-only writes at 0x10000 (never full @0x0; no boot/table/NVS/PHY writes, no erase-all):
  - common edge-fix app: full readback matched; 30 s boot log ELF/pack matched, no panic/WDT/OOM; user visual acceptance (original Chinese wording in the Chinese status page).
  - shi route pack app (old unlock-gated build c8483fe0...): full readback matched; 30 s boot log matched shi ELF with pkg=4; NVS unlocked_mask=0x0010 preserved; user visual acceptance (original Chinese wording in the Chinese status page).
  - common OP-fix app (final, still the current release artifact): full readback matched; 30 s boot log matched ELF fc4f5e95c... and pkg=0 / pack 7,058,836 B; user replay produced OP finished (natural) -> OP finish input_hwm=3008, no panic/reboot; user visual acceptance (original Chinese wording in the Chinese status page).
- The final common app is currently on COM5; NVS retains the shi unlock bit (0x0010). hiy/kan/asu and the four rebuilt standalone route packages have not been flashed.
- Full images were not installed from 0x0 on a device; complete full-image installation and NVS behavior remain unverified on hardware.

## Unverified

- The four rebuilt standalone route packages (app/full/ELF) have no real-device boot, title playable-state display, chapter select, entry-to-ending, or save tests yet.
- Real-device save/load power-loss behavior, cross-package switching beyond app-only writes, large-text layout on device, long soak, and long OP audio/visual observation.
- Full-image @0x0 installation/boot and its effect on NVS (the merged full image contains 0xFF in the NVS/PHY gap, so it can erase shared progress, unlock records, and saves; route packages themselves remain directly playable).
- Runtime heap/largest free block under long play (boot free heap 19,752 B / min 13,160 B measured on common).

## Verification paths

- Common: title -> OK (New Story) enters `com_01`; Down x2 -> OK opens chapter select (46 chapters); Down x3 -> OK opens Extras (CG 7 groups / 47 items, OP gallery, directory, return). Route handoff: reach `com_45` via the route choices, then OK returns to title.
- Route packs (standalone): with prog all zero the title shows the route progress as playable; OK on New Story enters route node 0 (`hiy_01` / `kan_01` / `asu_01` / `shi_01`); Continue with no autosave also starts at the entry; Chapter Select marks the route's chapters as enterable and other routes as needing a package switch; Extras shows only that route's memories and gallery; finishing the route returns to a title showing the cleared state and writes the shared `clear_mask`.
