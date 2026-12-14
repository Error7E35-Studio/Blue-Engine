# OpenAL 动态库

源码固定为 OpenAL Soft 1.25.2，位于 `openal-soft-1.25.2`；上游文件及许可保持原样。来源和源码包 SHA256 见 `UPSTREAM.txt`。

重新加载根目录 `everything.sln`，选择 `Release | x64`，右键 **OpenAL → 生成**。

输出：

- `../../x64/Release/OpenAL32.dll`
- `../../x64/Release/OpenAL32.lib`（上游同时生成的导入库）

`Debug | x64` 输出到 `../../x64/Debug`；Win32 输出到 `../../Win32/<配置>`。本次已实际验证 Release x64，其余配置已接线但未编译验证。

项目使用已有的 CMake 3.31.6 和 VS2022 v143，从本地上游源码生成 DLL，不需要在生成期间下载依赖。VS 项目中的上游文件用于查看，真正编译由上游 CMake 目标 `OpenAL` 完成。

Engine 已导入 `BlueOpenAL.props` 并建立生成依赖；生成 Engine 时先生成 OpenAL。`LinkLibraryDependencies=false`，当前方案通过 `LoadLibraryExW/GetProcAddress` 调用 DLL，不把 OpenAL 实现静态合入 Engine。导入库保留供以后其他模块使用。

**本次仅直接修改了 OpenAL 的文件和工程配置。** Engine/Bridge 的音频业务代码在 `bridge-staging/delivery-20261111-audio` 的替换包中，需要按说明复制后才会调用 OpenAL。

部署时将相同位数的 `OpenAL32.dll` 放在 `Engine.dll` 旁边。当前生成使用 MSVC 运行库，目标电脑需具有相应 Visual C++ 运行库。没有自动复制到 `game` 目录。

原始资料：[OpenAL Soft](https://openal-soft.org/)、[固定版本源码](https://openal-soft.org/openal-releases/openal-soft-1.25.2.tar.bz2)。
