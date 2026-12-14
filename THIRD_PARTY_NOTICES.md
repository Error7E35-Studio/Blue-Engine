# Blue Engine 第三方组件及许可证声明

本清单涵盖引擎、Source SDK、Bridge、BPC 以及仓库随附的嵌套依赖。
原始版权、许可及免责声明继续有效；根 Blue Engine Licensing Policy 不替代第三方许可。
列入清单不表示所有可选组件都启用，也不表示许可证兼容性及分发权限均已确认。

每份本地独立声明的路径及 Git 状态见 [原始声明索引](THIRD_PARTY_LICENSE_INDEX.md)。
索引包括未跟踪的本地依赖；公开 Git 仓库、源码压缩包和二进制包需要分别检查实际内容。
下列许可名称是识别摘要，确切措辞、版权人、例外与版本选择以各原文/版权头为准。

## Source SDK、Bridge 和 SDK 公共库

| 组件或内容 | 许可证 / 权利边界 | 本地证据 |
| --- | --- | --- |
| Valve Source SDK 2013 及 Valve 代码修改 | 未另行单独授权的部分保留 Source 1 SDK License（Valve 自定义、附免费分发及用途条件）；文件单独授权和原有第三方许可分别保留 | [LICENSE](source-sdk-2013-master/LICENSE)、[第三方声明](source-sdk-2013-master/thirdpartylegalnotices.txt) |
| `Bridge/Bridge/`（Source SDK 衍生桥接层） | 按项目设计归类为 Source SDK 衍生层。发布时对受 Valve 条款约束的部分遵守 Source 1 SDK License 的免费分发和声明随附条件。自有贡献及内含第三方组件分别保留各自许可 | [SDK LICENSE](source-sdk-2013-master/LICENSE)、[第三方声明](source-sdk-2013-master/thirdpartylegalnotices.txt)、[边界](LICENSING.md) |
| `Bridge/OfflinePlatform/` 的自有实现 | 仅有权授权的自有代码适用 Blue Engine Licensing Policy，文件中的第三方内容适用各自原始条款 | [根许可](LICENSE.txt)、[边界](LICENSING.md) |
| Bridge 使用的 Valve SDK 头文件与实现 | Source 1 SDK License；不能仅凭桥接、自行编译或 DLL 分离扩大授权 | [SourceConsoleExports.cpp](Bridge/Bridge/SourceConsoleExports.cpp)、[SourceVirtualModel.cpp](Bridge/Bridge/SourceVirtualModel.cpp)、[被包含的 Valve 实现](source-sdk-2013-master/src/public/studio_virtualmodel.cpp) |
| Bridge 内含 LZMA 解码器 | Igor Pavlov 声明 Public domain；此项只针对该解码器，不推及整个 SDK | [SourceSceneCodec.cpp](Bridge/Bridge/SourceSceneCodec.cpp)、[LzmaDec.c 文件头](source-sdk-2013-master/src/utils/lzma/C/LzmaDec.c) |
| Bridge 使用的 stb_image | MIT OR Unlicense，保留上游双许可文本 | [SourcePakReader.cpp](Bridge/Bridge/SourcePakReader.cpp)、[stb 许可](Blue%20Engine%20Core/thirdparty/stb/stb-master/LICENSE) |
| SDK protobuf 2.6.1 | BSD-3-Clause；附属 Google Test 另有 BSD 许可 | [protobuf](source-sdk-2013-master/src/thirdparty/protobuf-2.6.1/LICENSE)、[gtest](source-sdk-2013-master/src/thirdparty/protobuf-2.6.1/gtest/LICENSE) |
| SDK libspng | BSD-2-Clause；测试图片 PngSuite 另有条款 | [libspng](source-sdk-2013-master/src/thirdparty/libspng/LICENSE) |
| SDK Snappy | BSD-3-Clause，Google；tier1 工程声明编译这些实现，不只是测试材料 | [snappy.cpp 原文](source-sdk-2013-master/src/tier1/snappy.cpp) |
| SDK ToGL 中明确带 TOGL CODE LICENSE 的文件 | Valve 单独授予的 MIT 类许可，按文件范围适用；不推及其他 SDK 文件 | [rendermechanism.h 代表性许可](source-sdk-2013-master/src/public/togl/rendermechanism.h) |
| SDK zlib 两份头文件 | zlib 许可；public 目录为 1.2.5，VMPI 中另有较早副本 | [public/zlib](source-sdk-2013-master/src/public/zlib/zlib.h)、[VMPI/ZLib](source-sdk-2013-master/src/utils/vmpi/ZLib/zlib.h) |
| SDK XZip | Info-ZIP 自定义许可及修改说明；不能简单标为 zlib | [XZip.cpp 完整文件头](source-sdk-2013-master/src/public/XZip.cpp) |
| SDK SHA-1、ICE、qsort_s、LZMA wrapper | 文件头声明公有领域来源；Valve 的封装/修改声明仍需保留，不把整个文件或整个库都据此重授权 | [SHA-1](source-sdk-2013-master/src/tier1/checksum_sha1.cpp)、[ICE](source-sdk-2013-master/src/mathlib/IceKey.cpp)、[qsort_s](source-sdk-2013-master/src/tier1/qsort_s.cpp)、[LZMA](source-sdk-2013-master/src/tier1/lzmaDecoder.cpp) |
| SDK rtime.cpp 内 Google strptime 部分 | Apache-2.0，仅对应其标注代码范围，文件其余部分单独处理 | [rtime.cpp](source-sdk-2013-master/src/gcsdk/steamextra/rtime.cpp) |
| SDK NvTriStrip | 本地 README 仅有使用方法及致谢，未找到完整独立许可授予；不自动标为 MIT/BSD | [README](source-sdk-2013-master/src/utils/nvtristriplib/readme.txt)；授权依据仍待核对 |
| SDK 随附第三方代码 | 以 Valve 的第三方法律声明和对应文件头逐项为准，不能统称 GPL/MIT | [thirdpartylegalnotices.txt](source-sdk-2013-master/thirdpartylegalnotices.txt) |
| SDK 静态库与导入库，包括 tier0/tier1/tier2/tier3、vstdlib、bitmap、datamodel、dmxloader、particles、shaderlib、vtf 等 | 保留其对应原始授权；库名称、AMD64/ARM64 格式及能否链接均不能证明独立分发权 | [SDK 库审计](diagnostics/sdk-library-audit/README.md)、[SDK LICENSE](source-sdk-2013-master/LICENSE) |
| Steamworks 头文件、steam_api 导入库与运行库 | Valve/Steamworks 授权单独核对；不声明为 MIT、GPL 或根许可，不因 SDK 中有文件就推断可任意分发 | [steam_api.h 版权头](source-sdk-2013-master/src/public/steam/steam_api.h)；具体运行库版本和分发资格待核实 |

