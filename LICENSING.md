# Blue Engine 许可边界说明

根目录 [LICENSE.txt](LICENSE.txt) 是当前 Blue Engine 自有代码的正式许可条款，
标题为 **Blue Engine Licensing Policy**。此前根目录的 GPLv3 文本是占位内容，
现已按项目维护者要求替换。

该政策仅适用于 Error7E35 Studio 拥有版权或有权按该政策授权的代码及其修改。
不得仅因文件位于本仓库，就将第三方代码、素材或他人的贡献重新授权为本政策。
本说明不撤销其他权利人已经授予的权利，也不撤销任何此前有效授予的许可。

## 自有代码

允许的用途、衍生作品的源码公开和免费分发要求，以及商业与闭源授权的当前状态，
以 LICENSE.txt 为准。这是带有非商业限制的源码可用许可，不应标识为 GPLv3 或
OSI 认可的开源许可证。第三方材料不因与自有代码一起分发而自动适用该政策。

## 第三方代码、库及素材

完整登记入口为 [第三方许可清单](THIRD_PARTY_NOTICES.md) 和
[本地原始声明索引](THIRD_PARTY_LICENSE_INDEX.md)，包括引擎、Bridge、SDK、
BPC、内嵌依赖、可选后端、构建工具和字体。清单中的待核实项目不代表已获准发布。

## Source SDK 与 Bridge 桥接层

`source-sdk-2013-master/` 中未另行单独授权的 Valve 代码及其派生修改保留 Source 1 SDK License。
其中原有第三方组件，以及文件自身另有明确许可的代码，按各自条款处理。例如部分
ToGL 文件有 Valve 单独授予的 MIT 类许可；不能仅凭 Valve 版权头就统一归类。
根政策不能重新授权他人代码或扩大其允许用途。

Blue Engine 将 `Bridge/Bridge/` 定义为 **Source SDK 衍生桥接层**。发布该衍生层时，
对其中适用 Source 1 SDK License 的内容遵守 Valve 的分发条件，包括免费分发、
随附 SDK LICENSE、thirdpartylegalnotices.txt、版权与免责条款。Blue Engine 根政策
仅适用于 Error7E35 Studio 有权按该政策授权的贡献，并保留上游已经授予的权利。

Bridge 直接包含 Valve 的 `studio_virtualmodel.cpp` 和 SDK 头文件。其内含的 LZMA 解码器
保留 Igor Pavlov 的公有领域声明，stb_image 保留上游双许可。`Bridge/OfflinePlatform/`
位于单独的许可清单条目，按其实际文件来源处理。分发许可和本项目使用 SDK 的具体用途
仍须分别按 Valve 原文核对。证据见[第三方许可清单](THIRD_PARTY_NOTICES.md)。

## 主要原文入口

第三方组件继续遵循各自的原始许可证。分发其源码、修改版本、库或组合程序时，
需要分别满足对应的用途限制、声明保留、源码提供及其他适用要求。
根政策不授予额外的 Valve、Qt 或其他第三方权利。

主要许可入口包括：

| 组件 | 许可入口 |
| --- | --- |
| Source 1 SDK 及其修改 | [SDK LICENSE](source-sdk-2013-master/LICENSE) 和 [第三方法律声明](source-sdk-2013-master/thirdpartylegalnotices.txt) |
| bgfx | [上游许可](Blue%20Engine%20Core/bgfx/bgfx-master/LICENSE)，内部第三方组件分别保留许可 |
| bx | [上游许可](Blue%20Engine%20Core/bgfx/bx-master/LICENSE) |
| 本地 h2non/bimg 同名 Go 项目 | [上游许可](Blue%20Engine%20Core/bgfx/bimg-master/LICENSE)，不等同于 bkaradzic/bimg |
| VPhysics-Jolt | [封装许可](Blue%20Engine%20Core/VPhysics-Jolt-0.20/LICENSE)，Jolt 和素材另有各自声明 |
| OpenAL Soft | [COPYING](Blue%20Engine%20Core/OpenAL/openal-soft-1.25.2/COPYING) 和源码版权头，内含依赖分别适用原许可 |
| EnTT | [上游许可](Blue%20Engine%20Core/thirdparty/entt-3.16.0/LICENSE) |
| GLFW | [上游许可](Blue%20Engine%20Core/thirdparty/glfw-3.4/LICENSE.md) |
| stb | [上游双许可](Blue%20Engine%20Core/thirdparty/stb/stb-master/LICENSE)，测试素材另查 |
| Qt | 按所用版本、模块和分发方式遵守相应 GPL/LGPL 或商业授权，以及内含第三方条款 |
| 字体、纹理、模型和音效 | 按各素材原始许可处理，不能直接套用相邻代码的许可 |

此表是入口索引，不是穷尽清单。第三方声明缺失或来源未确认时，不能以根政策代替授权证明。
尤其是 GPL/LGPL 组件与自有非商业许可代码的组合，需要按实际链接、复制和发布方式
检查兼容性；同仓库或动态链接本身都不自动证明兼容。
