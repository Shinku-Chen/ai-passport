<p align="right"><a href="STATUS.zh_CN.md">简体中文</a> · <strong>English</strong></p>

# Kanon B192 single-pack port status

## Version matrix (2027-01-02 final)

| Artifact | Bytes | SHA-256 |
| --- | ---: | --- |
| full image (`FoloToy-AI-Passport-full.bin`) | 8,155,440 | `7ba823f48e008f2a1b9901333cd980ce259fed2181c6e46b60093ab71438d870` |
| app (`FoloToy-AI-Passport.bin`, @0x10000) | 8,089,904 | `0d816fefff151f22e32efa9b93909df3d9bc4609fc44bc29df37af31b6273507` |
| pack (`air_pack.bin`) | 6,396,972 | `85ca60d86a1ff7f91be3a3c4c4dde703e78dc94a23b4ae47fb9bd20728688c0d` |
| ELF (`FoloToy-AI-Passport.elf`) | 17,842,084 | `2abecdbae0ab40f19044b2afed97451c227cca8ca7737ecbf5f7e7c57c14613b` |
| bootloader | 21,024 | `5856b64cd7e5472af7d5491345ab5b1ea94297f22a627a15ab4ad20bf5148d67` |
| partition table | 3,072 | `420931e3f5af072d899b5357c043fd9f283bf165fc9df6113b6d43d82b48a06d` |

- Factory partition: 8,323,072 bytes (`0x10000-0x7F0000`); final app headroom is 233,168 bytes (2.8%).
- Static DRAM from `idf.py size`: 266,600 / 321,296 B (82.98%; `.bss` 188,384 + `.text` 70,488 + `.data` 7,728); 54,696 B remaining.
- COM8 boot heap measured: `heap before app free=min=52,560 B`; ready `free=37,224 B / min=36,392 B`.
- Full image contains 0xFF in the 0x9000-0xF000 NVS gap; flashing full from 0x0 overwrites NVS and clears saves/settings. App-only writes at 0x10000 preserve NVS.

## Content and encoding (pack identical throughout acceptance)

- 1,349 nodes, 37,547 dialogue frames, 520,053 characters, 330 choices, 1,974 next edges, 11 endings, 24 chapter entries (23 upstream + 1B extras), 8 routes.
- 688 content images (164 backgrounds + 142 CGs + 380 sprites + 2 black/white roots), 2 title/logo images, 670 OP frames at 5 fps / 153,570 ms with 768 sampled cues, 2 title/OP 8 kHz mono IMA ADPCM tracks. Total pack images: 1,360.
- 7 gallery tabs (`other` empty), 152 groups, 306 gallery items (142 CG + 164 backgrounds); 152 recall entries (122 story first-occurrence + 30 image-only).
- B192 single-pack profile: 192×108 q36 scenes, 192×108 q60 4:4:4 sprites with 4-bit alpha RLE, 192×108 q45 title/logo, 192×108 q38 OP frames at 5 fps, 8 kHz mono IMA ADPCM.
- Font: 16 px and 20 px / 4 bpp subsets generated from upstream `kanon-text.ttf`: 2,992 codepoints (2,989 pack chartab + 3 UI-only glyphs at U+3010, U+3011 and U+9274), 0 missing, 0 blank non-space glyphs; bitmaps 343,940 B (16 px) + 536,590 B (20 px); line height/baseline 19/3 and 23/3.
- 1B-lite: only `seen120_156474` (extras route, one chapter "Unused Chapter - Makoto Morning") is added as an isolated preview entry; it reads the node's 33 frames then returns to the chapter list in `chapter` mode, writing no NVS/progress and unlocking no ending or CG. The two zero-frame unreachable wrappers (`seen090_154244`, `seen180_135040`) get no visible entry.
- Reachability under real upstream `engine.js` semantics: mature progress reaches 1,346/1,349 nodes, 37,514/37,547 frames, 330/330 choices and 11/11 endings; fresh progress reaches 1,337 nodes / 326 choices / 10 endings (`sayuri_end` needs `maiClear`; `nayukiClear` opens alternate Makoto scene nodes). Upstream README's 1,349 is a static count ignoring gate conditions.

## Build