**Valve 原文的两项授权要分开看：**第一项允许使用、复制和修改 SDK 开发运行于
Valve Source 1 的修改游戏；另一项明确允许免费分发 SDK 及其修改的源码或目标码，
前提是随附指定许可、第三方声明、版权和免责条款。因此，不能断言“SDK 源码放进
独立引擎仓库就一律禁止公开”，也不能把后者解释成所有独立引擎用途均已获准。
当前可确认存在 SDK 再分发授权；它对本项目具体开发用途、组合运行及第三方内容的
覆盖范围仍须分别核对。根政策不能收窄他人既有权利，也不能补出额外 Valve 授权。

## 引擎主要第三方依赖

| 组件 | 许可证 | 原始声明 |
| --- | --- | --- |
| bgfx、bx、TinySTL | BSD-2-Clause | [bgfx](Blue%20Engine%20Core/bgfx/bgfx-master/LICENSE)、[bx](Blue%20Engine%20Core/bgfx/bx-master/LICENSE)、[TinySTL](Blue%20Engine%20Core/bgfx/bx-master/include/tinystl/LICENSE) |
| 实际 MaterialSystem_bgfx 构建使用的 bkaradzic/bimg | BSD-2-Clause；内部编解码库分别见下表 | [bimg](Blue%20Engine%20Core/bgfx/source-build/upstream/bimg/LICENSE)、[构建引用](Blue%20Engine%20Core/MaterialSystem_bgfx/CMakeLists.txt) |
| 本地另一个同名 h2non/bimg | MIT；Go/libvips 项目，不能与上一项混为一谈；未据此认定引擎使用 libvips | [LICENSE](Blue%20Engine%20Core/bgfx/bimg-master/LICENSE)、[README](Blue%20Engine%20Core/bgfx/bimg-master/README.md) |
| bgfx.cmake 构建脚本 | CC0-1.0 | [LICENSE](Blue%20Engine%20Core/bgfx/source-build/upstream/LICENSE) |
| GLFW 3.4 | zlib | [LICENSE](Blue%20Engine%20Core/thirdparty/glfw-3.4/LICENSE.md) |
| EnTT 3.16 | MIT | [LICENSE](Blue%20Engine%20Core/thirdparty/entt-3.16.0/LICENSE) |
| stb | MIT OR Unlicense；测试/示例素材另查 | [LICENSE](Blue%20Engine%20Core/thirdparty/stb/stb-master/LICENSE) |
| VPhysics-Jolt 封装 | MIT，Joshua Ashton / Josh Dowell | [LICENSE](Blue%20Engine%20Core/VPhysics-Jolt-0.20/LICENSE)、[SDK 内副本](source-sdk-2013-master/src/vphysics_jolt/LICENSE) |
| Jolt Physics | MIT，Jorrit Rouwe；源码副本和子模块均保留原声明 | [Jolt LICENSE](Blue%20Engine%20Core/VPhysics-Jolt-0.20/joltphysics/src/LICENSE)、[SDK 内副本](source-sdk-2013-master/src/vphysics_jolt/joltphysics/src/LICENSE) |
| OpenAL Soft 1.25.2 | Library GPL v2 或以后版本（依据源码版权头） | [COPYING](Blue%20Engine%20Core/OpenAL/openal-soft-1.25.2/COPYING)、[版权头](Blue%20Engine%20Core/OpenAL/openal-soft-1.25.2/al/source.cpp) |
| OpenAL 内嵌 fmt 11.2.0、GSL | MIT，分别保留文本及例外 | [fmt](Blue%20Engine%20Core/OpenAL/openal-soft-1.25.2/fmt-11.2.0/LICENSE)、[GSL](Blue%20Engine%20Core/OpenAL/openal-soft-1.25.2/gsl/LICENSE) |
| OpenAL 修改版 PFFFT | BSD-3-Clause 类条款，原文含 NCAR/UCAR 署名和免责声明 | [LICENSE-pffft](Blue%20Engine%20Core/OpenAL/openal-soft-1.25.2/LICENSE-pffft) |

