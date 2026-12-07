<p align="right"><a href="STATUS.zh_CN.md">简体中文</a> · <strong>English</strong></p>

# AIR port status

## Version matrix

| Candidate | full SHA-256 | full bytes | app SHA-256 | app bytes | Device scope |
| --- | --- | ---: | --- | ---: | --- |
| E2 | 5cfa715099410d90084e5103291eca1e341fc1a9d492a634795c45455b02714a | 8,335,504 | dcb65fee3293a0aa2d0e1ba97ee7ac328eae283551befe6091454f33491bc27b | 8,269,968 | Full install PASS; user visual PASS: title/keys, CG full-screen/color, OP title-BGM stop and OP music start, 2 fps OP, return-to-title BGM. |
| E3 | e664ac7c738b2cad6b3d92c9e190fcd481eccfcd0716546452583e5ce4c29306 | 8,335,504 | 47f2e76f701dfd5e0e113504680ca46073702d3dce07c87a4a0321746bfa02ff | 8,269,968 | Full install and boot PASS; user visual check for the sprite-mask stride fix was not recorded. The fix is carried into E4. |
| E4 | 1bf122f39eef43c43b9cc8742b5d4a0f58ea74818c10a1a44c65886535174915 | 8,336,208 | 9377b2cd55a5d2c49d2534bf48d1bad2154d9c162cfcc2eed1f517b5baf1db3a | 8,270,672 | App-only install at 0x10000, readback and boot PASS; user menu acceptance PASS: four route entries, lock notices, long-OK return. Full image/bootloader not written on the E4 board. |

## Build

- PASS. Standard firmware gate on the E4 source: app 8,270,672 B; merged full 8,336,208 B; verify and archive capsule 1bf122f39eef43c43b9cc8742b5d4a0f58ea74818c10a1a44c65886535174915.
- Static RAM: DRAM 261,144 / 321,296 (81.28%), .bss 183,912, .data 7,340.
- Full image segment layout: bootloader @0x0 (21,024 B), partition @0x8000 (3,072 B), app @0x10000 (8,270,672 B). The full image contains the E4-rebuilt bootloader 45d9c929...; the E4 board keeps its earlier bootloader because only the app was written.
- app partition free: 52,400 B (0.63%).

## Host

- PASS. Static gate: 440 text files, repository checks and host tests.
- Route unlock matrix: unlock_flag 0/1/2/3/4 × clear 0..15; PASS.
- Four route entries: Dream/Summer/Air/Hatsukoi entry node, first frame, chapter title, node ID and OP-frame uniqueness; PASS.
- 15/15 endings: host graph audit and in-engine witness; PASS. This is not a device per-ending walkthrough.
- Pack/engine, mask stride, audio switch/stop/resume, save snapshot, node-ID spot checks, glyph coverage (152 UI code points) and actionlint; PASS.
- Route entry union: 1,001/1,089 nodes; chapter-select union 1,010/1,089; 79 upstream-unreachable nodes unchanged.

## Device

- E4 COM6 / MAC 4c:11:ae:30:b9:78: one app-only write at 0x10000, Hash verified, full readback SHA matched the frozen app. Partition/NVS/PHY bytes unchanged before/after. Bounded boot capture: ELF fff9f1059..., pack 7,135,836 B, LVGL 320×240, no NO_MEM/panic/WDT/extra reset.
- E4 user menu acceptance (2026-12-08): four route entries visible, lock notices normal, long-OK returns to title. The original Chinese wording is recorded in STATUS.zh_CN.md.
- E2 device acceptance is recorded for the exact E2 build; E3 has flash/boot evidence but no recorded user visual acceptance for the sprite fix.

## Unverified

- Entering each route's story on the E4 board; actual clear-flag unlocking by completing routes; NVS save/load after power loss; long-duration soak; 6 kHz audio quality; ES8311 6 kHz/MCLK warning's long-term effect.
- Full-image installation and full-image boot on the E4 board; the full image's bootloader/partition were not written. A full install may erase existing saves and settings.
- 15/15 endings on device.
