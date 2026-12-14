# 第三轮：SDK 嵌入许可与非字体素材

日期：2026-12-14。仅记录新增核对，前两轮事项继续见 REPORT.md / FOLLOWUP.md。
本轮没有删除源码/素材，没有运行引擎构建，没有公开或推送仓库。

## SDK 源文件里的独立许可

此前按 LICENSE 文件名扫描，会漏掉直接放在源文件头的授权。现增加了 12 个有针对性的
来源记录，保存文件 SHA-256、Git 状态和能够解析的工程声明引用，见
[embedded-review.json](embedded-review.json)。没有把工程里声明文件等同于实际完成链接。

| 内容 | 新确认的事实 | 对根政策的影响 |
| --- | --- | --- |
| Snappy | 完整 BSD-3-Clause 头；tier1_win64.vcxproj 声明编译实现 | 原许可及署名保留，不能只标 SDK 许可 |
| ToGL | 部分文件明确含 Valve 的 TOGL CODE LICENSE，正文为 MIT 类许可 | Valve 版权头并不总等于根 SDK 限制；只按具体文件适用 |
| zlib | public 和 VMPI 中有不同版本的头文件及 zlib 条款 | 不能把两个副本的版本/许可材料混成一份不对应的说明 |
| XZip | Info-ZIP 条款以及 Lucian Wischik 等人的修改说明 | 不是普通 zlib 标签；源码/二进制声明、修改标记等按原文 |
| SHA-1 / ICE / qsort / LZMA wrapper | 原文件注明公有领域来源，部分同时保留 Valve 头/修改 | 只确认所标识的来源，不把所有 Valve 封装一起认定为公有领域 |
| rtime.cpp | 其中 Google strptime 部分使用 Apache-2.0 | 只覆盖标识的部分，不把整个 Valve 文件标成 Apache |
| NvTriStrip | 随附 README 是接口/功能说明和致谢，当前组件没有找到完整独立授权 | SDK 分发上下文存在，但不能替作者推断 MIT/BSD 或无限制抽取使用权 |
| bgfx progmesh 示例 | 文件内 MIT 头 | 已补入例子代码清单，不能因不编译示例而漏登记 |

已更新 LICENSING.md 和 THIRD_PARTY_NOTICES.md 中对 SDK 的概括，明确文件单独许可的例外。
SDK 根许可证的免费再分发条件仍适用于其相应内容；没有将 SDK 重新授权。

## 素材来源核对

原来只有笼统“素材另查”，现将 6 组、10 个本地文件的路径及哈希登记，详见
[素材说明](../../LICENSES/assets/README.md)。来源关系来自 bgfx 自带的 docs/license.rst，
本轮没有对所有转换后的二进制模型与原始数据完成内容比对。

- Stanford Bunny：官方允许研究和免费再分发并要求署名；商业用途/销售产品另需许可，原页有出版物例外。不能与 bgfx 的 BSD 许可混用。
- Orb：作者上游明确 CC BY 4.0，建模者 MirageYM；已记录作者、作品、来源、许可与格式转换事实。
- normalmap.png：作者页同时给出 GFDL 和 CC BY 4.0 的选择。当前本地尺寸与作者原图不同，需要进一步确认裁剪/处理对应；不能称为原样文件，也不应只登记为 GFDL。
- aerial_rocks_04：Poly Haven 官方资产为 CC0；网站正文、标志等不在该结论内。JPG/KTX 两份已登记。
- Uffizi 探针：来源页提供下载，但本轮没有找到完整通用再分发授权。维持待核实，不自动标成公有领域。
- Gutenberg 节选：文件保留 Gutenberg 引用，但没有完整条款。需要核对对应版本的随附与商标义务，不能仅按作者年代判定全球公有领域，也不直接认定当前文件违法。

## 发布层面的状态

另从许可发布者的官方固定版本地址补录了 Apache 2.0、OFL 1.1 和 CC BY 4.0
通用全文，放在 LICENSES 下。OFL 下载页所带示例版权人占位头不冒充真实字体版权，
只保存从正式许可标题开始的原文。来源 URL、原始下载哈希和保存后哈希见
standard-license-sources.json。通用全文不能代替作者署名、素材对应关系或另行授权。

资产范围另作了 Git 清单统计：SDK game 目录有 1069 个已跟踪文件，bgfx 示例
assets 有 14 个，runtime 有 1507 个（含生成着色器及其他格式，不能全部称为模型/图片）。
见 asset-scope.json。这说明仅核对字体和十个已映射素材不足以完成整个源码树审计；
没有对其余全部资源给出通过结论。

本轮新增的已确认许可已经进入根清单和可重生成原文索引，原始上游文件头没有改动。
但完整仓库公开仍未通过：除已记录的 Valve 独立使用范围、字体及 Qt 包材料外，
NvTriStrip 独立许可、Uffizi 等素材、Gutenberg 对应条款、其他未逐项核对资源仍未解决。

自有根政策含非商业及衍生源码要求，只能约束有权授权的部分。不能拿它限制 ToGL MIT、
Snappy BSD 或 CC BY/CC0 素材已经授予接收者的第三方权利。

## 重跑

```powershell
python diagnostics/license-audit/review_embedded.py
python diagnostics/license-audit/inventory.py
python diagnostics/license-audit/write_index.py
```

脚本只生成审计证据和索引，不下载依赖、不生成引擎工程、不构建运行时。
网页依据及原始条款链接放在 LICENSES/assets/README.md 和 THIRD_PARTY_NOTICES.md 中。
