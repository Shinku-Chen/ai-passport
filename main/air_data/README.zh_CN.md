<p align="right"><strong>简体中文</strong> · <a href="README.md">English</a></p>

# Kanon 内容包（不提交进 Git）

`air_pack.bin` 由固定版本的上游源码生成，内嵌原作文本、背景、立绘、CG、OP 帧、标题/logo 与音频；因包含原作素材，故意不纳入 Git。

从 `https://github.com/xuanyide01/kanon-rw5` 的 `src/common` 检出可生成：

```bash
python tools/kanon_pack.py \
  --source <path-to-kanon-rw5>/src/common \
  --stage1 <kanon-stage1-analysis-dir> \
  --out main/air_data/air_pack.bin \
  --manifest build/kanon-pack-manifest.json
```

发布包为 6,396,972 字节，SHA-256 `85ca60d86a1ff7f91be3a3c4c4dde703e78dc94a23b4ae47fb9bd20728688c0d`，档位 B192（192×108 舞台、场景 q36、立绘 q60 4:4:4 + 4-bit alpha、标题/logo q45、OP 5 fps 768 cue → 670 唯一帧 q38、8 kHz 单声道 IMA ADPCM）。`air_pack.bin` 通过 `EMBED_FILES` 嵌入 app，构建前必须存在。

`tools/audit_kanon_pack.py` 将 pack 与源 graph/gallery/OP 及 Stage 1 分析逐项对账；`tools/kanon_font.py` 从 pack chartab 与 UI 字面量重新生成 16px/20px 字库与 `air_font_metrics.h`。
