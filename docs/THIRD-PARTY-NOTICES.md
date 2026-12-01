<p align="right">
  <a href="THIRD-PARTY-NOTICES.zh_CN.md">简体中文</a> · <strong>English</strong>
</p>

# Third-party notices

This repository's own code is MIT-licensed (see the root `LICENSE`). The firmware
also contains third-party software. The full texts for the components below are
in `LICENSES/`.

## Software

| Component | Version | License | Notice |
| --- | --- | --- | --- |
| ESP-IDF | 5.5.3 | Apache-2.0 | `LICENSES/Apache-2.0.txt` |
| LVGL | 9.5.0 | MIT | `LICENSES/LVGL-MIT.txt` |
| TJpgDec | R0.03 | ChaN permissive terms | `LICENSES/TJpgDec.txt` |
| libopus | v1.5.2, commit `ddbe48383984d56acd9e1ab6a090c54ca6b735a6` | BSD-3-Clause style | `LICENSES/libopus-COPYING.txt`, `LICENSES/libopus-NOTICE.txt` |
| miniz | 3.1.2 | public domain / Unlicense | `LICENSES/miniz-UNLICENSE.txt` |
| espressif/button | 4.2.0 | Apache-2.0 | `LICENSES/Apache-2.0.txt` |
| espressif/cmake_utilities | 1.1.1 | Apache-2.0 | `LICENSES/Apache-2.0.txt` |
| espressif/esp_codec_dev | 1.6.2 | Apache-2.0 | `LICENSES/Apache-2.0.txt` |
| espressif/esp_lvgl_port | 2.9.0 | Apache-2.0 | `LICENSES/Apache-2.0.txt` |

The libopus subset is decoder-only, fixed-point, without SIMD/RTCD, and built
with `VAR_ARRAYS`. The upstream patent grant is in libopus's
`LICENSE_PLEASE_READ.txt`; it was not modified here.

## Game content and fonts

- The source commit does not contain `aoitori.pack` and does not contain the
  original `aoitori-text.otf` font file.
- The release firmware contains converted story text, artwork, music and the
  417-frame opening from the pinned upstream snapshot
  `xuanyide01/aoitori-rw5` at `cdc3c51878b221c16c8699143e751d2913393d3f`.
- `assets/fonts/gal_cjk_16.c`, `assets/fonts/gal_cjk_20.c` and
  `assets/fonts/gal_cjk_symbols.txt` are generated subsets derived from
  `aoitori-text.otf` (1,352,968 bytes, SHA-256
  `5e282359dc968531433fc153950e477ce01c8b1c83507f0ba035110b705d0959`)
  found in that upstream snapshot.
- The upstream snapshot has no `LICENSE` file; its README describes an
  unofficial REDMI Watch 5 port. The official Purple software product page
  carries a `©Purple software` notice, but this preparation found no explicit
  licence granting redistribution of the game text, artwork, audio or font.
- **Evidence gap:** this repository does not establish permission to
  redistribute the firmware (which includes the media) or the generated font
  data. Authorizations for other games do not automatically cover this title.
  Confirm the rights before a public upload, or distribute a package that
  excludes the media and generated font data.

## Community cover

- `cover.png` is a 900×1200 (3:4) letterboxed derivative of the official
  character art `char-akari_l-01.png`:
  <https://www.purplesoftware.jp/products/aoitori/img/product/char-akari_l-01.png>
- Original size: 890×1200, 253,907 bytes, SHA-256
  `240a26b70ddf47490c9dff09d05090f36e03347d4877aac023c2337cbb1f4908`.
- The 3:4 canvas adds 5 px on each side; no character art was redrawn, cropped
  or replaced with a generated screenshot. The cover is a presentation asset,
  not a grant of redistribution rights.
- Alternative candidate `cover-mary.png` uses
  `char-mary_l-01.png` (890×1200, 315,327 bytes, SHA-256
  `966bb09f2ef510106bd9d073366216df4b6214622bf36e519765f20801f7c3f0`).
