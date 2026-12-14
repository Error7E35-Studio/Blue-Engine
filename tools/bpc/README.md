# Blue Engine Project Creator (BPC)

BPC 的 Qt GUI 和 CLI 共用工程模型与生成器。无参数运行 `bpc` 打开 GUI；
`bpc-cli` 用于终端和生成工程中的公共库发布事件。BPC 不调用引擎构建。

## 当前交付范围

- Qt 5.15 Widgets：Windows / Linux / macOS 的同一份前端源码。
- Windows Qt 版以 Windows 7 为最低设计目标，x86 / AMD64 分开配置、构建和发布。
- 纯 C++98 的独立脚本解析、包含继承、变量、条件、依赖排序；无 Qt / OS 依赖。
- 自动扫描 `bpc/extensions/**/*.bpc`；也可用重复的 `--extensions` 加载额外扩展。
- Visual Studio 2022 后端，真实迁移当前根解决方案中的模块；其他 IDE 可通过外部进程后端扩展。
- 当前扩展只开放 Windows NT 6.x+ / AMD64 / MSVC v143 的完整引擎和游戏工程。
  其他公共库子目录、SDK 原有 Linux 库和架构层源码不等于完整平台支持。
- 不修改运行时、不运行或删除 VPC、不覆盖现有 `.vcxproj` 或 `everything.sln`。

Qt 5.15 的 Windows 7 目标支持见 Qt 官方说明：
<https://www.qt.io/blog/qt6-development-hosts-and-targets>。
不得把 Qt 6 替代为 Windows 7 构建依赖。

**兼容性状态：** 设置 Windows 7 的 API / PE 子系统下限不等于已经验证兼容。
发布前必须在真实或虚拟 Windows 7 SP1 上验证 Qt、平台插件、运行库和 GUI/CLI。
建议使用相同架构的 Qt 5.15.2 MSVC 2019 包及兼容 Win7 的运行库；本机的较新编译器
仅可用于开发检查，不能据此认证 Win7 包。Linux、macOS 也需要各自的本机验证。
GDI Legacy 尚未实现；其约定下限仍为 x86 Windows 95、AMD64 XP Professional x64。
后续 GDI 宿主必须提供旧系统文件/进程/编码适配，不能链接本目录的 Qt 宿主库。

## 构建 BPC（独立于引擎）

使用 Qt 5.15 开发包、CMake 3.16+、C++11 编译器。以下路径均相对引擎根目录：

```powershell
cmake -S tools/bpc -B build/bpc-amd64 -G "Visual Studio 17 2022" -A x64 -DCMAKE_PREFIX_PATH=C:/Qt/5.15.2/msvc2019_64
cmake --build build/bpc-amd64 --config Release
ctest --test-dir build/bpc-amd64 -C Release --output-on-failure

cmake -S tools/bpc -B build/bpc-x86 -G "Visual Studio 17 2022" -A Win32 -DCMAKE_PREFIX_PATH=C:/Qt/5.15.2/msvc2019
cmake --build build/bpc-x86 --config Release
```

Windows 本机运行包可用 `scripts/package.ps1 -BuildDirectory build/bpc-amd64
-QtDirectory C:/Qt/5.15.2/msvc2019_64` 整理。脚本校验 GUI/CLI/Qt 的 PE 架构，
优先使用 windeployqt；最小 qtbase 开发包缺少该工具时，复制当前明确依赖的四个 Qt DLL
和 qwindows 插件。输出在 `tools/bpc/dist/bpc-qt-amd64`（32 位为 `bpc-qt-x86`）。

Win7 发布使用已验证的兼容工具链重新配置（例如安装 v142 后增加 `-T v142`），
不能混用两种架构的 Qt 库、插件和运行库。`cmake --install` 分别输出到
`bpc-qt-amd64`、`bpc-qt-x86`。Windows 使用对应 Qt 包的 `windeployqt` 部署两个
可执行文件及 `platforms/qwindows.dll`；兼容运行库另行验证。不依赖 Python 启动 BPC。

Linux/macOS 的原生安装、桌面入口、macOS `.app` 和一键验收见
[Linux/macOS 原生适配与 M4 验收](NATIVE.md)。使用各自 Qt 5.15 包，
`sh tools/bpc/scripts/build-native.sh /path/to/Qt5.15` 构建、测试并打包。
Qt GUI 不使用 Win32 绘制、PowerShell 或注册表。
Windows 工程可在这些宿主上生成；实际 MSVC 构建需要可用的 Windows 构建环境。
32 位 BPC 不限制生成 AMD64 工程；这里区分生成能力与调用本机工具链的能力。

