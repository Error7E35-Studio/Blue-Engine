# 第五轮审核：现有发布物和本地运行库

日期为 2026-12-14。依据为当前磁盘文件、Git 跟踪状态、打包脚本及上游条款。路径、文件大小、SHA-256 和 Qt 输入比对记录见 [package-evidence.json](package-evidence.json)。这里的文件数量按路径计，同一文件的多个副本分别计数。

## Windows BPC 二进制包

检查了 `tools/bpc/dist/` 中现有的 `bpc-qt-amd64`、`bpc-qt-amd64-native` 和 `bpc-qt-x86`。每包都有 `Qt5Core.dll`、`Qt5Gui.dll`、`Qt5Widgets.dll`、`Qt5Xml.dll` 和 `platforms/qwindows.dll`。15 个文件与各自架构的本地 Qt 5.15.2 下载输入逐字节匹配。该比较确定了本机输入，未取得官方包签名或单独验证下载渠道。

三个目录的 `PACKAGE.txt` 都给了 Qt 许可首页，但均未随包提供 GPLv3/LGPLv3 全文、对应 Qt 构建的源码取得安排及完整的 Qt 内含组件声明。采用 LGPLv3 路线时，分别落实显著告知、随附许可、库的修改及调试权利、可替换的链接机制和所发 Qt 二进制的对应源码交付。现有目录仍缺实际交付材料。参见 [Qt 5.15.2 LGPLv3 第 4 节](https://github.com/qt/qtbase/blob/v5.15.2/LICENSE.LGPL3) 与 [Qt 官方说明](https://www.qt.io/development/open-source-lgpl-obligations)。

本轮只检查了现有 Windows 实包。macOS 打包脚本调用 `macdeployqt`，Linux 打包脚本说明依赖系统 Qt，但工作区未发现本轮可检查的 Linux 或 macOS 二进制归档。

## BPC Mac 源码验收 ZIP

`BPC-Mac-validation.zip` 的 ZIP 完整性检查通过。114 个条目中有 48 个位于 SDK 路径下，均为项目描述或 MSBuild 元数据。归档实际缺少 Blue Engine 的 `LICENSE.txt`，也缺 SDK 的 `LICENSE` 和 `thirdpartylegalnotices.txt`。此条记录与生成脚本的选择逻辑一致。正式公开这一类验收包时，应随源码及其所带 SDK 元数据交付相应许可和声明。SDK 元数据是否单独构成许可证所称实质性部分需要另行判断。

## SDK 本地运行库

| 本地目录 | 匹配库文件 | Git 已跟踪 |
| --- | ---: | ---: |
| `source-sdk-2013-master/src/lib/` | 51 | 0 |
| `source-sdk-2013-master/game/bin/` | 161 | 0 |
| `Blue Engine Core/lib/public/` | 26 | 0 |

本表匹配 `.lib`、`.a`、`.so`、`.dll`、`.dylib`，不统计 `.exe`、调试符号、资源及其他后缀。这些计数仅用于判断直接复制工作区目录时会包含哪些本地库。当前 Git 分支的素材及许可问题继续见 [第四轮](ROUND4.md)。

重点需要逐项核对的实际文件如下。

| 文件或家族 | 已确认的证据及发布判断 |
| --- | --- |
| `steam_api64.lib`、`steam_api.dll`、`steam_api64.dll`、`libsteam_api.so` | Valve 的 Steamworks 文档说明按 SDK 的 `redistributable_bin` 配置并随应用交付相应 Steam API 库。这里尚未配对本地文件的具体发行包或授权，应用的此类交付也与公开原始 SDK 运行库合集不同。[Steamworks API 文档](https://partner.steamgames.com/doc/sdk/api) |
| `steamclient64.dll`、`tier0*.dll`、`vstdlib*.dll`、`engine.dll` | 同目录可见这些文件，Steam API 库的交付说明没有给这些文件提供独立来源证明。须查 Valve 实际发行来源及其适用用途。[Valve Source 游戏和 Mod 分发说明](https://partner.steamgames.com/doc/sdk/uploading/distributing_source_engine) |
| `libavcodec-58.dll`、`libavformat-58.dll`、`libavresample-4.dll`、`libavutil-56.dll` | 本地文件均可读到 LGPL 2.1 或更新版的标识。这是对本地构建的字符串证据，具体组成、构建配置、修改与对应源码尚未配对。其他 `libav*`/`libswscale` 文件仍须逐项核对。[FFmpeg 官方许可说明](https://ffmpeg.org/legal.html) |
| `binkw32.dll`、`Mss32.dll`、`libfbxsdk.dll` | 本地版本字段显示 Bink 1.99r、Miles 9.3a、FBX 2020 系列。SDK 的第三方声明有 Autodesk FBX 条目，但条目本身无法将此具体版本和发行方式与许可绑定。Bink 和 Miles 的单独分发依据同样待确认。 |
| `discord_game_sdk.dll`、`hammerplusplus_dll.dll`、`hlmvplusplus.dll` | 在工具目录发现多个副本，版本字段和文件名只用于定位。需配对原始发布包及条款，不能作为 Valve SDK 或 Blue 自有库一并发布。 |
| `xinput1_3.dll` | Microsoft 提供旧版 DirectX 的再分发渠道。当前目录中单独的 DLL 尚未配对官方再分发介质及条件。[Microsoft 部署说明](https://learn.microsoft.com/en-us/windows/desktop/DxTechArts/directx-setup-for-game-developers) |
| `SDL2.dll` 等可识别组件 | 读取到至少两代 SDL 版本字段。单个上游许可声明不能用于推断这个目录里所有版本及其他库的授权。每个实际入包文件先配对来源。 |

这批问题针对运行库交付。由于 `game/bin` 中上述 161 个库都在当前 Git 索引之外，普通 Git 源码发布与将工作区直接打成 ZIP 的风险范围不同。原有 Qt/SDK 包和 Git 状态仅作取证，本轮没有修改打包行为或删除文件。
