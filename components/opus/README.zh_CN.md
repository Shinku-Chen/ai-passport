<p align="right">
  <strong>简体中文</strong> · <a href="README.md">English</a>
</p>

# 内置 Opus 1.5.2

来源：https://github.com/xiph/opus
标签：v1.5.2
提交：ddbe48383984d56acd9e1ab6a090c54ca6b735a6
许可：BSD 风格，见 COPYING。

构建：ESP-IDF 组件，采用可解码的定点配置（`FIXED_POINT=1`、
`DISABLE_FLOAT_API`、`VAR_ARRAYS`），`-Os`、`-ffunction-sections`。
源码目录为上游原样树，仅在顶层 `CMakeLists.txt` 增加构建文件；链接器未引用的
编码器/浮点目标由 section GC 丢弃。
