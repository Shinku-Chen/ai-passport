<p align="right"><strong>简体中文</strong> · <a href="README.md">English</a></p>

# 来源与再分发边界

官方浏览器发布页：<https://gal.bigfatfish.cc/>。公开站点于 2026-11-27 以 HTTP 200
冻结。标题图与元数据使用 **你的账号已被暂停** / **Your account has been suspended**。
页面描述为 AI 娘全年龄同人视觉小说，并声明登场 AI 娘均为拟人化角色、与现实公司无关。

## 本目录记录

- `site-manifest.json`：公开站点 bundle 的 5 个文件、字节数与 SHA-256。原始 bundle
  仅保留在交付目录供审计，不提交到源码分支。
- 完整 66 文件来源清单（24,417,710 B）在交付目录
  `yahbs-port-20261126/source/source-manifest.json`。
- 冻结资源包：3,572,832 B，SHA-256
  `205cb7cb7f5f3a2e84462268943bf3613afaf21bc2aeaf816be18e5b5015d925`。

## 封面使用的官方素材

| URL | 尺寸 | 字节 | 说明 |
| --- | --- | ---: | --- |
| <https://gal.bigfatfish.cc/og.jpg> | 1200x630 | 176,999 | 官方社交卡；含标题与女主角 |
| <https://gal.bigfatfish.cc/game/background/title.webp> | 2560x1440 | 320,532 | 官方标题图；SHA-256 `84dcf64d410fec8b4edeed0ca293297ce4ed605fd213fc3993b59252d90a722a` |
| <https://gal.bigfatfish.cc/game/background/logo.webp> | 2560x1440 | 18,856 | 官方标语卡，不是竖版封面 |

未找到官方竖版 3:4 封面。社区封面候选把官方标题图放在 1200x1600 画布上留边；
不伪造截图，不加入新角色。

## 权利状态

站点没有给出作者真名、联系方式、再分发许可证或源码仓库。冻结站点、脚本、交付树和
本仓库均未找到作者授权记录。其他作品已有的批准不自动覆盖本作。故事、图像与音频
权利归各自权利方。固件内嵌生成资源包，因此公开再分发固件也会再分发这些原始素材；
发布前需与权利方确认。
