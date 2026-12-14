# Blue Engine

[简体中文](docs/readme/zh-Hans.md) · [English](docs/readme/en.md) · [Français](docs/readme/fr.md) · [Deutsch](docs/readme/de.md) · [日本語](docs/readme/ja.md) · [한국어](docs/readme/ko.md) · [繁體中文](docs/readme/zh-Hant.md) · [Русский](docs/readme/ru.md)

Blue Engine 由 Error7E35 Studio 开发，是一个基于 Source 引擎的实验性改造项目：**保持现有 Source 游戏代码（`client.dll` / `server.dll`）的接口语义不变，在它下面替换掉引擎、渲染、物理和运行时**。

**架构边界** — `betest.exe` → `launcher.dll` → `Engine.dll` 三级启动；`Bridge.dll` 把 Source SDK 接口翻译成原生 Blue API，游戏 DLL 基本可以原样运行。
**引擎层** — 自有 ECS 运行时与 tier0、bgfx 渲染（DX11 / DX12 / OpenGL / Vulkan）、Jolt 物理（经 VPhysics-Jolt）、NUMA 感知的 job 运行时。
**状态** — 目前是 Developer Beta 3（正在开发），仅面向开发与测试。仓库不含游戏素材和预编译游戏内容；构建需要自备 Source SDK Base 2013 Multiplayer 运行时与 Half-Life 2 资源。

Blue Engine is an experimental modernization of Source Engine by Error7E35 Studio: it **keeps the interface semantics of existing Source game DLLs (`client.dll` / `server.dll`) unchanged while replacing the engine, renderer, physics and runtime beneath them**.

**Architecture** — `betest.exe` → `launcher.dll` → `Engine.dll`, with `Bridge.dll` translating Source SDK interfaces to native Blue APIs so the game DLLs can run largely unmodified.
**Engine layer** — native ECS runtime and tier0, bgfx rendering (DX11 / DX12 / OpenGL / Vulkan), Jolt physics via VPhysics-Jolt, NUMA-aware job runtime.
**Status** — Developer Beta 3 (in development), development and testing only. No game assets or prebuilt game content are included; building requires your own Source SDK Base 2013 Multiplayer runtime and Half-Life 2 assets.

Current development line: **Developer Beta 3**
Build: **32300**

## Licensing

Blue Engine 自有代码采用 [Blue Engine Licensing Policy](LICENSE.txt)。
本项目当前采用限制商业用途的源码可用许可：允许免费的非商业学习、研究、开发、
修改及源码再分发；基于受该许可约束代码制作并分发的衍生作品必须公开源码、
免费分发，并保留版权及许可证声明。

商业使用、商业分发及闭源授权原则上需要 Error7E35 Studio 的单独书面许可；
工作室目前暂不接受此类授权申请。第三方组件保留其原始许可证及已授予的权利。
适用范围见 [许可边界说明](LICENSING.md)，正式条款以 LICENSE.txt 为准。
Source SDK、作为其衍生层的 Bridge 桥接模块及引擎和工具依赖见
[第三方许可清单](THIRD_PARTY_NOTICES.md)和[原始声明索引](THIRD_PARTY_LICENSE_INDEX.md)。

## Build

