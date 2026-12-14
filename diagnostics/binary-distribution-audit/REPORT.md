# Windows 二进制再分发审核

2026-12-14。扫描 <SDK>\bin 与 C:\path\to\Blue Engine\rnu\Windows，包括其子目录。文件按后缀或 MZ 文件头识别，另将调试符号和备份纳入。使用 SHA-256 比对两目录及此前记录的本地 SDK 和引擎公共库。扫描没有运行这些程序。

| 目录 | 普通文件 | 审查记录数（含符号和备份） | 排除待授权 | 排除开发物 |
| --- | ---: | ---: | ---: | ---: |
| Documents/Windows/bin | 344 | 168 | 118 | 17 |
| rnu/Windows | 493 | 178 | 121 | 20 |

两个目录共享 140 个相同哈希，合计 198 个不同哈希。没有扫描到文件名含 LICENSE、LICENCE、COPYING 或 NOTICE 的文件。346 行逐文件决定、哈希和命中来源见 [files.csv](files.csv)。分类为发布准备意见，文件名候选和版本字段无法单独证明来源或书面授权。

## 当前包应排除的组件

- **RAD Bink 和 Miles**。两边的 `binkw32.dll` 显示 RAD Bink 1.99r，`Mss32.dll` 显示 RAD Miles 9.3a。连同 `mss*.asi` 和 `mss*.flt` 暂扣，当前没有 Blue Engine 获准使用的再分发授权。[RAD 授权页面](https://www.radgametools.com/sales.htm)
- **Autodesk FBX**。两边的 `libfbxsdk.dll` 显示 Autodesk 2020.0.1。暂扣直到能证实适用的发行协议允许随本产品分发这个 DLL。Autodesk 对 SDK 整体的再分发有限制，个别运行库需看相应 EULA。[Autodesk FBX 2020 说明](https://help.autodesk.com/cloudhelp/2020/ENU/FBX-Developer-Help/files/welcome_to_the_fbx_sdk/FBX_Developer_Help_welcome_to_the_fbx_sdk_what_is_autodesk_fbx_technology_html.html)
- **Valve 客户端与旧引擎部件**。`rnu/Windows/bin/steamclient64.dll` 与此前在 SDK 目录记录的副本相同。两边的 `MaterialSystem.dll` 也均与此前 SDK x64 副本相同，应按 Valve 文件处理。其他旧工具和 DLL 要逐件区分正式 SDK 可再分发内容、游戏依赖和自行编译的 SDK 修改版。Valve 允许满足 SDK 条件的再分发，也对 Source 游戏和 Mod 的运行时交付适用专门流程。[Valve SDK 许可](https://github.com/ValveSoftware/source-sdk-2013/blob/master/LICENSE) · [Valve 游戏与 Mod 分发说明](https://partner.steamgames.com/doc/sdk/uploading/distributing_source_engine)
- **额外工具及供应商库**。暂扣 `Hammer++`、`HLMV++`、`discord_game_sdk.dll`、Sixense、`p4lib.dll`、`telemetry32.dll`、部分语音提取插件及其他 CSV 中待授权的文件。具体版本和随附许可尚未配对。Discord Game SDK 与 Discord Social SDK 需按各自产品和版本查证。
- **调试或备份文件**。`*.pdb`、`*.bak` 和 `backup-*` 目录应从普通发布包剔除，避免把旧 DLL 和调试产物一起发出。地图自动保存、日志、配置和素材不在本次二进制许可核对范围内。

## 有合规分发路径的组件

- **Steam API**。`steam_api.dll`、`steam_api64.dll` 存在随应用交付的官方路径。需从项目适用的 Steamworks SDK 取得 `redistributable_bin` 正确版本。`rnu` 的 x64 副本命中此前的本地 SDK 哈希，Documents 的 x64 副本未命中该记录，不能互相代替。此路径针对 Steam API 文件。[Steamworks API 指南](https://partner.steamgames.com/doc/sdk/api)
- **Microsoft**。`xinput1_3.dll`、`msvcr71.dll`、`unicows.dll` 走对应官方再分发包或适用 SDK 交付方式。当前目录里的裸 DLL 暂不放行。[Microsoft DirectX 部署指南](https://learn.microsoft.com/en-us/windows/win32/dxtecharts/directx-setup-for-game-developers)
- **FFmpeg**。两边五个 `libav*` / `libswscale-5.dll` 与此前的本地 SDK 副本一致，均含 LGPL 2.1 或更新版的字符串。需要实际构建的许可文本、配置、对应源码及交付安排。二进制字符串仅供识别。[FFmpeg 官方说明](https://ffmpeg.org/legal.html)
- **OpenAL Soft 及宽松许可库**。Documents 的 `OpenAL32.dll` 版本字段为 1.25.2，rnu 本轮没有检出该文件。Documents 的副本尚未与当前构建输出匹配，先核认证明，再按对应 LGPL 路线交付。两个 `glfw3.dll` 都与 Blue Engine 公共库中记录的副本相同。GLFW、SDL2、curl、FreeType、HarfBuzz、libxml2、ICU、Fontconfig 等按各自版本与实际构建随附声明。DXVK、OpenVR、SASL 的文件身份和附属组件继续核对。
- **Blue Engine 模块**。`Engine.dll`、`Bridge.dll`、`tier0.dll`、`VPhysics-Jolt.dll`、`client.dll`、`server.dll` 等按实际产物审核。同名有多个来源，本次未能将这些发布目录副本与所查当前源码构建输出按哈希配对。拟发布物应使用能关联到构建和对应许可的产物。Bridge 按 Source SDK 衍生层处理。

两目录当前均不适合整包直接发布。CSV 中「排除待授权」包含证据不足的项。它表示发布候选暂扣，供应商或适用 SDK 授权核实后可重新判断。