- **Build: PASS** (ESP-IDF 5.5.3, ESP32-C3, 8 MB Flash, no PSRAM, 160 MHz CPU).
- Chain: B192 pack generation (`tools/kanon_pack.py`) -> NVS 30-slot store `kanon` -> dual 16/20 px fonts + metrics -> per-frame visual deltas + OP 5 fps cue resampling -> audio init before LVGL, audio task priority 6, six I2S descriptors (180 ms at 8 kHz mono) -> final build `7ba823f4…`.
- `tools/verify_firmware.py` PASS: bootloader @0x0, partition table @0x8000, app @0x10000, merged full 8,155,440 B.
- Pack SHA-256 is reproducible from the pinned upstream source with `tools/kanon_pack.py`; `tools/audit_kanon_pack.py` reconciles all sections and rebuilds the 1,360-image BLOB byte-for-byte.

## Host

- **Host: PASS** (`CC=gcc ACTIONLINT=offline ./tools/validate.sh --static`; evidence in delivery `kanon-stage2-20270102/evidence/host-tests.log`).
- `tests/test_kanon_all.c`: 1,349 nodes / 37,547 frames / 330 choices / 1,974 edges reconciled; all 1,360 images probed and decoded through TJpgDec; alpha-over formula; OP 768 cues → 670 unique frames timeline; 11 ending witnesses (855 picks, 140,661 steps / 139,784 lines); 1B preview node and recall 122/30 split; recall arbitrary-frame visual delta; layout constants 320×180 + 60 px / 3 lines, 20 px 2 lines.
- `tests/test_kanon_app.c`: start page and title BGM; three-key semantics (short advance/double click/release no advance/long UP fast-forward stops at OP/choice/ending without selecting/long DOWN auto toggle; short exits auto and advances; menu/history preserve page and cursor); 30 slots + auto; dual font toggle; gallery lock/unlock; image-only and story CG recall isolation; 1B preview stops after 33 frames and returns to chapters with no writes/unlocks; chapter preview to ending with no writes/unlocks; music page; formal `ayu_bad` playthrough (75 picks, 12,277 ticks) unlocks ending mask and CG progress bits.
- `tests/test_kanon_av.c`: 670-frame / 5 fps / 768-cue OP timeline; 670-frame dual-strip DMA pipeline (geometry/bswap/decode failures 0); full 8 kHz IMA ADPCM decode of both tracks (title 1,017,856 samples / 1988 chunks FNV `27a1fd99c0b796f8`; OP 1,228,800 samples / 2400 chunks FNV `aa1981c9b8202526`); OP audio/video delta 30 ms; 6×30 ms descriptor underrun model.
- `tests/test_kanon_store.c`: namespace `kanon`, `cfg`/`prog`/`k00…k29`/`k_auto`, CRC32, corruption bits 0..29 and 30, slot/auto/progress corruption recovery and separation.
- `tools/check_kanon_font_media.py` and `tools/check_glyphs.py`: 0 missing glyphs; U+3000 normalized, U+50A8/U+5E27/U+690D absent from pack and UI copy; `kanon-font-report.json` consistent.

## Device

- **Device: PASS (2027-01-02 final user device acceptance, COM8).** MAC `4c:11:ae:32:6f:50`; full 8,155,440 B flashed from 0x0 in 29.8 s, `Hash of data verified.`, NVS reset.
- Boot 1,931 ms ready: pack=6,396,972 B; ES8311 / audio task priority=6 at 1,494 ms; display 1,626 ms; landscape LVGL 320×240 1,662 ms; buttons 1,692 ms; heap before app 52,560 B / ready free=37,224 B min=36,392 B; no panic/WDT in 15 s capture. One `lcd_panel.io.spi` callback-overwrite warning from the raw OP callback registration; no functional issue observed in user re-test.
- User final re-test passed all items: Chinese title/screen normal; title BGM "Tracks of a Dream" audible with no stutter; OP smooth with no freeze or interruption; dialogue short-press / long-press fast-forward / auto normal; sprites without white edges; B192 visual accepted; CG gallery and CG recall enter/exit normal; extras preview works without writing progress; 20px font switching and save/load normal.
- **Unverified beyond scope**: long soak, thermal/battery runtime, save/load power loss, on-device NVS physical corruption recovery, deep-sleep wake current, and other settings paths outside this acceptance.

## Release binding

- GitHub Release: `v1.0.0-kanon` on branch `feature/port-kanon`; source archive excludes pack, original assets, cover, logs, NVS and build outputs. See repository release page and the delivery folder `kanon-release-20270102/` for asset checksums and community submission preview.
