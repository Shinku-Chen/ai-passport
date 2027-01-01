<p align="right"><a href="STATUS.zh_CN.md">简体中文</a> · <strong>English</strong></p>

# TOTONO B192 single-pack port status

## Version matrix (2027-01-02 final)

| Artifact | Bytes | SHA-256 |
| --- | ---: | --- |
| full image (`Totono-B192-full.bin`) | 7,427,728 | `934477403093ffd8e93a8f20d1bef1dab4719488b251e7873eca7ad39c41138a` |
| app (`FoloToy-AI-Passport.bin`, @0x10000) | 7,362,192 | `9ac3a1934f9b162e39d7b3bab7075588283c09b317b9449eacebe301d41c742f` |
| pack (`air_pack.bin`) | 6,267,488 | `64d3c45224fc7cecafe8fffc957405698318b70d119f0527baff71ea8de368fb` |
| ELF (`FoloToy-AI-Passport.elf`) | 17,086,892 | `0dd4aa54df5bbdcb4b13013f31e8c376aef124e20f440ce999c5f2fba78230bd` |
| bootloader | 21,024 | `37a11372c4eee79236562afe168a02cb0226edbc2805b72798fbdf5e9fc148e8` |
| partition table | 3,072 | `420931e3f5af072d899b5357c043fd9f283bf165fc9df6113b6d43d82b48a06d` |

- Factory partition: 8,323,072 bytes (`0x10000-0x7F0000`); final app headroom is 960,880 bytes.
- Static DRAM: `.dram0.data` 7,728 B + `.dram0.bss` 188,272 B = 196,000 B (down from 225,000 B BSS before the memory fixes; the audio stutter fix adds 8 B of OP timing counters).
- Boot heap measured on COM8: initial available heap 130,664 B; `heap before app` 70,764 B; ready `free=42,944 B / min=36,360 B`.
- Full images contain 0xFF in the 0x9000-0xFFFF NVS/PHY gap; flashing full from 0x0 overwrites NVS and clears saves/settings. App-only writes at 0x10000 preserve NVS.

## Content and encoding (pack unchanged through all fixes)

- 632 nodes, 14,864 dialogue frames, 241,218 characters, 229 choices, 712 next edges, 10 endings, 124 chapter entries (12 main, 11 radio, 101 unused extras).
- 979 content images (529 scenes + 450 sprites), 5 title/logo images, 393 OP frames at 5 fps / 79,650 ms with 393 cues, 2 title/OP 8 kHz mono IMA ADPCM tracks.
- 5 gallery tabs, 209 groups, 407 gallery items (all retained).
- B192 single-pack profile: 192x108 q36 scenes, 192x108 q60 4:4:4 sprites with 4-bit alpha RLE, 192x108 q38 OP frames at 5 fps, 192x108 q45 title/logo.
- Font: 16 px / 4 bpp subset generated from upstream `totono-text.ttf`: 2,832 glyphs, 0 missing, 0 fallback; bitmap 318,993 B.
- 1B extras: 112 upstream nodes unreachable under natural new-game conditions are each given a direct isolated chapter entry (`chapter` mode; global sets suppressed; no NVS/progress writes; no ending or CG unlocks). The 10 endings remain exclusive to normal playthroughs. Static closure from initial plus all 124 chapter entries covers 632/632 nodes.
- Upstream reachability facts: the upstream README's "575 reachable" is a static BFS from `z1111` plus the 13 chapter entries that ignores conditions and pre-set flags; under the real `engine.js` semantics, natural consecutive playthroughs reach 520/632 nodes, 194/229 choices, and 10/10 endings. The 112 unreachable nodes comprise 2 chapter-only radio nodes, 10 radio-flag nodes, 26 `e1151` flag-cycle nodes, 2 final-select reset nodes, 15 trailing edges after unconditional fallbacks, and 57 other no-incoming/orphan nodes. Their 1,276 frames and 116,745 bytes of story chunks are retained in the pack and readable via the 1B entries.

## Build

- **Build: PASS** (ESP-IDF 5.5.3, ESP32-C3, 8 MB Flash, no PSRAM, 160 MHz CPU).
- Final chain: B192 single-pack port -> memory/I2S init fix (canvas 210 rows, packed 4-bit alpha, 8-row soft-alpha buffer, 512-sample PCM chunks, audio before LVGL, LVGL 32-line draw buffer) -> sprite alpha-over white-halo fix (`fg*a + bg*(1-a)`) -> audio scheduling fix (audio task priority 6, I2S 6 descriptors/direction = 180 ms at 8 kHz mono, OP/audio stats logs).
- `tools/verify_firmware.py build_totono` passes layout checks (bootloader @0x0, partition table @0x8000, app @0x10000, merged full image).
- Pack SHA-256 reproduces exactly from the pinned upstream source with `tools/totono_pack.py` and the bundled `tools/data/reachability.json`.

