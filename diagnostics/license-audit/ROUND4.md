# 第四轮审核：待核素材与 Git 发布范围

日期：2026-12-14。审核对象为当前 Blue Engine 工作区及本地可见的 Git 引用。

## NvTriStrip

`source-sdk-2013-master/src/utils/nvtristriplib/` 有 8 个已跟踪文件，包括实现、头文件、VPC 和 README。README 说明来源并致谢 NVIDIA 与 Blizzard 的贡献人员，源码与头文件中未找到明确的独立分发授权。历史 NVIDIA 发行入口目前无法提供可核验的许可文本，本轮也未能从 Valve 当前上游取得该目录来做文件比对。

目录里的 `nvtristriplib.vpc` 定义了可生成 `nvtristrip` 的工程，`nvtristrip.h` 包含 MSVC 自动链接指令。本轮在 `everything.sln`、SDK 的 VPC 分组和自有 Engine、MaterialSystem、Bridge、BPC 的工程及源码中未找到直接引用，因此当前证据指向 SDK 随附工具源，尚未确认其进入引擎二进制。

发布判断仍待确认。可用于查证的证据是与此版本对应的 NVIDIA 原始发行条款，或能证明此副本确由 Valve 在对应 SDK 版本中提供并受其再分发授权覆盖的原始发行记录。参见[本地 README](../../source-sdk-2013-master/src/utils/nvtristriplib/readme.txt)及 [Valve SDK 许可](https://github.com/ValveSoftware/source-sdk-2013/blob/master/LICENSE)。

## Uffizi 光照探针

[Paul Debevec 的发布页](https://www.pauldebevec.com/Probes/)提供 Uffizi 的 angular map 与 latitude-longitude EXR。下载并比对后，它们与仓库里的 `uffizi-large.exr` 均非字节相同。两个下载文件的前 4 KiB 也未检出版权、许可或所有者关键字。该检查只覆盖这两个 EXR 的原始数据及文件头截取。

| 文件 | 字节数 | SHA-256 |
| --- | ---: | --- |
| 作者页 angular EXR | 4,997,279 | `d27b7f3653be8476fdc28a4055f14a4e583323501b1c417fbb2edd2e3ed140d7` |
| 作者页 latlong EXR | 5,806,079 | `178760019f3d909e27174497859b7532c21c885398ece3fcd9ee1a73541840a2` |
| 仓库 `uffizi-large.exr` | 8,085,615 | `700f2c5d9897d53339eb0e9fccb8518930e6749edd4bdc0c7d80a800bb0a6aeb` |
| 仓库 `uffizi.ktx` | 12,582,980 | `f0a7e3a636632c199f1000165e5a316727c7f1958f0732bfc9d7b28f35f5e615` |

已找到 bgfx 的 `09-hdr` 示例直接加载 KTX，自有 Engine、MaterialSystem、Bridge 和 BPC 的本轮源码及工程文件名搜索未命中。两份仓库文件均出现在已提交的示例目录中。作者页指明了素材来源，但本轮未找到适用于仓库副本的明确再分发授权，仍应单独处理。

## Gutenberg 节选

本地文件的章节标题、开头段落和结尾与 [Project Gutenberg 第 1661 号书的当前版本](https://www.gutenberg.org/cache/epub/1661/pg1661.txt)对应，标点和格式有差异。人工抽查确认了作品和章节，未定位到原始转录版本或验证全文逐字匹配。[官方目录](https://www.gutenberg.org/ebooks/1661)标明该作品在美国属于公有领域。

本地节选保留 Project Gutenberg 名称、旧版提示及旧域名，没有完整条款。按[官方许可](https://www.gutenberg.org/policy/license.html)第 1.C 至 1.E 节，作品本身的版权状态、带 Gutenberg 名称的发行和美国以外的权利属于不同问题。当前可确认作品在美国的状态。带旧提示的现有节选是否适合直接随仓库分发仍待处理，不能用目录的公有领域标签替代对该副本的核对。

## Git 发布范围

`master` 和本地远端跟踪引用 `origin/main` 同指 `f81cf0f`。遍历普通分支可达的两个提交，没有找到以 `.lib`、`.dll`、`.exe`、`.a`、`.so`、`.dylib`、`.vpk`、`.zip`、`.7z` 或 `.msi` 结尾的文件。检查依据是 Git 树的文件名，未逐个识别无扩展名文件或 `.bin` 的内容，也未查询服务器上实时引用。

本地 Codex 快照另有一个指向树的引用，记录了 40 个 ZIP 和 1 个 7z，包括 `Blue Engine Test.7z` 与 `bridge-staging/` 中的压缩包。该树与普通分支的提交历史属于不同范围。若发布物包括整个 `.git`、本地工作目录或该快照引用，前面的普通分支结论便不适用。Git 分支已经提交的示例素材则会随普通分支历史保留，单独修改工作区或忽略规则无法改变旧提交。

本轮只更新许可记录。SDK 源码、示例资产、Git 历史及运行时都保持原状。
