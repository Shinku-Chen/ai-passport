<p align="right"><a href="mahoyo-port.zh_CN.md">简体中文</a> · <strong>English</strong></p>

# Mahoyo implementation notes

Scope and controls are in the [README](../../../README.en_US.md). The pinned
upstream is [mahoyo-rw5](https://github.com/xuanyide01/mahoyo-rw5), commit
`921ce071c533934854aa017b886bb1e77f7f59a8`. Earlier delivery runs retain historical
source, binaries and failures; their claims do not describe this candidate.

## Content and portraits

Only OP video and its playback row are removed. Both full music tracks, 23,093
sentences, 244 nodes, 100 options, 29 chapters and 401 CG entries remain. The pack
declares no-video explicitly; missing video in an unmarked pack is still an error.
Speakers are unavailable upstream and are never inferred from portraits.

The reviewed source-path mapping covers 80 torso/severely cropped PNG groups.
Identity and source/target SHA are checked. Only three kin outfit28 images may use
the user-approved outfit12 alternative. The two aok source PNGs shared by outfit
IDs02/04 validate both aliases. Poses/expressions can differ, and slight original
hair cropping remains in a few alternatives.

Placement uses actual quantized body alpha and the selected face viewport, not an
arbitrary empty-margin threshold. Body and destination patch move together below
the 19px header; the source-atlas selection stays unchanged. Short alternatives
remain attached to the lower stage edge. The background is never shifted/cropped.

## Offline packing and integrity

The pinned `tools/mahoyo_quality_profile.json` normally uses JPEG q22 for story
backgrounds and q30 for CG/title images, retaining the lower-error measured choice
per image. Pixel dimensions stay224x126; no extra source detail is invented.
JPS1 shares only byte-identical JPEG chunks, with full reconstructed JPEG CRC and
pool/reference-section CRCs. Standard rather than per-image Huffman tables were
measured and rejected because their actual shared representation was larger.

MIR/MIV16 retain a separate four-bit per-pixel alpha residual: 0/255 are exact,
maximum alpha error8/255. MIV is the same one-byte code stored by columns. Decoding
uses the same20,480-byte workspace, and the row/column flag fits existing image
descriptor padding. Palettes are selected for sampled visible regions; no image
has a higher measured alpha-weighted RGB error than the baseline. These metrics
and JPEG display projections are not physical-screen quality acceptance.

Pixels outside every possible ART/SPR sampling rectangle may be made transparent.
The storage-only change was checked against all5,356 production C composites and
80 real LVGL frames, byte-identically. The intentional palette/JPEG improvements
are separately checked against independent source/reference calculations.

TEXT strings retain the same sorted unique pool and bounded8KB raw blocks. SPCZ
retains512 26-byte sprite records per block. Zopfli0.4.3 runs offline only, choosing
the smaller of its standard zlib output and zlib9; the target retains its low-level
tinfl decoder, Adler validation, raw sprite CRC and strict length/count checks.
Host dependencies are pinned in `tools/requirements-mahoyo-pack.txt`.

AUDT2 changes only packet envelopes: original length2..127 occupies seven index
bits, and the eighth restores the TOC0x78/0xf8 prefix. Every original Opus packet
is reconstructed byte-for-byte into128B task-local scratch before the unchanged
decoder. Unrepresentable inputs are rejected. AUDT1 remains supported. The format
does not change24kbps/48kHz, sample counts, pre-skip, speed, pitch or song duration.
Production C packet dumps are checked against offline source packet SHA values;
the music worker separately verifies full-track sample counts and lifecycle faults.

## Runtime and verification

The225x127 RGB565 canvas is57,150B, with three225x43 descriptors at source rows
0/42/84 and screen y0/60/120, scale366/256 and top-left pivot. The copied edge guard,
320x180 art,60px body,3/2 text lines and19px chapter/status bar stay unchanged.
Same-visual FF retains the bound descriptors and media generation; shared-canvas
reuse, return and faults invalidate correctly. No extra full-frame buffer or LVGL
pool is introduced. Audio remains priority6 and never calls LVGL; its task stack
stays24KiB, with an added bounded128B packet scratch.

Partitions remain factory0x10000/0x17a000 and assets0x18a000/0x676000, leaving
NVS/PHY unchanged. The selected pack is6,766,566B (8,218B assets headroom). Native
build, full static gate, PE32 real LVGL/TJpgDec, source pixel/audio comparisons and
matching merged-image/archive identity must be recorded per delivery. Host results
do not establish audible continuity, high-water marks, physical pixels, all routes,
long-run stability or power-loss behavior. The published release keeps the run-39 accepted app bytes (app-only update; the same app is also inside the full image). User acceptance covered a 001 long press across 030, release stop, 037/401 opening, 401→400→401 and the 001/401 boundaries, return keeping the current selection, and continuous CG BGM. Per-image traversal of all 401 entries, sleep/deep-sleep audio and serial-instrumented keys remain unverified.