## 使用

```powershell
bpc.exe --root "C:/path/to/Blue Engine"
bpc-cli.exe --root "C:/path/to/Blue Engine" --list
bpc-cli.exe --root "C:/path/to/Blue Engine" --branch current --target windows-nt6-amd64-vs2022 --configuration Release --scope full --dry-run
bpc-cli.exe --root "C:/path/to/Blue Engine" --branch current --target windows-nt6-amd64-vs2022 --configuration Release --scope game
```

GUI 根据分支、宿主、系统、CPU、发行版、工具链、后端、配置和范围逐级过滤。
没有发行版的目标不显示发行版控件。宿主来自当前操作系统，显示的 BPC 位数不用于过滤目标。
“检查生成计划”不写入工程。结果和异常显示在 GUI 日志或 CLI stderr（失败退出码 1）。
分支选择是描述文件选择，不执行 Git checkout。

解决方案入口输出在引擎根目录：`BPC-<branch>-<target>-<configuration>-<scope>.sln`。
迁移工程以带 profile 的 `.bpc.vcxproj` 名称放在原工程旁，保留其相对源码路径和
`MSBuildThisFileDirectory` 语义。原始项目和 filters 完整保留。独立 `.bpc` 项目放在
`bpc/generated/<profile>`。普通编译产物放在 `bpc/out/<branch>-<target>/<configuration>`。
现有 OpenAL 等外部构建脚本保留自己的内部构建及输出路径，不把它们伪装成普通 C++ 库。
生成工程的路径相对工程文件解析，不嵌入 Linux/macOS 宿主的绝对路径。
Windows 构建使用 `BpcExecutable` 指向 Windows `bpc-cli.exe`：Windows 本机生成时
优先相对定位相邻 CLI；其他宿主生成时默认定位工作区内 AMD64 Windows 运行包。
可以通过 MSBuild `/p:BpcExecutable=...` 显式覆盖。移动工作区时应同时保留该运行包。
Linux/macOS 的 `bpc-cli` 不会被错误写入 Windows 项目的构建后事件。

## .bpc 语言

`.bpc` 是 UTF-8 JSON 对象，不执行任意脚本代码。解析错误包含文件、行和列。
重复键、非法 JSON、过深嵌套、循环包含、循环变量、重复项目、未知依赖及依赖环均拒绝。
文件最大 16 MiB，包含深度上限 64。包含文件路径相对包含它的文件。

`include` 按顺序合并：对象递归合并、数组追加、标量由后者覆盖。子文件继承父文件的
变量，`${name}` 可递归展开。项目路径相对引擎根目录，禁止逃出工作区。
保留 MSBuild 的 `$(name)`、`%(name)` 原语义。

内置变量：`root`, `branch`, `host`, `target`, `os`, `arch`, `distro`, `toolchain`,
`backend`, `configuration`, `scope`, `profile`，用户不能覆盖。
`when` 使用这些维度，以字符串等值或字符串数组的任一值匹配；多个键为 AND。
项目 `overrides` 允许按相同条件追加/覆盖属性。

```json
{
  "format": 1,
  "variables": {"module": "Blue Engine Core/MyModule"},
  "projects": [{
    "id": "my-module",
    "kind": "static",
    "sources": ["${module}/main.cpp"],
    "source_directories": ["${module}/include"],
    "include_directories": ["${module}/include"],
    "defines": ["MY_MODULE_STATIC"],
    "compiler_options": ["/W4"],
    "linker_options": [],
    "libraries": [],
    "dependencies": [],
    "link_dependencies": [],
    "source_dependencies": [],
    "library_set": "engine",
    "abi": "windows-amd64-msvc143-${configuration}-MD-my-module",
    "output_name": "MyModule",
    "artifact_name": "MyModule.lib",
    "pre_build": [],
    "post_build": [],
    "overrides": [{"when": {"configuration": "Debug"}, "defines": ["MY_DEBUG"]}]
  }],
  "scopes": {"full": ["my-module"], "game": ["my-module"]}
}
```

`kind` 支持 `static/shared/executable/utility`。`source_directories` 递归收集 C/C++、
头文件、资源和 MASM 文件；文件列表在生成时固定，新增文件后重新生成。
`runtime_library` 可明确指定 MSBuild CRT 属性；默认保留模板逐文件/逐配置选项。
`output_directory` 支持自定义工作区内二进制输出路径。