## bgfx / bimg 内嵌与可选组件

以下按当前源码登记，是否进入某个发布包取决于构建配置。相同组件的其他源码副本
也须保留自身声明，全部已发现的独立声明见索引。

| 组件 | 许可证摘要 | 原始声明 |
| --- | --- | --- |
| cgltf、Dear ImGui、meshoptimizer、IconFontCppHeaders、sdf | MIT，分别保留各版权声明 | [cgltf](Blue%20Engine%20Core/bgfx/bgfx-master/3rdparty/cgltf/LICENSE)、[ImGui](Blue%20Engine%20Core/bgfx/bgfx-master/3rdparty/dear-imgui/LICENSE.txt)、[meshoptimizer](Blue%20Engine%20Core/bgfx/bgfx-master/3rdparty/meshoptimizer/LICENSE.md)、[IconFont](Blue%20Engine%20Core/bgfx/bgfx-master/3rdparty/iconfontheaders/LICENSE)、[sdf](Blue%20Engine%20Core/bgfx/bgfx-master/3rdparty/sdf/LICENSE.txt) |
| DirectX-Headers | MIT | [LICENSE](Blue%20Engine%20Core/bgfx/source-build/upstream/bgfx/3rdparty/directx-headers/LICENSE) |
| fcpp | BSD-3-Clause | [COPYING](Blue%20Engine%20Core/bgfx/bgfx-master/3rdparty/fcpp/COPYING) |
| GLSL Optimizer | MIT；附属内容按文件头 | [license.txt](Blue%20Engine%20Core/bgfx/bgfx-master/3rdparty/glsl-optimizer/license.txt) |
| glslang | BSD-3-Clause 等混合许可，预处理器及附属组件不能概括为单一 BSD | [LICENSE](Blue%20Engine%20Core/bgfx/bgfx-master/3rdparty/glslang/LICENSE.txt) |
| SPIRV-Cross、SPIRV-Tools | Apache-2.0；原有声明及附属条款仍需保留 | [Cross](Blue%20Engine%20Core/bgfx/bgfx-master/3rdparty/spirv-cross/LICENSE)、[Tools](Blue%20Engine%20Core/bgfx/bgfx-master/3rdparty/spirv-tools/LICENSE) |
| SPIRV-Headers | Khronos MIT 类条款；LICENSE 逐项列出的例外及 CC BY 内容另行适用，不是统一 Apache-2.0 | [Headers LICENSE](Blue%20Engine%20Core/bgfx/bgfx-master/3rdparty/spirv-headers/LICENSE) |
| bgfx 示例 NanoVG / Blendish | zlib / MIT，随附示例也不能从清单遗漏 | [NanoVG 文件头](Blue%20Engine%20Core/bgfx/bgfx-master/examples/common/nanovg/nanovg.cpp)、[Blendish 文件头](Blue%20Engine%20Core/bgfx/bgfx-master/examples/20-nanovg/blendish.h) |
| Android native_app_glue | Apache-2.0 | [LICENSE](Blue%20Engine%20Core/bgfx/bgfx-master/3rdparty/native_app_glue/LICENSE) |
| Dawn | BSD-3-Clause；其内部依赖不据此统一重授权 | [LICENSE](Blue%20Engine%20Core/bgfx/source-build/upstream/bgfx/3rdparty/dawn/LICENSE) |
| metal-cpp | Apache-2.0 | [LICENSE](Blue%20Engine%20Core/bgfx/source-build/upstream/bgfx/3rdparty/metal-cpp/LICENSE.txt) |
| D3D4Linux | WTFPL v2，见源文件头 | [d3d4linux.cpp](Blue%20Engine%20Core/bgfx/source-build/upstream/bgfx/3rdparty/d3d4linux/d3d4linux.cpp) |
| RenderDoc 应用接口头 | MIT；不据此涵盖整个 RenderDoc 工具 | [renderdoc_app.h](Blue%20Engine%20Core/bgfx/source-build/upstream/bgfx/3rdparty/renderdoc/renderdoc_app.h) |
| Khronos API 头文件 | 文件分别使用 MIT、Apache-2.0 等，以 SPDX/版权头为准 | [WGL MIT](Blue%20Engine%20Core/bgfx/source-build/upstream/bgfx/3rdparty/khronos/wgl/wglext.h)、[GLES Apache](Blue%20Engine%20Core/bgfx/source-build/upstream/bgfx/3rdparty/khronos/GLES2/gl2platform.h) |
| ASTC Encoder、etc1 | Apache-2.0 | [ASTC](Blue%20Engine%20Core/bgfx/source-build/upstream/bimg/3rdparty/astc-encoder/LICENSE.txt)、[etc1](Blue%20Engine%20Core/bgfx/source-build/upstream/bimg/3rdparty/etc1/LICENSE) |
| etc2、IQA、PVRTC | BSD-3-Clause 类条款，分别保留原文 | [etc2](Blue%20Engine%20Core/bgfx/source-build/upstream/bimg/3rdparty/etc2/LICENSE.txt)、[IQA](Blue%20Engine%20Core/bgfx/source-build/upstream/bimg/3rdparty/iqa/LICENSE)、[PVRTC](Blue%20Engine%20Core/bgfx/source-build/upstream/bimg/3rdparty/pvrtc/LICENSE.TXT) |
| libsquish、NVIDIA Texture Tools | MIT | [libsquish](Blue%20Engine%20Core/bgfx/source-build/upstream/bimg/3rdparty/libsquish/LICENSE)、[NVTT](Blue%20Engine%20Core/bgfx/source-build/upstream/bimg/3rdparty/nvtt/NVIDIA_Texture_Tools_LICENSE.txt) |
| LodePNG | zlib 类许可 | [LICENSE](Blue%20Engine%20Core/bgfx/source-build/upstream/bimg/3rdparty/lodepng/LICENSE) |
| edtaa3 | MIT / 公有领域，按原文对应代码范围 | [LICENSE](Blue%20Engine%20Core/bgfx/source-build/upstream/bimg/3rdparty/edtaa3/LICENSE.md) |
| TinyEXR / 内含 OpenEXR 代码 | BSD-3-Clause 类条款及文件中附带的 OpenEXR 声明 | [tinyexr.h 许可区](Blue%20Engine%20Core/bgfx/source-build/upstream/bimg/3rdparty/tinyexr/tinyexr.h) |
| TinyEXR 内含 miniz | MIT 类许可，保留 Valve / RAD / Rich Geldreich 等原始声明 | [LICENSE](Blue%20Engine%20Core/bgfx/source-build/upstream/bimg/3rdparty/tinyexr/deps/miniz/LICENSE) |
| bimg 内含 stb | MIT OR Unlicense | [stb_image.h 末尾许可区](Blue%20Engine%20Core/bgfx/source-build/upstream/bimg/3rdparty/stb/stb_image.h) |

