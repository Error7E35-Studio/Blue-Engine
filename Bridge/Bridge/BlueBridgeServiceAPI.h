// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once
#include "BridgeExport.h"
#include <cstdint>

// 此头文件供 Bridge/Launcher 的插件加载器使用；Engine 不需要包含它。
// This is for the Bridge/Launcher plugin loader; Engine does not include it.
// callbacks 必须来自本地 SDK 的 ISERVERPLUGINCALLBACKS003，module 为其实际 HMODULE。
// callbacks must implement this SDK's ISERVERPLUGINCALLBACKS003; module is its actual HMODULE.
// 回调前后成对 Enter/Leave；对象销毁前必须成功 Unregister。失败不允许强行卸载。
// Pair Enter/Leave around callbacks; unregister successfully before destroying/unloading the object.
extern "C"
{
    BLUE_BRIDGE_API uint64_t __cdecl BlueBridge_RegisterServerPlugin(void *callbacks, void *module);
    BLUE_BRIDGE_API uint32_t __cdecl BlueBridge_UnregisterServerPlugin(uint64_t owner);
    BLUE_BRIDGE_API uint32_t __cdecl BlueBridge_EnterServerPlugin(uint64_t owner);
    BLUE_BRIDGE_API uint32_t __cdecl BlueBridge_LeaveServerPlugin(uint64_t owner);
    BLUE_BRIDGE_API uint64_t __cdecl BlueBridge_GetServerExtensionContext();

    // 取得原生统计上下文并不启用统计；宿主必须另行显式配置原生 API。
    // Access does not enable tracking; the host must explicitly configure the native stats API.
    BLUE_BRIDGE_API uint64_t __cdecl BlueBridge_GetStatsContext();

    // 使用 Engine 的 BlueLifecycleAPI 订阅工具生命周期；默认未启用工具模式。
    // Subscribe through Engine BlueLifecycleAPI; tool mode is disabled by default.
    BLUE_BRIDGE_API uint64_t __cdecl BlueBridge_GetServerToolContext();
    // 此句柄属于 Engine 的 BlueClientToolsAPI，不是 SDK 工具对象。
    // This handle belongs to Engine's BlueClientToolsAPI, not an SDK tool object.
    BLUE_BRIDGE_API uint64_t __cdecl BlueBridge_GetClientToolContext();
}
