# 许可证复核：已确认事项与剩余边界

日期：2026-12-14。复核针对前两轮清单的具体不确定项，不是全仓库合规认证。

## Source SDK：存在明确再分发授权，不能概括成禁止公开

本地 SDK LICENSE 与 [Valve 官方原文](https://github.com/ValveSoftware/source-sdk-2013/blob/master/LICENSE)
一致表达两项授权：

1. 免费使用、复制和修改 SDK，以开发运行于 Valve Source 1 的修改游戏；相关游戏分发还需满足其列明条件。
2. 另允许 SDK、其重要部分及修改版本以源码或目标码免费再分发，要求携带 LICENSE、thirdpartylegalnotices.txt、版权与免责条款。

因此，不能由第一项直接推导“凡独立引擎仓库就不许放 SDK 源码”。但第二项也没有
明确解答所有独立引擎用途、专有游戏运行库、第三方内容及组合发布情形。
当前证据支持按条件再分发 SDK 及其修改；不支持宣称获得无限制通用引擎授权。

Valve 的 [Source 游戏/Mod 发布说明](https://partner.steamgames.com/doc/sdk/uploading/distributing_source_engine)
针对其页面限定的游戏和 Mod 情形，不能当作独立重实现引擎的完整授权函。
如果需消除独立使用范围的解释风险，需要权利人确认或针对具体代码使用方式的专业判断；
本报告没有代表用户联系任何人，也没有把“未确认”写成“明确禁止”。

## Bridge：真实第三方实现依赖已确认

- `Bridge/Bridge/SourceVirtualModel.cpp:17` 直接编译包含 Valve 的 `src/public/studio_virtualmodel.cpp`，不是只有 ABI 名称或接口声明。
- `SourceConsoleExports.cpp` 直接包含 Valve 的 Color.h；多个 provider 使用 SDK studio/tier0/tier1/Steam 类型及模板头。
- `SourceSceneCodec.cpp:19` 包含 LzmaDec.c。该解码器原始头为 Igor Pavlov 的 Public domain，不能把它单独误判为 Valve 专有实现。
- `SourcePakReader.cpp:16` 使用 stb_image，原始双许可为 MIT OR Unlicense。
- Bridge.vcxproj 存在 SDK tier1.lib 的 Library 项，但这一个项目项不足以证明所有配置均实际链接；本轮没有进行新的链接/构建验证。

结论：Bridge 自有代码可以采用根政策，但不能声称整个桥接层没有第三方实现，
也不能用根政策重新授权 SDK 实现。接口兼容与是否复制实现是两回事，已分别记录。

## 字体：五个精确匹配，上游“免费”并非都无条件

核对脚本 `verify_font_sources.py` 取得 bgfx 素材说明所指向的原发布包，仅在内存读 ZIP，
比对本地字体与原包字体 SHA-256。五个目标文件全部精确匹配。
`font-source-evidence.json` 保留压缩包哈希、匹配字体哈希及 README 文本。

- Cheap Fire：不是没有条款。原文要求随附 chp-fire.txt，在线/Web 集合需先联系作者，修改和 CD 集合另需许可。已补回说明，但没有因此认定在线仓库再分发获准。
- Visitor：原文允许免费站点分发，要求随附完整说明；不得未经许可修改或营利分发。已补回 visitor.txt。
- Mia's Scribblings：原文称 free for all，并表达商业使用的署名/副本愿望。已补回说明；不能因为内嵌 All Rights Reserved 就直接判断禁止使用。
- Bleeding Cowboys：作者页面个人免费使用，商业用途联系作者；不能把个人用途直接等同于组织非商业公开分发。
- Ruritania：作者页免费标签，原包无额外文本，完整再分发/修改条件仍未明确。

这些文件在 bgfx 示例目录，当前 bgfx 构建脚本关闭示例；本轮在 Engine、MaterialSystem、
Bridge、BPC 源码中按五个文件名查找未命中。它们仍是 Git 已跟踪文件，所以即使不进入
运行时，公开源码仓库仍可能分发它们。没有删除素材或修改上游源码。

bgfx 的 docs/license.rst 也明确给出了其他模型、纹理和文本的来源，含 GFDL 和 CC0 素材。
此前仅提到版权头不足，现在已把素材来源说明挂入清单；未将这些素材归为 BSD。

## Qt：动态链接可以有非 GPL 应用，但随包义务仍存在

[Qt 5.15.2 LGPLv3 原文](https://github.com/qt/qtbase/blob/v5.15.2/LICENSE.LGPL3)
第 4 节允许在满足该节条件下采用应用自己的条款，要求不得限制库部分的修改及为此调试
而进行的逆向工程，并有告知、随附许可及链接方式等要求。
因此，不能声称“自研代码限制商业用途就必然与动态 Qt 冲突”，也不能声称“动态链接就无需管许可”。

当前 BPC 的 Core/Gui/Widgets/Xml 使用共享库。Windows 打包脚本复制 Qt DLL/插件，
但缺少 GNU GPL/LGPL 文本、准确对应所发库的源码交付安排及完整的内嵌组件声明。
Qt 5.15.2 上游归属记录已确认 FreeType、HarfBuzz、PCRE2/SLJIT、libpng、
double-conversion、LibJPEG-turbo、zlib 的独立许可；Qt 自身还包含其他小段第三方代码，
不能把该主要依赖表当作发布包完整归属清单。

Qt 源码发布、Qt 库二进制发布和应用链接分别核对。当前只是登记和确认缺口，
没有生成声称合规的二进制发布包，也没有伪造书面源码要约。

## 修正清单错误

前版把 SPIRV-Headers 与 SPIRV-Cross/Tools 合并标为 Apache-2.0，不准确，现已拆分。
本地 SPIRV-Headers LICENSE 的主条款是 Khronos MIT 类许可，并逐文件列有例外及
Creative Commons 内容。已按实际文本修正索引生成器，避免重生成后恢复错误。
另补录源码随附的 NanoVG（zlib）与 Blendish（MIT）。

## 对当前公开计划的实际影响

1. MIT/BSD/zlib 等已确认组件，应完整保留它们各自的版权、许可及免责声明，不能只写一个名称。
2. SDK 保留 Valve 的完整条款和第三方声明；先明确公开的源码与二进制范围，不把根政策当作额外授权。
3. Cheap Fire、Bleeding Cowboys、Ruritania 及其他未完成素材核对项不作为已获准内容；可选方案是取得授权依据，或在核对依赖后从具体发布物排除，不能只靠补一句免责话术。
4. BPC 若只公开自有源码，与直接提供内含 Qt DLL/Framework 的包是不同交付；后者必须补足准确对应库的材料与履约安排。

全部改动为许可声明、来源证据及核对脚本；没有改运行时、移除 SDK 或发布仓库。