The Windows package requires local copies of the Source SDK Base 2013 Multiplayer
runtime and Half-Life 2 assets. Copy the required SDK `bin` files into
`Windows\bin`, the entire `platform` folder from the SDK installation root into
`Windows\platform`, and the HL2 assets into `Windows\betest\custom\hl2\`.
The language links above open the local setup steps, build entry points, and licensing information.

BPC's independent Qt project generator is in `tools/bpc`; see
[BPC usage, compatibility and script reference](tools/bpc/README.md).
It generates separate projects without replacing this solution. Its generated
projects publish libraries through explicit build-after events; the existing
projects described below retain their current deployment behavior.

Open `everything.sln` with Visual Studio 2022 and build the `Release|x64`
configuration. Startup uses a three-stage boundary:

`betest.exe` -> `bin/launcher.dll!LauncherMain` -> `bin/Engine.dll`

The `Main` project builds the thin executable bootstrap from one self-contained
`Main.cpp`. The `Launcher` project
owns content discovery, runtime loading, and the frame loop; `Engine.dll` owns
the ECS world, window, input, renderer, and NUMA-aware job runtime.

### macOS / Apple Silicon core

The Developer Beta 3 macOS port currently builds the engine architecture,
tier0 HAL, ECS scheduler, and job runtime on Apple Silicon with Xcode:

```sh
cmake --preset macos-arm64-debug
cmake --build --preset macos-arm64-debug
ctest --preset macos-arm64-debug
```

Use the corresponding `macos-arm64-release` preset for Release. All macOS
outputs, including the executable, dylib, and static core libraries, are written
to the repository's `game/macos` directory. The manually assembled Windows
runtime belongs in `game/Windows`: the bootstrap executable stays at that root,
while `launcher.dll`, `Engine.dll`, `tier0.dll`, `IArchitecture.dll`, and their
runtime dependencies belong in `game/Windows/bin`.

The macOS HAL identifies the Apple M-series SoC through `sysctlbyname`, reports
physical/logical and performance/efficiency core counts when the kernel exposes
performance levels, and models Apple unified memory as one NUMA node. macOS does
not expose a public exact-core pinning API, so worker placement remains under the
system scheduler while preserving P/E classification for later policy work.

SIMD follows a strict implementation boundary: C++ detects CPU/OS capabilities
and dispatches a backend; the selected backend performs Float32 add, multiply,
fused multiply-add, and every remainder element in handwritten assembly.

- x86-64: AVX2 and AVX-512 MASM (`SIMD_AVX2.asm`, `SIMD_AVX512.asm`)
- AArch64 / Apple Silicon: NEON (`SIMD_NEON_AArch64.S`)
- RV64: RISC-V Vector (`SIMD_RVV_RV64.S`)
- PPC64LE: VSX (`SIMD_VSX_PPC64LE.S`)

The C++ scalar implementation is used only when the detected CPU/OS has no
usable assembly SIMD backend; it is never used as an assembly backend's tail.
Before publishing a backend, the dispatcher executes add, multiply, and FMA on
19 elements so both the vector loop and its assembly remainder path are checked.
Set `BLUE_SIMD_FORCE=Scalar`, `AVX2`, `AVX512`, `NEON`, `RVV`, or `VSX` to test
a dispatch choice; unsupported choices still fail safely to scalar.

Visual Studio exposes these files inside the existing `IArchitecture` project
under `SIMD > Assembly`, with one filter per ISA. No extra Visual Studio project
is required.

For an AArch64 Linux, RV64 Linux, or PPC64LE Linux architecture-only build, use
`cmake -S . -B build-arch -DBLUE_ARCHITECTURE_ONLY=ON`, then build and run
`ctest --test-dir build-arch`. Windows x86-64 continues to use the Visual Studio
solution because its handwritten kernels use MASM.

This milestone is the portable engine-core layer. The shipping GLFW/bgfx window,
Metal renderer package, `.app` bootstrap, and macOS launcher dylib are not yet in
this CMake target; the current graphical runtime remains Windows-only until those
platform dependencies replace its Win32 handles and prebuilt Windows libraries.

## Engine architecture

Engine state is stored in generation-checked ECS entities with dense sparse-set
component pools. Runtime, input, camera, player, and world mesh data are
components; ordered systems declare read/write access and execute in Platform,
Input, Simulation, and Presentation phases. GLFW and bgfx systems remain on the
main thread, while independent future systems can opt into worker execution.

At startup the HAL discovers Windows NUMA nodes, processor groups, logical
processors, and per-node available memory. The Engine job system creates local
queues per NUMA node, binds workers across processor groups, permits cross-node
work stealing, and runs a node-queue self-test. Set `BLUE_ENGINE_WORKERS` to a
positive number to override the automatic worker count. Newer topology and
group-affinity APIs are resolved dynamically to preserve Windows 7 loading.

The job runtime also provides fenced task groups and chunked `ParallelFor`.
Large BSP submissions use it to copy vertices, copy and validate indices, and
first-touch working buffers across NUMA queues while preserving the synchronous
`BlueEngine_SetWorldMesh` ownership contract. A low-frequency ECS telemetry
system runs in the Worker domain and exercises multi-component queries without
moving GLFW or bgfx away from their required main thread.

The canonical release identity is defined in
`Blue Engine Core/Engine/BlueEngineVersion.h`. Update that file once for a new
package so the launcher log, window title, and renderer watermark stay aligned.

Visual Studio projects keep their normal project-local build outputs. The
repository does not install a global `PostBuildEvent` and does not automatically
copy static libraries, import libraries, DLLs, PDBs, or executables into the
public SDK and runtime directories. Select and copy deployment artifacts
manually so each consumer can choose the intended platform, configuration, CRT,
and ABI. The bootstrap and launcher still derive runtime paths from the
executable location and do not depend on the working directory.

`tier0` uses shared linkage by default. Visual Studio builds `tier0.dll` and its
import library in the project's configured output directories; deployment is
manual. The same existing project also supports a static build by setting
the MSBuild property `BlueTier0Linkage=Static`; that mode produces the explicitly
named `tier0_static.lib` and defines `BLUE_TIER0_STATIC` for Engine. CMake uses
the equivalent cache setting `BLUE_TIER0_LINKAGE=SHARED|STATIC`, defaulting to
`SHARED`.