## BPC / Qt 与工具链

BPC 使用 Qt 5.15 的 Core、Gui、Widgets、Xml；Windows 包还复制 qwindows 插件。
这些 Qt 模块提供 LGPLv3 / GPL 的开源授权路径或商业授权；本项目的非商业许可
不能代替 Qt 授权。当前应按适用的 LGPL 路径准备相应声明、对应源码获取安排及
库替换权利，不能因动态链接就省略这些义务。

- [Qt 官方 GPL/LGPL 义务说明](https://www.qt.io/development/open-source-lgpl-obligations)
- [Qt 5.15.2 LGPLv3 原文](https://github.com/qt/qtbase/blob/v5.15.2/LICENSE.LGPL3)
- [Qt 5.15.2 第三方源码与声明目录](https://github.com/qt/qtbase/tree/v5.15.2/src/3rdparty)

所用 Windows Qt 的 mkspecs 配置显示内嵌 FreeType、HarfBuzz、double-conversion、
PCRE2，以及 JPEG/PNG 支持。不能只登记“Qt”而遗漏这些内部组件。
对应 Qt 版本的记录入口如下；某插件/代码是否随包交付需按最终包确认。

| Qt 内嵌组件 | 许可摘要 | Qt 5.15.2 上游声明入口 |
| --- | --- | --- |
| FreeType | FTL OR GPL-2.0；内部 zlib、BDF、PCF 部分另有 zlib/MIT 条款 | [qt_attribution.json](https://github.com/qt/qtbase/blob/v5.15.2/src/3rdparty/freetype/qt_attribution.json) |
| HarfBuzz-NG | MIT | [qt_attribution.json](https://github.com/qt/qtbase/blob/v5.15.2/src/3rdparty/harfbuzz-ng/qt_attribution.json) |
| PCRE2 / SLJIT | BSD-3-Clause / BSD-2-Clause | [qt_attribution.json](https://github.com/qt/qtbase/blob/v5.15.2/src/3rdparty/pcre2/qt_attribution.json) |
| libpng | Libpng AND libpng-2.0 | [qt_attribution.json](https://github.com/qt/qtbase/blob/v5.15.2/src/3rdparty/libpng/qt_attribution.json) |
| double-conversion | BSD-3-Clause | [qt_attribution.json](https://github.com/qt/qtbase/blob/v5.15.2/src/3rdparty/double-conversion/qt_attribution.json) |
| LibJPEG-turbo | Qt 归属记录标为 IJG；内部其他文件仍以实际版权/许可头为准 | [qt_attribution.json](https://github.com/qt/qtbase/blob/v5.15.2/src/3rdparty/libjpeg/qt_attribution.json) |
| zlib | zlib | [qt_attribution.json](https://github.com/qt/qtbase/blob/v5.15.2/src/3rdparty/zlib/qt_attribution.json) |
| 其他 Qt 内部代码 | 逐项按 qt_attribution.json、LICENSE 和编译配置核验，不以 Qt 的 LGPL 覆盖 | [完整第三方目录](https://github.com/qt/qtbase/tree/v5.15.2/src/3rdparty) |

**待补齐：**当前最小 Qt 二进制下载没有完整随附许可/对应源码交付材料，上表还不是
发布包完整归属清单。公开 BPC 源码不会自动补足分发 Qt DLL/Framework 的义务。
Windows、Linux、macOS 使用的具体 Qt 构建必须分别核验，不能直接套用 Windows 配置。

随附的 CMake 工具包也有独立版权及 cmcurl、cmlibarchive、cmliblzma、cmlibuv、
cmnghttp2、cmzstd 等内部组件，原文已列入索引。系统 SDK、MSVC 运行库和操作系统
框架遵循其供应商条款；没有因它们是构建依赖而声明可随意重分发。

## 字体与其他素材

已跟踪的 31 个字体及其内嵌许可证据列在原始声明索引中，包括 OFL、Apache-2.0、
CC0、CC BY-SA、LGPL 和授权未确认的字体。字体、模型、纹理及音效不能套用代码许可。

Jolt Assets 的 [说明](Blue%20Engine%20Core/VPhysics-Jolt-0.20/joltphysics/src/Assets/LICENSE)
表示其中指定 Guerrilla Games 素材获准按 MIT 发布；这不覆盖所有资源。
[Racetracks](Blue%20Engine%20Core/VPhysics-Jolt-0.20/joltphysics/src/Assets/Racetracks/LICENSE.txt)
另带 LGPLv3 文本，不能并入 Jolt 的 MIT 条目。

已复核原作者发布包并比对二进制 SHA-256 的重点字体：

| 字体 | 进一步确认的条款与状态 |
| --- | --- |
| Bleeding Cowboys | [作者发布页](https://www.dafont.com/bleeding-cowboys.font)标为个人免费使用，商业用途需联系作者；下载包无单独说明。个人使用不等于组织非商业再分发，不按根政策或 MIT 放行 |
| Cheap Fire | 原包要求随附 chp-fire.txt、禁止未经许可修改、CD 集合需许可、在线/Web 集合需先联系作者。当前仓库没有随字体保留该文本，现已补录；在线再分发权限仍待确认 |
| Mia's Scribblings | 原包说明 free for all，商业使用希望收到副本或署名；不是仅凭 All Rights Reserved 即可认定受限，现已随附原始说明 |
| Visitor | 原包允许个人/商业使用及站点免费再分发，要求保留说明；未经许可不得修改或营利分发。现已随附原始说明，不能按无条件 MIT 标注 |
| Ruritania | 作者发布页标为免费，原包无许可说明；该证据不足以确认完整修改/再分发条件 |

原始说明、来源和比对证据见 [字体声明](LICENSES/fonts/README.md) 与
[font-source-evidence.json](diagnostics/license-audit/font-source-evidence.json)。
这些字体位于已跟踪的 bgfx 示例中；本轮在自有 Engine、MaterialSystem、Bridge 和
BPC 源码中没有搜到上述五个文件名的引用，这不能取代所有动态资源路径的检查。

**仍未逐项清理：**其他字体、模型、纹理、音效及 SDK 游戏资源。
bgfx 自身的 [素材来源说明](Blue%20Engine%20Core/bgfx/bgfx-master/docs/license.rst)
还列有 GFDL 纹理、CC0 纹理和其他来源，不能统一当成 BSD 素材。
进一步核对的模型、纹理及文本分别见 [素材许可说明](LICENSES/assets/README.md)：
包括 Stanford 模型的非商业/署名条件、Orb 的 CC BY 4.0、法线图的双许可选择、
Poly Haven 的 CC0，以及尚需核验完整随附条款的 Gutenberg 文本。
详见 [复核报告](diagnostics/license-audit/FOLLOWUP.md)。上游仓库收录文件本身不证明所有用途已获准。

## 分发与更新

源码发布应保留全部适用的原始版权、许可和免责声明；二进制发布应按其实际组件
附带许可材料，并处理适用的源码提供、署名、修改说明及其他义务。
链接清单不能替代二进制包内所需的文本或源码交付。

新增、升级或替换依赖时，同时更新本清单、原始声明索引及各平台发布包材料。
待核实项目需要补足授权依据或从具体发布物中排除；本清单不构成“整个仓库已通过许可审计”的结论。

最近的 SDK 内嵌许可和素材复核见 [第三轮记录](diagnostics/license-audit/ROUND2.md)。
NvTriStrip、Uffizi、Gutenberg 与实际 Git 发布范围见 [第四轮记录](diagnostics/license-audit/ROUND4.md)。
现有 Windows BPC 包、Mac 源码验收 ZIP 及 SDK 本地运行库的实际交付内容见 [第五轮记录](diagnostics/license-audit/ROUND5.md)。
