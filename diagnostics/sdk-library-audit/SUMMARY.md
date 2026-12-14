# SDK 库与 ARM64 阻断项

本次只读扫描当前本地 SDK，不构建、不修改库和运行时。完整结果见 `inventory.json` 和 `README.md`。

## 架构结论

- SDK 目录内共找到 87 个库文件，包含第三方库和本地构建产生的导入库。
- 78 个为 AMD64，9 个为 x86；所有 archive 成员均已识别，未发现 ARM64、ARM64EC 或 Mach-O 库。
- `src/lib/public/x64` 的 27 个库全部为 AMD64 COFF。
- `src/lib/public/linux64` 的 14 个库全部为 AMD64 ELF；这些不能用于 Apple Silicon 原生链接。
- `src/lib/common` 的 10 个库全部为 AMD64。
- protobuf linux32 的两个 archive 中还内嵌了 `libz.a`，递归扫描后同样为 x86。
- SDK 第三方目录的 `libspng.a` 是 x86 ELF；不能因 `.a` 扩展名就当作 macOS 库。

使用 Visual Studio dumpbin 对 `tier0.lib` 和 `bitmap.lib` 进行了架构交叉核对。

## 不能把导入库当作实现源码

| 库 | 实际内容 |
|---|---|
| `tier0.lib` | AMD64 `tier0.dll` 导入库，SDK `src/tier0` 只有排除脚本，没有库本体实现 |
| `vstdlib.lib` | AMD64 `vstdlib.dll` 导入库，SDK `src/vstdlib` 只有排除脚本，没有库本体实现 |
| `steam_api64.lib` | AMD64 `steam_api64.dll` 导入库，不能仅靠重新编译导入库得到 ARM64 实现 |
| `tier1.lib` | 包含 42 个能找到同名 SDK 源码的对象，同时混入 RPCRT4.dll 导入成员；需要拆清平台依赖 |

Blue Engine 自己的 tier0 与 Valve SDK tier0 必须按实际导出接口和行为分别审计；名字相同不代表 ABI 可互换。

## 有较好的源码重编译基础

| 库或组件 | 本地源码证据 |
|---|---|
| mathlib | 22/22 个对象名有同名实现源文件 |
| tier1 | 42/42 个实现对象名有同名实现源文件；另有 Windows RPC 导入成员 |
| raytrace / fgdlib | 分别 3/3、5/5 |
| vgui_controls / matsys_controls | 分别 77/77、21/21 |
| choreoobjects | 5 个主要实现均在 `game/shared`；另一个对象为 debug_lib_check |
| Jolt 各库 | 当前库中 135 或 137 个对象名均能对应到源码，但 SSE/AVX 版本需按 ARM64 重新配置 |
| protobuf / libspng / LZMA | SDK 含实现源码；仍需检查旧平台代码、原子操作、编译选项及依赖 |

这里只证明源码线索存在。对象文件与源文件同名不证明版本完全相同，更不代表已在 ARM64 编译通过。

## 当前 SDK 中没有找到对应对象实现的主要库

`bitmap`、`datamodel`、`dmxloader`、`particles`、`shaderlib`、`vtf`。

这些库并非空接口：库内分别含图像处理、数据模型/序列化、DMX、粒子内建操作、基础 Shader、VTF 编解码等实际对象。
SDK 中有同类公开头文件及调用端，不能据此认定实现源码也已提供。

只找到部分实现的库：

| 库 | 同名源码对象 / 总对象名 | 仍缺的主要实现示例 |
|---|---|---|
| appframework | 1/5 | appsystemgroup、winapp、vguimatsysapp |
| gcsdk_sdk | 6/29 | jobmgr、gcclient、sharedobjectcache、msgprotobuf 等 |
| tier2 | 2/19 | tier2、fileutils、defaultfilesystem、renderutils 等 |
| tier3 | 1/7 | tier3、mdlutils、choreoutils 等 |
| vpklib | 1/3 | packedstore；另一个未匹配项为 debug_lib_check |

## 当前游戏工程确实依赖这些库

HL2MP Client 工程有 23 条直接 Library 项，Server 有 12 条，均包括隔离的引擎 `Bridge.lib`。
两者均列出 protobuf 的 Debug/Release 备选文件；这些不是同一配置下同时链接。

- Client 直接引用 bitmap、datamodel、dmxloader、particles、shaderlib、vtf、gcsdk_sdk、tier2/3、vpklib、vstdlib 等阻断项。
- Server 直接引用 dmxloader、particles、tier2/3、vstdlib 等阻断项。
- 两者都直接引用 steam_api64。

这里核对的是项目中显式的 Library 项，不是最终链接器全部使用符号的可达性分析；未做按符号的替换工作量估算。
许多库对象还声明了 `LIBCMT/libcpmt` 默认库，已有静态 CRT 约束；ARM64 迁移需要同时明确 CRT、ABI 和目标二进制格式。

因此，当前 ARM64 阻断同时来自缺少可用二进制和缺少部分基础库完整实现。应按实际使用接口安排源码重编译、补齐或替换，不能仅用缺库数量推算要重写的 Source 百分比。
