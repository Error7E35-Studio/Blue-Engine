# 模型、纹理与示例文本许可

本文件为 2026-12-14 的来源与条件记录，原作者条款优先；不把示例素材重新授权为
根政策或 bgfx 的 BSD 许可。对应文件、Git 状态及 SHA-256 见
[embedded-review.json](../../diagnostics/license-audit/embedded-review.json)。
CC BY 4.0 的 [许可全文](CC-BY-4.0.txt) 已从 Creative Commons 官方来源保存；
这份通用文本不替代每个作品的作者署名或来源证明。
来源对应关系以 bgfx 自带 [素材说明](../../Blue%20Engine%20Core/bgfx/bgfx-master/docs/license.rst)
为依据；除特别说明外，没有声称本轮对每个转换后的文件完成了原始数据内容匹配。

## Stanford Bunny

Stanford University Computer Graphics Laboratory 提供数据；本地 bgfx 示例包含
`examples/runtime/meshes/bunny.bin`、`bunny_decimated.bin`、`bunny_patched.bin`。

[Stanford 原始仓库条款](https://www.graphics.stanford.edu/data/3Dscanrep/)
允许研究使用和免费镜像/再分发，要求注明数据及模型来源。商业用途或销售产品中
使用模型/图像需取得许可，页面也有出版物例外。故不能将它们当作无商业限制的 BSD/MIT 模型。
上游经过转换/处理；各文件精确处理步骤本轮未核实。

## Light Transport Equation Orb

作品：Light Transport Equation Orb；建模者：MirageYM。
来源：[lighttransport/lighttransportequation-orb](https://github.com/lighttransport/lighttransportequation-orb)。
作者 README 指定 [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/)。
本地 `examples/runtime/meshes/orb.bin` 为 bgfx 随附的转换版本，具体转换参数未核验。
分发时保留作者、作品、来源和许可信息，并注明所知修改；不得以根政策限制原许可权利。

## Julian Herzog 法线图

作品：Normal map example with scene and result；作者：Julian Herzog。
来源：[作者在 Wikimedia Commons 发布的作品页](https://commons.wikimedia.org/wiki/File:Normal_map_example_with_scene_and_result.png)。
当前作者页同时提供 GFDL 1.2 或以后版本，以及 CC BY 4.0，可选其一。
bgfx docs/license.rst 只标注 GFDL，不能据此忽略作者提供的另一个授权选项。

本地 `examples/assets/textures/normalmap.png` 是 1024×1024，原作品页图像为
6144×2048；上游裁剪/缩放的具体操作与内容对应尚未核实，不能称为未修改原件。
若确认来源对应并按 CC BY 4.0 分发，应保留上述作者、作品名、来源和许可，注明
其为经处理的版本及所知修改。不能仅凭文件名相似就宣布整套纹理已清理。

## Poly Haven aerial_rocks_04

来源：[aerial_rocks_04](https://polyhaven.com/a/aerial_rocks_04)。
[Poly Haven 资产条款](https://polyhaven.com/license) 将其资产按 CC0 提供；
网站本身、标志、用户投稿渲染图等不因此全部成为 CC0。
本地源码 JPG 及转换后的 KTX 已记录在上述证据清单；这不覆盖其他站点的纹理。

## Uffizi / 其他 light probe

bgfx 的来源说明指向 [Paul Debevec Light Probe Image Gallery](https://www.pauldebevec.com/Probes/)。
本地有 Uffizi EXR/KTX，当前所读页面没有找到完整的通用再分发许可条款。
不能从“提供下载”推导 MIT、BSD 或公有领域；保持待核实。
其他场景探针同样需要按其作者、采集者和具体来源核查。
第四轮已下载并对照两份作者站 EXR，均与本地 EXR 哈希不同。见[文件比对与用途](../../diagnostics/license-audit/ROUND4.md#uffizi-光照探针)。

## Sherlock Holmes / Project Gutenberg 文本

本地 `examples/runtime/text/sherlock_holmes_a_scandal_in_bohemia_arthur_conan_doyle.txt`
是 Arthur Conan Doyle 的作品节选，文件开头保留了 Project Gutenberg 字样和条款引用，
文件中没有完整 Project Gutenberg License。

[Project Gutenberg 官方说明](https://www.gutenberg.org/policy/license.html)
区分作品本身的版权状态、商标和电子书条款，也提醒美国以外的使用者核对本地法律。
不能一概当作 BSD 文本。当前需要核对这个节选所对应版本的许可随附与商标处理，
未在此自动删除标记、重新授权文本或判定全球公有领域。
已对照[第 1661 号官方目录](https://www.gutenberg.org/ebooks/1661)，确认作品在美国的公有领域状态，现有带旧提示的节选仍需按相应分发条件核对。

## 适用范围

这些内容即使不进入引擎运行时，只要留在公开 Git 树或源码包里，仍可能被再分发。
本说明需要随具体素材一起进入发布物，不能由一个网站链接替代许可证要求的全部交付材料。
其余模型、纹理、音效、SDK 资源不因本次登记而自动获准发布。
