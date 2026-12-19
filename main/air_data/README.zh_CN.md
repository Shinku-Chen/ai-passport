<p align="right"><strong>简体中文</strong> · <a href="README.md">English</a></p>

# 常轨脱离Creative 资源包

`air_pack.bin` 由固定提交的 [xuanyide01/hamidashi-rw5](https://github.com/xuanyide01/hamidashi-rw5) 本地检出（commit `2cebcd752e07d57ad9ecbf60b6f19f60814094e2`）生成。

该文件有意不提交，因为它内嵌原作《常轨脱离Creative》的剧本、图像、音乐、OP 帧与标题图，而这些素材没有已确认的公开发布许可。按根 README 的命令生成；文件不存在时构建会以明确错误停止。各包使用自己的 pack 与 `-DHAMIDASHI_PKG=0..4`（common、hiy、kan、asu、shi）构建。
