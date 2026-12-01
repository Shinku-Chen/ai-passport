[English](README.en_US.md)

# GINKA · AI Passport 版

少女银花在夏祭中失踪。多年后，流星回到他们长大的小岛，遇见一名与她一模一样的少女，也开始重新拼凑那个夏天的记忆。

这款非官方 GalGame 阅读器将 REDMI Watch 5 移植版的完整图文剧情带到 320×240 的 AI Passport。包含 38 章、START／NEXT／AFTER 主线、四条分支结局、章节试读和 EXTRA 鉴赏，收录 32 组、134 张 CG 与差分。完整剧情采用 160×90 实验媒体档，以适配 8 MiB Flash。沿用上游纯图文形式，无音乐、配音或视频。

## 玩法

- 菜单用 UP／DOWN 移动，按 OK 确认。
- 正文短按 UP 翻页，长按 UP 快进。松手或遇选项时停止。用 UP／DOWN 选中选项，再短按 OK 确认。
- 正文长按 OK 打开菜单，可保存和读取。在 EXTRA 短按 OK 打开 CG 或切换差分，长按 OK 返回。
- 完成 START 解锁 NEXT，完成 NEXT 解锁 AFTER。章节试读不改变路线解锁进度。

冻结真机候选已完成 START → NEXT → AFTER，并正常返回标题。四条分支结局均已在主机测试中到达。开发切片和完整版的内容标识不同，即使保留分区及存档原始数据，完整版仍无法读取开发切片的旧档。

## 源码与本地构建

使用 ESP-IDF 5.5.3 和配备 8 MiB Flash 的 ESP32-C3 AI Passport。将环境变量 `GINKA_CONTENT_PACK` 指向经授权的 160×90 完整内容包绝对路径，再运行 `./tools/validate.sh --firmware`。CMake 会核对 SHA-256 `0e7afc2a931b9a3d19bdeb1c7cc07d6102e9fcbef029a3cbfee74a90785fed94`。内容包需独立提供。分享素材或固件前请查阅第三方许可说明。

[AI Passport 源码分支](https://github.com/Shinku-Chen/ai-passport/tree/release/ginka-20261202) · [REDMI Watch 5 上游 v0.1.2 固定提交](https://github.com/xuanyide01/ginka-rw5/tree/300318d7d1077f634babe7cb2420ea16bb2db7ca) · [第三方许可](docs/ginka-third-party-notices.zh_CN.md)
