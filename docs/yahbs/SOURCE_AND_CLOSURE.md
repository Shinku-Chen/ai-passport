<p align="right"><a href="SOURCE_AND_CLOSURE.zh_CN.md">简体中文</a> · <strong>English</strong></p>

# Source freeze, closure and capacity

## Frozen inputs

`source/source-manifest.json` records the URL, HTTP status, content type, byte
count and SHA-256 of every downloaded file. `source/raw/` holds the bytes;
`tools/fetch_source.py` reproduces the fetch. All six scripts match the hashes in
the Lead intake. R6 also freezes the public site bundle (index.html, index.js,
index.css, initRegister.js and rain-Bd8ZRQ7x.png) under source/site in the
delivery directory with its own manifest and SHA-256. These original site files
are not committed to the public source branch.

| group | files | bytes |
| --- | ---: | ---: |
| `game/scene/*.txt` | 6 | 57,226 |
| `game/background/*.webp` (20 scenes/CG + title) | 21 | 6,196,530 |
| `game/figure/**/*.webp` | 28 | 6,290,494 |
| `game/bgm/*.mp3` | 7 | 11,345,291 |
| `game/vocal/*.mp3` (rain, notify) | 2 | 509,082 |
| `game/background/logo.webp` | 1 | 18,856 |
| `game/config.txt` | 1 | 231 |
| **total** | **66** | **24,417,710** |

Script SHA-256 (all verified):
`start 88790ea5…df27`, `ch1 fd2594aa…92a2`, `ch2 584385b4…f3ce`,
`ch3 a1bec226…a904`, `good 423b7c32…c725`, `bad 92721d94…003d`.

Engine evidence: OpenWebGAL/WebGAL commit `10e76365491ce09a8fa222bab4b9c9cf3c04b6ed`.
`playEffect` resolves through `fileType.vocal` → `game/vocal/`; title/logo use
`fileType.background` → `game/background/`. Those are the paths actually
requested (HTTP 200), not guesses. `pixiInit` unmounts all pixi performs, so the
rain overlay stops at the second `pixiInit` in chapter 2 while its audio stops at
`playEffect:none -id=rain`.

## Text/VM closure

- Six scenes, 1,178 emitted instructions, 14 labels, 4 choice statements with
  10 options, 828 SAY instructions, 21 intros, 849 text units total.
- 12 Simplified-Chinese paths (3 swimsuit × 2 night × 2 ending); 6 reach
  `good_end`, 6 reach `bad_end`; all 828 SAY instructions are visited.
- Every SAY/INTRO text is byte-identical to the frozen source line (independent
  extractor + C pack verifier); 849 units re-paginate at 16 px and 20 px; intro checks 13/16/20 px with no
  missing glyph and byte-exact rejoining.
- `start` begins with the source language choose. Simplified Chinese is
  selectable; `Traditional Chinese` and `English` carry a named “not ported” gate instead of
  entering `zh_TW/` or `en/`.

## Asset closure

21 backgrounds/CG (including title) + 28 figures + 7 BGM + 2 effects + 12 CG
thumbnails + logo mark = 71 pack assets. Nothing referenced by the frozen scripts
is omitted; there is no OP/video/Live2D reference in these scenes.

## Encoding profiles (measured, not final art direction)

| profile | JPEG | Opus | pack bytes | visible-pixel PSNR mean | notes |
| --- | --- | --- | ---: | ---: | --- |
| lean | q78 | 24 kbps | 2,845,252 | 28.69 dB | smallest, more ringing |
| std (shipped) | q85 | 32 kbps | 3,572,832 | 29.90 dB | default candidate |
| high | q92 | 48 kbps | 5,013,784 | 31.65 dB | still fits the 8 MiB image |

Figures are scored only on pixels with alpha > 8 (the 4-bit alpha mean error is
0.52/15). Backgrounds/CG are scored against the Pillow `cover` reference.
Audio is 24 kHz mono; source music is 160 kbps stereo MP3. The high-profile app
would be ≈6.22 MB (non-pack app 1,209,280 B + 5,013,784 B), below the 8,323,072 B
factory partition; no content deletion is required for any profile.

## Flash / RAM accounting

