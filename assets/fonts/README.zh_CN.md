<p align="right"><strong>简体中文</strong> · <a href="README.md">English</a></p>

# AIR 中文字库子集

air_cjk_16.c 与 air_cjk_symbols.txt 由固定提交的 xuanyide01/air-rw5 中自带字体本地生成。生成的 C 字库刻意不提交：上游仓库没有提供字体许可文件，尽管字体元数据显示其为 Adobe Source 派生家族。

按仓库 README 使用 tools/gal_font.py 生成这两个文件；生成的 C 文件不存在时构建会以明确错误停止。
