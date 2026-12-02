[English](README.en_US.md)

# Re:LieF ～献给亲爱的你～ · AI Passport

面向 AI Passport 的非商业离线视觉小说阅读器，基于 xuanyide01 的 REDMI Watch 5 移植工程，固定上游提交 503c43c7e3a16dc60640fd6c9a097c6ff3965600。

## 本版内容

- 完整 115 个剧情节点、24,880 帧（24,879 文本帧 + 1 个 OP 标记）、8 个选择节点、四条角色路线与四个结局，以及五段番外。
- 101 条章节记录（91 章剧情 + 10 条回想），全年龄 149 组 CG、R18 165 组 CG。
- 单一 16 px 中文字体与 r14 图像档。本版按产品决定移除 OP 视频与全部音乐。
- 存档、读档、历史、章节试读、CG 鉴赏与设置。

## 全年龄与已知限制

- 默认全年龄；只有在设置中显式切换后才会进入 R18 完整模式。
- 正常剧情播放时，全年龄会跳过成人场景，仍到达相同结局；R18 CG 与 H 回想菜单项在非 R18 模式隐藏。
- 已知限制：全年龄的章节试读列表仍会列出 5 个主剧情成人章节，并可直接打开。本版不声称完全屏蔽成人内容；如需全年龄体验，请不要打开这些章节条目。

## 操作

- 标题页用上、下移动，短按 OK 确认。
- 正文短按上、下或 OK 推进；长按上快进，松手停止；长按下切换自动阅读；长按 OK 打开游戏内菜单。
- 遇到选项用上、下移动，短按 OK 确认。
- 游戏内菜单提供保存、读取、历史、设置与返回标题。
- 鉴赏页用上、下移动；短按 OK 打开 CG、章节或回想；长按 OK 返回。

## 构建

需要 ESP-IDF 5.5.3 与 8 MiB 的 AI Passport 目标。内容包不在本仓库中。

将 RELIEF_CONTENT_DIR 指向包含已授权内容包的目录：

- relief_script.bin：SHA-256 69844b5fe479a2223920d901e89b327d0d456733198979fd6b69fce779f6b142
- relief_images.bin：SHA-256 ea10b4883a38f17639b0ecdacef5da32dbe60779b14a8a8934bfded0087e97c3

然后构建并合并镜像：

    export RELIEF_CONTENT_DIR=/path/to/authorized/relief-pack
    ./tools/validate.sh --firmware

CMake 在编译前校验两个哈希。Windows 上可在已激活的 ESP-IDF PowerShell 中执行等价的 idf.py build、idf.py merge-bin 与 python tools/verify_firmware.py；ESP-IDF 5.5.3 不支持在 Git Bash 下运行其 bash 包装脚本。

## 验证

- r14 应用曾在一台 AI Passport 上以仅应用方式写入 0x10000 并验证。应用 SHA-256：2ea15fc4615a306c0cf1c1beb92600d5a6dd414b4d2f1907924f9a044a6af417。
- 设备验证覆盖标题、中文正文、翻页、首个选项、存读档与 CG 鉴赏导航；四条完整路线与全部结局由生产包与生产 VM 在主机上跑通，未在设备上逐条通关。
- 发布用合并镜像为 8,106,016 字节，SHA-256 1d6294e4f473708085611e9c6ee356412ccf0b64fbf906f584e39e32304e4f9a。其应用段就是已验证的 r14 应用；仅应用真机测试没有写入引导与分区表。
- 从 0x0 刷入合并镜像会用 0xFF 覆盖 NVS 与 PHY 区域，可能清除现有存档与设置；仅应用方式写入 0x10000 会保留它们。
- 应用内版本字符串仍为 0.1.0-relief-r9-full-t5g，是 r14 构建遗留的显示标签。

## 源码与权利

本仓库中的阅读器源码适用 AI Passport 的 MIT 许可。Re:LieF 的剧本、图像、角色与音乐权利归 RASK / HIKARI FIELD。上游转换仓库没有许可文件。

RASK / HIKARI FIELD 的官方二次创作声明禁止散布或使用从游戏文件中提取的图像与影像，禁止引用、誊抄或在创作中使用剧本；允许非商业使用游戏截图与官方网站图像，并鼓励非盈利二次创作。因此，内容包与完整固件在未取得权利人明确许可前不得再分发。本分支不包含内容包。

完整来源、封面出处与许可见 docs/relief-third-party-notices.zh_CN.md。
