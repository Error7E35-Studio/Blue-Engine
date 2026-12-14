# Blue Engine 公开前许可证审计（首轮）

> 本报告为历史快照。后续许可证、字体和桥接引用的具体复核及更正见 [FOLLOWUP.md](FOLLOWUP.md)。

> 后续变更（2026-12-14）：维护者确认根 GPLv3 为占位文本，已将其替换为
> Blue Engine Licensing Policy，并新增根 LICENSING.md。下文保留的是替换前的
> 审计快照；第 1 项的“当前 GPLv3”描述已不适用于修改后的文件。第三方许可、
> 字体权利和打包缺口仍需处理；新的非商业许可与第三方组件的组合尚需重新核对。

审计日期：2026-12-14。对象为当前整个工作区，区分 Git 已跟踪文件、未跟踪依赖和本地发布包。本报告没有修改任何许可证，没有重新授权第三方代码，也没有发布仓库。

## 结论

当前不能把整个仓库概括为“全部 GPLv3”。根目录是 GPLv3 文本，Source SDK、第三方库、字体和素材分别具有独立许可。保留在同一个仓库并不自动构成冲突；复制、修改、链接及发布组合程序时，必须按实际权利和依赖关系判断。

本轮发现两项公开源码前需要处理的事项，以及两项打包脚本缺口。许可证文件存在不等于全部发布义务已经完成，本报告也不把缺少授权证据直接认定为侵权。

## 1. 高：根许可缺少清晰适用范围，Source SDK 不能统一改为 GPLv3

证据：

- `LICENSE.txt:1` 是 GNU GPL version 3 全文。
- `source-sdk-2013-master/LICENSE:9-14` 要求 SDK 的使用/分发遵守 Valve 条款，分发必须免费并携带该 LICENSE、thirdpartylegalnotices.txt 和版权声明。
- `source-sdk-2013-master/src/public/tier1/utlvector.h:1` 与 `src/game/client/c_baseentity.cpp:1` 保留 Valve 版权头。
- 当前根 README 没有说明自研代码、SDK 修改和第三方材料分别适用什么许可。

影响：根 GPL 文件不能替代 Valve 的授权，更不能授予 Valve 没有授予的独立引擎用途。Valve 许可描述的是开发运行于 Valve Source 1 引擎的修改游戏；Blue 独立引擎直接使用 SDK 实现、修改 SDK 游戏代码或分发组合程序是否获准，需要逐项核对，不能仅凭“免费”判断。

GPLv3 第 5、10、12 节与 SDK 的免费分发等限制也需要针对具体组合核对。不能用同仓库或 DLL 隔离来直接证明兼容，也不能仅因同仓库就断言违规。本轮未证明所有运行时模块构成同一派生作品，故没有作这种结论。

处理建议：新增根 `LICENSING.md`，明确自研代码的授权范围、SDK 及其修改保留的条款、第三方例外；核对自研代码的权利人/贡献授权。若需要独立于 Valve Source 1 的使用权，应确认额外授权，或替换相应受限实现。不要擅自把 SDK 文件头批量改成 GPL。

## 2. 高：已跟踪字体与素材不能继承代码库许可，需要补齐授权证据

`inventory.json` 记录了 31 个 Git 已跟踪字体的 SFNT name 表。发现：

- `Blue Engine Core/bgfx/bgfx-master/examples/runtime/font/bleeding_cowboys.ttf`：版权元数据含 All Rights Reserved，没有 name ID 13/14 的许可声明。
- 同目录 `mias_scribblings.ttf`：同样没有 name ID 13/14 的许可声明。
- `chp-fire.ttf`、`ruritania.ttf`、`visitor1.ttf` 的授权也不能从已提取的版权信息确认。
- `entypo.ttf` 写着 Creative Commons CC BY-SA 2012；该字符串不足以确定完整许可版本和署名要求。
- NotoEmoji/Signika 标示 OFL；Droid/Roboto/Special Elite 标示 Apache 2.0；Kenney 标示 CC0。它们不能统一改标为 bgfx 的 BSD 或仓库 GPL。
- SDK 下还有 Valve 字体、OFL 字体及 LGPL 字体 `marlett.ttf`；应结合 SDK 声明和字体本身的条款处理。

示例字体目录没有相邻许可证文本。字体内嵌的完整许可可能满足部分许可证的随附要求，故没有把“没有独立 LICENSE 文件”一律判为违规。上述未确认字体需要核对原始发行包/作者授权。bgfx 的代码许可证不能证明这些素材的授权。

处理建议：建立字体和素材清单，记录作者、来源、版本、适用许可、所需署名。无法取得分发授权的非必要示例素材，应在确认构建依赖后从公开内容中排除或替换。本轮没有删除任何文件。模型、纹理、音效及 SDK 游戏资源尚未逐个完成权利核验。

## 3. 中：BPC 二进制包没有完整的许可随附流程

证据：

- `tools/bpc/scripts/package.ps1` 复制 Qt5Core/Gui/Widgets/Xml、qwindows.dll，仅在 PACKAGE.txt 写了通用许可网址，没有复制 GPL/LGPL 文本、Qt 版权和第三方声明，也没有对应所用 Qt 构建的源码获取安排。
- 当前 `tools/bpc/dist/bpc-qt-amd64` 的目录清单印证了上述缺口。
- `tools/bpc/CMakeLists.txt:73-82` 安装程序、桌面入口和文档，没有许可证安装规则。
- `tools/bpc/scripts/package-unix.sh` 在 macOS 运行 macdeployqt，未增加许可证和对应源码交付步骤；Linux 当前依赖系统 Qt，不应误称为已内置 Qt 的包。

