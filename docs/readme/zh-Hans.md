# Blue Engine · 简体中文

Blue Engine 由 Error7E35 Studio 开发，是一个基于 Source 引擎的实验性改造项目：**保持现有 Source 游戏代码（`client.dll` / `server.dll`）的接口语义不变，在它下面替换掉引擎、渲染、物理和运行时**。

**架构边界** — `betest.exe` → `launcher.dll` → `Engine.dll` 三级启动；`Bridge.dll` 把 Source SDK 接口翻译成原生 Blue API，游戏 DLL 基本可以原样运行。
**引擎层** — 自有 ECS 运行时与 tier0、bgfx 渲染（DX11 / DX12 / OpenGL / Vulkan）、Jolt 物理（经 VPhysics-Jolt）、NUMA 感知的 job 运行时。
**状态** — 目前是 Developer Beta 3（正在开发），仅面向开发与测试。仓库不含游戏素材和预编译游戏内容；构建需要自备 Source SDK Base 2013 Multiplayer 运行时与 Half-Life 2 资源。

**Developer Beta 3 · 32300**

## Windows x64 本地组装

从自己有权使用的 Steam 安装准备 Source SDK Base 2013 Multiplayer（App ID `243750`）和 Half-Life 2。SDK 版本和位数要与 Blue Engine 构建一致。

1. 打开 Source SDK Base 2013 Multiplayer 的本地安装目录，将 `bin` 中所需的运行库复制到 Blue Engine 的 `Windows\bin`。保留 SDK 子目录结构，跳过目标已有文件，确保 Blue Engine 模块保持原样。若 SDK 有 `bin\x64`，核对启动器搜索路径，避免混用 x86 和 x64 DLL。
2. 从同一个 SDK 安装根目录复制整个 `platform` 文件夹到 Blue Engine 的 `Windows\platform`，与 `Windows\bin` 同级。请保留 `platform` 下的目录结构。
3. 将 Half-Life 2 安装的 `hl2` 目录下所需的游戏资源复制到 `Windows\betest\custom\hl2\`。分卷 VPK 的 `*_dir.vpk` 与同名前缀的所有数据分卷放在一起。松散资源保留 `materials`、`models`、`sound`、`maps` 的目录层次。其他游戏的地图从相应安装取得。
4. 启动 Steam，在 `Windows` 目录运行 `betest.exe`。若提示缺库，核对 DLL 位数及实际搜索路径。额外依赖如 OpenAL 应使用项目支持的构建或正规发行包。

从 Steam 安装复制的文件只用于本机组装。对外分发 Blue Engine 时，请使用未加入这些文件的发布目录。重新组装后的启动尚未验证。

## 源码构建

Windows 用 Visual Studio 2022 打开 `everything.sln`，选择 `Release | x64`。BPC 是独立的 Qt 工程生成工具。Apple Silicon 的 CMake 预设覆盖可移植引擎核心，完整图形运行时见仓库主说明。

## 许可

Blue Engine 自有代码采用限制商业用途的源码可用许可。Source SDK、其衍生 Bridge 中受 Valve 条款约束的部分及其他第三方组件应遵守各自许可。以许可证原文为准。

[仓库主说明](../../README.md) · [BPC 文档](../../tools/bpc/README.md) · [根许可](../../LICENSE.txt) · [许可边界](../../LICENSING.md) · [第三方声明](../../THIRD_PARTY_NOTICES.md)
