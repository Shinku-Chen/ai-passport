<p align="right"><strong>简体中文</strong> · <a href="README.en_US.md">English</a></p>

# 魔法使之夜 · AI Passport 移植版

面向 FoloToy AI Passport（ESP32-C3、8 MB Flash、无 PSRAM）的中文阅读器，320×240 横屏、三键操作。
上游数据来自 [xuanyide01/mahoyo-rw5](https://github.com/xuanyide01/mahoyo-rw5)，固定提交 `921ce071c533934854aa017b886bb1e77f7f59a8`；原作 © TYPE-MOON。
本分支 `release/mahoyo-20261201` 基于 `b9909c13605413142fb35f28aabcc494a666fa00`。

## 当前构型

- 完整正文 23,093 句、244 节点、100 选项、29 章节、401 CG 条目，保留历史、自动、快进、30 槽存读档和设置。
- 1,619 张背景/CG 采用 224×126 JPEG：通常背景 q22、CG q30，逐图保留误差更小的档位；两张标题图采用同一画质规则。立绘/表情使用 16 色、独立逐像素 4 位透明度，并针对实际可见区域选择配色。
- 已识别的 80 组缺头/严重裁切源图改用复核后的同角色立绘；仅 3 张黄色上衣图按用户批准使用异服装。人物与脸部贴图整体避开顶栏，较短的替代图贴住舞台下沿；姿势/表情可能不同，少数原图仍轻微截发。
- 仅移除 OP 动画及其鉴赏播放入口。标题曲和 OP 曲均保留，音乐鉴赏可分别播放/停止；音频仍为 24 kbps 单声道 Opus、48 kHz 输出。
- 阅读图 320×180，正文面板 60 px；16 px 字号三行、20 px 字号两行；章节/状态位于 19 px 半透明顶部条。
- 当前上游没有逐句说话人字段，因此不显示推测的姓名。Tea Time 只有上游的 13 张标题卡；上游不含角色语音/音效。

本次发布沿用 run-39 已验收的应用字节（该应用同时也是完整镜像的一部分）：用户已确认 001 长按连续跨过 030、松手即停，037/401 正常开图，401→400→401 与 001/401 边界停住，返回列表保留当前选中，CG 操作期间 BGM 连续。全部 401 张逐一浏览、休眠/深睡音频与串口逐键结果尚未验证。实现与资源账见[移植说明](docs/development/engineering/mahoyo-port.zh_CN.md)。

## 三键操作

| 页面 | 短按 | 长按 |
| --- | --- | --- |
| 标题/列表 | 上下移动，OK 执行 | OK 返回上一层 |
| 正文 | OK/上/下补全当前页并翻页，页末进入下一句 | 上快进、松手停；下切换自动；OK 打开菜单 |
| 选项 | 上下选择，OK 确认 | OK 打开菜单 |
| 存读档 | 选择槽位并确认；覆盖需二次确认 | OK 返回 |
| CG 查看 | OK 返回列表 | OK 返回 |

回标题请从阅读菜单选择“返回封面”。快进逐句判定条件，遇选项、结局或故障停止。

## 构建与校验

ESP-IDF 5.5.3；内容包从上述固定提交的上游 checkout 生成：

```bash
python3 -m pip install -r tools/requirements-mahoyo-pack.txt
python3 tools/mahoyo_pack.py --source /path/to/mahoyo-rw5 --out build-pack \
  --source-commit 921ce071c533934854aa017b886bb1e77f7f59a8
./tools/validate.sh --static
./tools/validate.sh --firmware
```

画质档由 `tools/mahoyo_quality_profile.json` 固定，Zopfli 仅用于离线打包；板端仍用现有 zlib/JPEG 解码。AUDT2 无损还原每个原始 Opus 包，不改码率、采样数、速度或音调。分区为 NVS/PHY、factory `0x10000`/`0x17a000`、assets `0x18a000`/`0x676000`。
交付完整 8 MiB 合并镜像和匹配 ELF/MAP；只编译成功不代表真机通过。刷写与发布单独授权。