- Pack 3,572,832 B; R13 app 4,901,296 B; R13 merged image 4,966,832 B; factory
  partition 8,323,072 B with 3,421,776 B free.
- Linker DRAM estimate: used 164,430 B, free 156,866 B (IDF `idf.py size`; this
  is **not** a device high-water measurement).
- Runtime additions not in the static number: I2S TX/RX DMA ≈5.8 KB, LVGL task
  stack 7 KB, audio task stack 16 KB, up to three Opus decoders at 17,828 B each
  (53.5 KB while BGM+rain+SE overlap), NVS/button/heap overhead. Worst-case
  audio overlap therefore needs ≈80 KB of heap; a failed decoder allocation is
  surfaced as an audio fault, not silent playback.
- The stage keeps 32.8 KB of strip scratch and the image decoder 19.3 KB of
  scratch; there is no 115,200 B full-frame stage buffer. R6 rain adds 200
  particles (about 6.4 KB static), a 1.6 KB alpha atlas and one 13 px font table;
  it renders into the existing strips.

## R6 source-derived rain/intro

See RAIN_AND_INTRO.md. Rain uses 50/150 PIXI particles, one-degree container,
five weighted source frames, seed 0x59484253 and an 8x40 atlas. Intro uses
1500 ms line delay, CSS ease-out, 1000+1500*lines blocking, hold/userForward and
13/16/20 px fonts. These are source-derived mappings with the documented
font/atlas approximations, not unsupported feature substitutions.

## Licensing / attribution

Story and art are © the original authors; the site stated no license. The pack is
provided only for the requested local port. Engine semantics are referenced from
OpenWebGAL/WebGAL (MPL-2.0). The bundled font subset is generated from Noto Sans
SC under SIL OFL 1.1; the license text is in `source/fonts/OFL-1.1.txt`.

## Release provenance (2026-12-02)

Official browser release: https://gal.bigfatfish.cc/ (frozen HTTP 200 on
2026-11-27). The title art and metadata use the published Chinese title and
the English title **Your account has been suspended**. The page describes the
work as an all-ages AI-girl fan visual novel; the title-art footer states that
the AI girls are personified characters and the work is not affiliated with any
real company.

The page gives no author real name, contact, redistribution license, or source
repository. No authorization record was found in the frozen site, scripts,
delivery tree, or this repository. Approvals recorded for other works do not
cover this work. The story, 21 backgrounds/CG, 28 figures, 7 BGM tracks and 2
effects (66 source files, 24,417,710 B) remain with their rights holders. The
firmware image embeds the generated pack, so public redistribution of the
firmware also redistributes those original media; confirm permission with the
rights holder before publishing.

Frozen site bundle: 5 files, 1,680,156 B, with SHA-256 for index.css, index.html,
index.js, initRegister.js and rain-Bd8ZRQ7x.png in provenance/site-manifest.json.
The bundle is retained only in the delivery directory for audit; it is not
committed.

Engine semantics reference OpenWebGAL/WebGAL commit
10e76365491ce09a8fa222bab4b9c9cf3c04b6ed (MPL-2.0). No WebGAL source is
vendored into this firmware. The bundled font subset is generated from Noto Sans
SC under SIL OFL 1.1; the license text is in assets/fonts/OFL-1.1.txt.

Official cover material found: https://gal.bigfatfish.cc/og.jpg (1200x630,
176,999 B) and https://gal.bigfatfish.cc/game/background/title.webp (2560x1440,
320,532 B, SHA-256 84dcf64d410fec8b4edeed0ca293297ce4ed605fd213fc3993b59252d90a722a).
https://gal.bigfatfish.cc/game/background/logo.webp is a 2560x1440 tagline card
(18,856 B). No official portrait 3:4 cover was found. The community cover
candidate letterboxes the official title art on a 1200x1600 canvas; it does not
fabricate a screenshot or add characters.

## Licensing / attribution

Story and art are © the original authors; the site states no license and no
author identity. The pack is provided only for the requested local port. Engine
semantics are referenced from OpenWebGAL/WebGAL (MPL-2.0). The bundled font
subset is generated from Noto Sans SC under SIL OFL 1.1; the license text is in
assets/fonts/OFL-1.1.txt. Third-party component licenses are collected in the
release THIRD-PARTY-LICENSES.zip.