## Host

- **Host: PASS** (`tools/run_host_tests.sh`):
  - all 14,864 frames decode non-empty; pack audit `ok: true` (frame text/speaker, choices, edges, endings, galleries, chapter coverage 632/632, image bounds/JPEG headers, OP/audio metadata);
  - all 1,377 images probe; all 450 sprites decode and composite; packed 4-bit alpha matches the byte expander and source PNG quantization over 450 sprites / 3,441,915 pixels with 0 mismatches;
  - alpha-over blend regression (`a=0/8/128/255`); OP first-frame window and all 393 OP frames / 5,895 strips through `air_op_dma`; 393-frame 5 fps cue timeline;
  - ADPCM full-track chunk decoder: title 2,281,472 samples / 4,456 chunks / FNV64 `e7f8ed698341caa4`; OP 638,976 samples / 1,248 chunks / FNV64 `1cbda795826c2d4b`;
  - scheduler model: old 4-desc / priority-4 configuration with 150 ms OP work produces 951 ms underrun over 4 s simulated; new 6-desc / priority-6 configuration produces 0 ms underrun for 150 ms and 240 ms OP work, 180 ms buffer survives 150 ms non-preemptible work, and a 30 ms BGM loop pause produces 0 ms underrun;
  - 10 ending witnesses, fresh-start 26 lines to `a0112` choices, 1B preview isolation, three-key semantics, page/cursor preservation;
  - `TOTONO_HOST_TESTS_OK pack=6267488 frames=14864 images=1377 nodes=632 endings=10`, `TOTONO_APP_TESTS_OK`, `TOTONO_AV_TESTS_OK`.

## Device

- **Device: PASS (final user acceptance, 2027-01-02, COM8 / USB parent `4C:11:AE:32:6F:50`).**
- Final full image `93447740...` flashed from 0x0 with `Hash of data verified.`; NVS reset; boot ELF `0dd4aa54...`; `ready: TOTONO pack=6267488 bytes` at 1,919 ms; `heap free=42,944 min=36,360`; audio task `priority=6`, ES8311 ready, codec opened 8000 Hz / 16-bit / 1ch; no I2S allocation failure, no silent fallback, no panic/WDT.
- Captured OP interaction at frame 41/393 (skip): `OP stats frames=41 strips=615 decode_fail=0 ticks=76 max_decode_ms=95 max_tick_ms=108 heap_free=47200 heap_min=36360`; title BGM 53 blocks and OP 31 blocks: `late_gaps=0 max_gap_ms=0 max_write_ms=89 write_err=0`.
- Lead-relayed final user re-listening conclusion: title BGM has no stutter; OP completed all 393 frames naturally with no stutter or interruption; returning to the title resumes BGM normally. Combined with earlier passed checks (title Chinese text, three-key semantics, no sprite white edges, 1B extras entry enter/exit, dialogue advance / fast-forward / auto), the B192 single-pack version passes final device acceptance.
- One terminal/serial port was used only for flashing and bounded capture; COM8 was closed and released after capture.

## Unverified beyond the accepted scope

- Long-duration soak, thermal/battery runtime, and deep-sleep current.
- Save/load power-loss behavior and NVS corruption recovery path on real hardware.
- Extended sleep/wake cycles and non-listed settings edge cases.
- Complete route/ending walkthroughs are host-verified, not walked end-to-end on device in this acceptance round.

## Verification paths

- Title -> OK (New Story) enters `z1111`; Down x2 -> OK opens chapter select (3 routes / 124 chapters); Down x3 -> OK opens Extras (CG gallery 5 tabs / 209 groups / 407 items, Chapter Select, OP gallery, About, Return).
- 1B preview: Title -> Chapter Select -> select "Unused Chapters / Extras" route -> choose any chapter -> read/advance -> OK on ending/return; preview writes no NVS/progress, unlocks no ending or CG.
- OP gallery: Title -> Extras -> OP gallery; 393 frames at 5 fps / 79.65 s with OP audio; OK skips and returns to the same entry; natural end returns to the same entry.
