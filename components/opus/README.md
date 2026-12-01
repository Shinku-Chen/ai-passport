<p align="right">
  <a href="README.zh_CN.md">简体中文</a> · <strong>English</strong>
</p>

# Vendored Opus 1.5.2

Source: https://github.com/xiph/opus
Tag: v1.5.2
Commit: ddbe48383984d56acd9e1ab6a090c54ca6b735a6
License: BSD-style, see COPYING.

Build: ESP-IDF component, decoder-capable fixed point (`FIXED_POINT=1`,
`DISABLE_FLOAT_API`, `VAR_ARRAYS`), `-Os`, `-ffunction-sections`.
The source directory is a verbatim upstream tree with build files added only at
this top-level `CMakeLists.txt`; encoder/float objects not pulled by the linker
are discarded by section GC.
