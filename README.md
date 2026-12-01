# 9-nine- 新章 — AI Passport 阅读器

这是 FoloToy AI Passport《9-nine- 新章》移植的发布源码，对应标签
`v1.0.0-nine-newepisode`、分支 `release/nine-newepisode-20261201`。
它用于构建 GitHub Release 中的 `FoloToy-AI-Passport-full.bin`，不是雪色篇/
Episode 4 的发布源码，也不包含雪色篇素材或诊断构建。

## 上游

- 上游移植：https://github.com/xuanyide01/9-nine-rw5
- 固定提交：`236d37ebd60a217b57f1d85b5bcfdf59e77357c7`
- 工程：`nine-newepisode-rw5`（标准版，非 lite）
- 固定上游提交没有显式 LICENSE 文件；见“权利”。

## 构建

- ESP-IDF 5.5.3，ESP32-C3，8 MB Flash，无 PSRAM。
- 仅使用 `assets/nine/newepisode` 下的新章素材。
- 应用描述符在 `CMakeLists.txt` 中固定为
  `v1.0.0-nine-newepisode`，因此从没有 `.git` 的源码归档构建也能得到
  正确的发布版本。
- 在仓库根目录构建：

  ```sh
  idf.py set-target esp32c3
  idf.py build
  ```

- 使用仓库门禁构建并校验完整镜像：

  ```sh
  ./tools/validate.sh --firmware
  ```

  本源码快照为 app-only，不包含宿主测试树；发布门禁使用 `--firmware`。
- Windows 下 ESP-IDF 5.5.3 的 `export.sh` 不支持 MSys/Mingw。请在
  PowerShell 的 IDF 5.5.3 环境中运行，或在 `PATH` 中放置一个先清除
  `MSYSTEM`/`MINGW_PREFIX` 再调用 `idf.py` 的 wrapper。本仓库不附带
  带本机路径的 wrapper。
- `managed_components/` 由 `dependencies.lock` 恢复，不提交到仓库。

## 固件与数据

- `FoloToy-AI-Passport-full.bin` 是完整合并镜像，从 `0x0` 写入。
- 完整镜像的 NVS 与 PHY 区域为 `0xFF`；首次整片刷写可能覆盖设置和存档。
- 仅更新 `0x10000` 的应用分区会保留现有 bootloader、分区表和 NVS，
  但仅适用于兼容的板子。
- `FoloToy-AI-Passport.bin` 是应用分区镜像，不是完整固件。

## 验证范围

发布沿用项目已有的构建与宿主证据；详见发布资产中的
`RELEASE-NOTES.md`。真机验收基于此前的冻结候选。除非发布说明另有
记录，发布构建只改变版本描述符和构建元数据。全部分支、长期稳定性和
掉电恢复尚未全面验证。

## 权利

固定上游提交没有显式 LICENSE 文件。程序、剧本、图像、音乐/视频和字体的
权利归各自原作者/上游作者。本次发布已获得项目所有者针对该发布的明确
授权；不要推定其他用途的权利。AI Passport 框架代码为 MIT。第三方声明
见 `licenses/`。不要把本地设备日志、NVS 数据或私有路径作为源码发布。
