<p align="right"><a href="README.zh_CN.md">简体中文</a> · <strong>English</strong></p>

# Hamidashi resource pack

`air_pack.bin` is generated locally from a pinned checkout of [xuanyide01/hamidashi-rw5](https://github.com/xuanyide01/hamidashi-rw5) commit `2cebcd752e07d57ad9ecbf60b6f19f60814094e2`.

It is intentionally not committed because it embeds the original *Hamidashi Creative* script, images, music, opening frames, and title art. Those assets have no confirmed redistribution license. Generate it with the commands in the root README; the build stops with a clear error until the file exists. Build each package with its own pack and `-DHAMIDASHI_PKG=0..4` (common, hiy, kan, asu, shi).