`template` 是渐进迁移入口：导入既有 vcxproj 的逐文件设置、PCH、MASM、资源、自定义
targets、Makefile/Utility 构建步骤；必须通过 `template_targets` 显式声明适用目标。
不调用 VPC。SDK 迁移清单用 `remove_legacy_vpc_checks` 去除旧的 VPC CRC / 只读库准备事件，
其他构建步骤保留。`dependencies` 仅保证顺序；`link_dependencies` 同时启用 VS 自动链接；
`source_dependencies` 仅在 full 范围构建，在 game 范围使用 SDK 预编译库。

当前清单由 `scripts/import_workspace.py` 对维护中的根 solution 做一次只读提取：
`python tools/bpc/scripts/import_workspace.py --check` 检查变化。
显式重导入会更新 `.bpc` 清单，必须审查，不在 GUI 启动时自动执行。
当前迁移层仍依赖现有 vcxproj 描述；它是可工作的迁移阶段，并非所有模块已手工转换为
原生 sources/defines 描述。原 VPC 完全独立保留。

## 公共库与构建顺序

两套库为设计上的隔离边界，不合并、不互相搜索、不做缺失回退：

| 集合 | 当前 AMD64 映射 |
|---|---|
| engine | `Blue Engine Core/lib/public` |
| sdk | `source-sdk-2013-master/src/lib/public/x64` |

目标扩展的 `public_libraries` 必须为需要的集合显式提供 `path`。
Linux 发行版可在新增受支持扩展中通过 `distro` 和目录变量声明，当前不虚构可用组合。

带 `library_set` 的库项目默认生成 `BpcPublishLibrary` 构建后事件：
静态库复制 TargetPath；动态库复制导入库，`publish_dynamic_binary: true` 可同时发布动态库。
实际 DLL 运行时部署与公共链接库发布分别管理；保留 SDK 已有游戏部署命令。

事件在 producer 的 Build 完成阶段执行，ProjectReference 必须等它成功返回。
复制/锁定/ABI 冲突失败通过非零退出码阻止下游继续。临时输出先完整写入，再原子替换目标。
发布按公共目录加锁；每个文件的 `.bpc-abi/<file>.json` 记录 ABI 和 SHA-256。
已跟踪库不允许被另一 ABI（含不同配置）静默覆盖；需要另一套 SDK 时必须显式映射
至独立包目录。兼容不同配置的特殊情况必须由项目作者准确声明，不能假设所有 Debug/Release 相容。

已知清单中直接链接的自建公共库在 Link 前检查 ABI 标记及哈希。
game 范围要求先由匹配 SDK 构建/发布生成标记；旧的无标记库不会自动获得兼容认证。
现有第三方预编译库的完整 ABI 来源审计尚未完成：保留其既有显式路径和配置选择，
不能把当前标记机制描述为已自动证明所有第三方库兼容。`abi` 是构建描述者的契约，
不是对任意二进制 CRT/ABI 的自动反推。

## 扩展协议

扩展包含 `format: 1` 和 `targets` / `backends` 数组。ID 全局唯一。
目标声明 `hosts`（可生成的宿主）、`os/arch/distro/toolchain/backend`、
`configurations/scopes`、公共库映射、可选公共编译/链接参数。
`build_hosts` 记录实际构建宿主要求；BPC 只生成，不据此启动编译器。
分支描述文件显式列出允许的 targets 和工作区脚本。

外部后端：`driver: "process"`，声明 `executable`、`arguments`。BPC 直接启动进程，
不经 shell；追加 `--bpc-request <UTF-8 JSON 文件>`。请求包含 format、root、target、
profile 和已按依赖排序的 projects。后端负责输出根目录入口，stdout 为结果，stderr
为错误，非零退出码失败，超时终止。扩展代码属于用户安装的工具，不在扫描时执行。
`--dry-run` 只校验请求计划，不启动外部后端。
新增平台组合无需修改 BPC 主程序；新增完全不同的 IDE 可实现此协议。

## 验证边界

语言测试覆盖 Unicode、语法拒绝、包含继承、变量/包含循环、条件和依赖环。
工作区测试在临时目录验证真实工程输出、两套库隔离、dry-run、公共库复制、ABI 冲突、
外部修改校验和路径越界。仓库真实工程执行生成检查，不在本任务启动引擎构建。
最终引擎可构建性、Win7 实机、Linux/macOS GUI、GDI Legacy 均须分别验收。

`tests/integration.py` 可进一步用本机 MSBuild 构建一个独立微型夹具：从原生 `.bpc`
生成两个项目，以 `/m:4` 构建静态库、发布到 engine 集合，再从公共库完成下游链接并
运行程序。它不编译引擎源码，也不触碰两套真实公共库。可分别指定 x86/AMD64 的
`--bpc-cli`，验证 32 位生成器生成并构建 AMD64 目标。
