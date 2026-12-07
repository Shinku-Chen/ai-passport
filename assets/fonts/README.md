<p align="right"><a href="README.zh_CN.md">简体中文</a> · <strong>English</strong></p>

# AIR Chinese font subset

air_cjk_16.c and air_cjk_symbols.txt are generated locally from the font
shipped in the pinned xuanyide01/air-rw5 checkout. The generated C font is
intentionally not committed: the upstream font file declares no license file
in that repository, even though its metadata identifies an Adobe
Source-derived family.

Generate both files with tools/gal_font.py as described in the repository
README. The build will stop with a clear error until the generated C file
exists.
