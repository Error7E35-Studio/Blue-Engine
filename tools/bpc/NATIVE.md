# BPC Qt 的 Linux / macOS 宿主适配

这里适配 BPC 工具本身，不增加引擎未实现的目标组合。Linux / macOS 均能生成
当前 Windows AMD64 工程，Windows 构建后发布事件仍然调用 Windows CLI。
生成工程使用 `MSBuildThisFileDirectory` 相对路径，可以随同工作区转移到 Windows。
已有 VPC、运行时逻辑和两套公共库布局保持不变。

## M4 MacBook Pro 原生验收

在 Mac 上安装 Codex 后，打开包含本次修改的同一份仓库。仅复制之前提交的旧版本
不会包含这些尚未提交的新文件；需同步 `tools/bpc`、`bpc`、`.gitattributes` 和
`.github/workflows/bpc-native.yml`，以及当前工作区中对应的现有工程修改。
应同步同一份当前源码工作区；仅复制 BPC 新文件不能保证模板清单与 Mac 源码一致。
可运行 `python3 tools/bpc/scripts/import_workspace.py --check` 核对清单。
不要复制 Windows 的 build、dist 和 `_deps` 二进制。

使用原生 ARM64 Terminal；验收脚本会拒绝 Rosetta 的 x86_64 会话，防止包架构标错。
准备 Xcode Command Line Tools、CMake、Python 3 和 ARM64 Qt 5.15 开发包。
若已使用 Homebrew，可自行安装依赖：

```sh
xcode-select --install
brew install cmake qt@5 python
```

工具准备好后，在引擎根目录运行：

```sh
sh tools/bpc/scripts/verify-macos-m4.sh "$(brew --prefix qt@5)"
```

这个命令只构建 BPC：依次编译、运行三组 CTest、安装 `.app`、用 macdeployqt
部署 Qt Frameworks / Cocoa 插件、启动实际打包的 GUI 和 CLI，检查 Unicode 路径、
Windows 工程生成以及公共库发布。不会编译引擎，不会发布到真实引擎/SDK公共库目录。

默认输出：

- `build/bpc-Darwin-arm64/Testing/Temporary/LastTest.log`
- `build/bpc-Darwin-arm64/native-preview.png`
- `build/bpc-packages-Darwin-arm64/bpc-qt-macos-arm64/BPC.app`
- 同目录下的 `.tar.gz` 开发包

运行包内的 `bin/bpc-cli` 是相对定位的启动器，执行 `.app/Contents/MacOS/bpc-cli`；
因此 GUI 与 CLI 使用相同的已部署 Frameworks。可把整个包移到其他目录再检查。
包是本地开发产物；公开分发时的签名、公证和最低 macOS 版本需按所用 Qt/SDK单独验收。

若需要重跑，传入新的输出目录，以免旧 Frameworks 混入：

```sh
sh tools/bpc/scripts/verify-macos-m4.sh "$(brew --prefix qt@5)" \
  build/bpc-Darwin-arm64 build/bpc-packages-M4-check2
```

Intel Mac 使用 `build-native.sh`，在 x86_64 本机分别生成明确标识的 Intel 包；
不会把 ARM64、Intel 或 Universal 包标成 AMD64。Universal 构建需另外提供同时
支持两种架构的 Qt 开发包，并显式配置 `CMAKE_OSX_ARCHITECTURES`。

## Linux 原生构建

Qt 5.15 的 Core / Gui / Widgets / Xml、C++11 编译器、CMake、Python 3 为依赖。
Debian / Ubuntu 系列可以使用发行版开发包，例如：

```sh
sudo apt-get install build-essential cmake python3 qtbase5-dev qtbase5-dev-tools
sh tools/bpc/scripts/build-native.sh
```

无桌面会话的机器还需要 `xvfb`、`xauth`；脚本通过 Xvfb 实际启动 Qt GUI。
发行版自定义 Qt 前缀可作为第一个参数传入。脚本不会自行安装系统依赖。

Linux 安装布局：`bin/bpc`、`bin/bpc-cli`、
`share/applications/org.blueengine.bpc.desktop`、`share/doc/bpc`。
运行包使用本机发行版的 Qt 与 XCB / Wayland 插件，不捆绑 glibc，也不宣称一个包
适用于所有发行版。独立的架构包名来自 CMake 实际目标处理器和指针宽度。

## 工作区定位和后端

定位优先级为 `--root`、`BPC_ROOT`、当前目录向上搜索、程序所在目录向上搜索。
从 Finder 启动 `.app` 时不依赖当前工作目录；没有定位到仓库时，可通过 GUI 选择。
外部后端带目录的相对 executable 相对扩展文件解析；裸命令通过宿主 PATH 查找，
POSIX 下检查执行权限，不调用 PowerShell 或 shell。

Windows 工程若提示 publisher 缺失，部署 Windows BPC 包到工作区，或者在 Windows
构建时显式设置 `/p:BpcExecutable=C:\path\to\bpc-cli.exe`。原生 Linux/macOS
CLI 不会被拿去执行 Windows 的发布事件。

## 验证记录的边界

本次编辑环境为 Windows；当前未连接到 M4 Mac，也没有可用 Linux 运行环境。
Windows 上的宿主辅助逻辑测试不能替代 Cocoa、XCB/Wayland 或原生动态库装载测试。
原生 CI 已写入 `.github/workflows/bpc-native.yml`，包含 Ubuntu、macOS ARM64 和
Intel 三个作业；此会话未推送或触发远端作业。M4 验收以实际脚本日志为准。

部署机制参考 Qt 官方的 [macOS 部署说明](https://doc.qt.io/qt-6/macos-deployment.html)，
项目使用 Qt 5.15 的 macdeployqt，不使用 Qt 6 的 CMake deployment API。