按当前开源 Qt 动态库路线，发布前应确定使用 GPL 或 LGPL 的合规路径，并随包提供相应许可证、版权及所用组件声明，安排准确对应版本/修改的源码交付或适用的获取方式；LGPL 路线还需允许替换库等权利。仅动态链接或仅放 Qt 官网首页链接不代表全部义务完成。若发布自己的 GPL 程序二进制，也需安排对应源码。

此问题针对对外分发包；不表示本地构建或仅公开不含 Qt 二进制的源码就发生了相同缺失。打包脚本是此前新增内容，缺口需要在发布前补上。

## 4. 中：BPC 源码验收包漏带根许可和 SDK 声明

`tools/bpc/scripts/make-validation-bundle.py` 白名单导出 BPC 源码、SDK vcxproj/filters 和部分工程属性文件，但没有选择根 `LICENSE.txt`、SDK `LICENSE` 和 `thirdpartylegalnotices.txt`。

这使导出的源码包失去明确的自研代码许可，并且携带 SDK 工程元数据时没有传播其许可上下文。是否达到 SDK 许可的“substantial portions”需要结合实际文件判断；不应依赖这个不确定性。建议导出时显式包含上述文本和适用范围说明，检查 ZIP 内容作为发布验证的一部分。

## 已核对的主要许可边界

| 路径/组件 | 当前本地证据 | 发布时注意 |
| --- | --- | --- |
| 根 LICENSE.txt | GPLv3 文本 | 需要明确自研代码适用范围和版本选择；不能覆盖第三方 |
| source-sdk-2013-master | Source 1 SDK License + thirdpartylegalnotices.txt | 保留 Valve 条款，核对用途和组合发布权限 |
| bgfx/bgfx-master、bx-master | BSD 2-Clause | 源码保留声明；二进制随附声明 |
| bgfx/bimg-master | h2non/bimg 的 MIT，README 为 Go/libvips 项目 | 这是同名 Go 项目，不是 bkaradzic/bimg，不能按目录名推断依赖 |
| bgfx/source-build/upstream/bimg | bkaradzic/bimg 的单独源码副本 | 与上行分别登记，保留自身及内部第三方许可 |
| VPhysics-Jolt-0.20 | Joshua Ashton/Josh Dowell 的 MIT | 保留版权和许可 |
| joltphysics/src、复制的 Jolt 源码 | Jorrit Rouwe 的 MIT/SPDX 标记 | 子模块和源码副本分别保留许可，Assets 另查 |
| EnTT | MIT | 保留声明 |
| GLFW | zlib | 保留声明，修改版本标记 |
| stb | MIT 或公有领域双许可 | 记录选用路径，测试素材另查 |
| protobuf 2.6.1、gtest | BSD 类独立文本 | 同时保留嵌套依赖声明 |
| libspng | BSD 2-Clause | 测试图片独立许可 |
| OpenAL Soft 1.25.2 | 文件头为 Library GPL 2 或以后版本，COPYING 为 v2 | DLL 发布时处理许可证、源码和用户相关权利；fmt/GSL/PFFFT 另列 |
| Qt 5.15.2 | BPC 动态链接，打包复制 Qt DLL | 确认各模块/插件和内含第三方代码的具体许可 |

没有把整个 bgfx/第三方目录标成单一 BSD：其内部包括 MIT、BSD、Apache 等不同条款。也没有把所有字体统一标成 OFL。

## 范围、证据与未完成项

- `inventory.py` 可重跑，生成 `inventory.json`，记录候选声明文件路径、SHA-256、Git 跟踪状态及文本开头；不是自动法律判定工具。
- 本次扫描得到 95 个声明候选文件、31 个已跟踪字体。被排除的目录名称见脚本 SKIP；构建缓存、下载目录、发布包和暂存交付不纳入常规声明遍历，BPC 发布包另作了检查。source-build 下未命中排除规则的工具/源码也被登记，因此候选数量不等于实际链接组件数量。
- 当前 `git ls-files` 中 `.lib/.dll/.a/.so/.dylib/.exe` 后缀数量为 0；这不能证明本地 SDK 公共库具有独立分发权，也不能证明 Git 历史里从未出现二进制。
- 没有逐文件完成所有代码来源/相似性溯源，没有核验所有 Git 历史、贡献者授权、全部预编译库的来源及完整发布物料。没有把本轮报告当作全仓库合规通过证明。
- 下一步应先处理第 1、2 项，再给第 3、4 项加入发布检查；不要先批量更改许可证或公开整个本地文件夹。

## 核对的上游材料

- [Valve 官方 Source SDK LICENSE](https://github.com/ValveSoftware/source-sdk-2013/blob/master/LICENSE)
- [Valve 官方仓库的非商业许可说明](https://github.com/ValveSoftware/source-sdk-2013)
- [Qt 官方 GPL/LGPL 义务说明](https://www.qt.io/development/open-source-lgpl-obligations)
- [SIL OFL 1.1 正式文本](https://openfontlicense.org/open-font-license-official-text/)
- GPLv3 以仓库根 LICENSE.txt 为本地依据；网络对照为 [GCC 官方镜像 COPYING3](https://github.com/gcc-mirror/gcc/blob/master/COPYING3)。
