<p align="right"><a href="README.zh_CN.md">简体中文</a> · <strong>English</strong></p>

# Generated pack (not source)

`yahbs.pack` is produced by `tools/yahbs/build_pack.py` from the frozen inputs in
the delivery directory (`../yahbs-port-20261126/source`). It contains the story
scripts, 320x180/120x180 strip JPEGs, 4-bit alpha, 24 kHz Ogg Opus audio, the CG
table and the VM bytecode.

The pack is a local build input, not a committed source file. It contains
original story, image and audio assets; the frozen site states no redistribution
license and no author authorization record was found. Public redistribution of
the pack or of a firmware image that embeds it needs permission from the rights
holder. The delivery directory holds the exact reviewed bytes and SHA-256.

The font subset under `assets/fonts/` is derived from Noto Sans SC under SIL
OFL 1.1; see `assets/fonts/OFL-1.1.txt`.
