<p align="right"><a href="README.zh_CN.md">简体中文</a> · <strong>English</strong></p>

# Kanon content pack (not committed)

`air_pack.bin` is generated from the pinned upstream checkout and embeds original game assets (text, backgrounds, sprites, CG, OP frames, title/logo, audio). It is intentionally excluded from Git.

Generate it from a checkout of `https://github.com/xuanyide01/kanon-rw5` (`src/common`):

```bash
python tools/kanon_pack.py \
  --source <path-to-kanon-rw5>/src/common \
  --stage1 <kanon-stage1-analysis-dir> \
  --out main/air_data/air_pack.bin \
  --manifest build/kanon-pack-manifest.json
```

The release pack is 6,396,972 bytes with SHA-256 `85ca60d86a1ff7f91be3a3c4c4dde703e78dc94a23b4ae47fb9bd20728688c0d` and profile B192 (192×108 stage, scene q36, sprite q60 4:4:4 + 4-bit alpha, title/logo q45, OP 5 fps 768 cues → 670 unique frames q38, 8 kHz mono IMA ADPCM). `air_pack.bin` is embedded into the app with `EMBED_FILES`; it must exist before `idf.py build`.

`tools/audit_kanon_pack.py` reconciles the pack against the source graph/gallery/OP and the Stage 1 analysis; `tools/kanon_font.py` regenerates the 16px/20px fonts and `air_font_metrics.h` from the pack chartab plus UI literals.
