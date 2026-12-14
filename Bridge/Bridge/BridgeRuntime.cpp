// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

#include "BridgeExport.h"
#include "BlueTier0Binding.h"
#include "BridgeCrashCapture.h"
#include "SourceGameConsole.h"

#include <cstdint>
#include <mutex>

extern "C" BLUE_BRIDGE_API uint32_t __cdecl
BlueBridge_ClearWorldBrushVolumes();

// 实现在 SourceGameModules.cpp。
// Implemented in SourceGameModules.cpp.
extern "C" BLUE_BRIDGE_API void __cdecl
BlueBridge_UnloadGameModules();

// 实现在 SourceSyncExports.cpp。
// Implemented in SourceSyncExports.cpp.
void BlueBridge_RegisterMainThread();
void BlueBridge_ResetMainThread();

// 实现在 SourceClockExports.cpp。
// Implemented in SourceClockExports.cpp.
bool BlueBridge_InitializeClock();
// 实现在 SourceVProfExports.cpp 和 SourceTelemetryExports.cpp。
// Implemented by the profiling compatibility adapters.
void BlueBridge_InitializeVProf();
void BlueBridge_InitializeTelemetry();

#if defined(_M_IX86) && !defined(BLUE_BRIDGE_STATIC)
#pragma comment(linker, "/EXPORT:BlueBridge_Initialize=_BlueBridge_Initialize")
#pragma comment(linker, "/EXPORT:BlueBridge_Shutdown=_BlueBridge_Shutdown")
#endif

namespace
{
    std::mutex g_runtimeMutex;
    bool g_runtimeInitialized = false;
}

// 初始化桥接基础服务，不创建窗口，也不重新初始化 Engine。
// Initialize bridge services without creating a window or reinitializing Engine.
extern "C" BLUE_BRIDGE_API uint32_t __cdecl BlueBridge_Initialize()
{
    std::lock_guard<std::mutex> lock(g_runtimeMutex);

    if (g_runtimeInitialized)
        return 1;

    // 提前检查接口，旧 tier0.dll 应产生可诊断的初始化失败。
    // Reject an outdated tier0.dll before using the binding.
    HMODULE tier0 = GetModuleHandleW(L"tier0.dll");

    if (!tier0)
    {
        OutputDebugStringA(
            "[Bridge] Blue tier0.dll is not loaded.\n");
        return 0;
    }

    const auto query = reinterpret_cast<BlueTier0GetAPIFn>(
        GetProcAddress(tier0, "BlueTier0_GetAPI"));

    if (!query)
    {
        OutputDebugStringA(
            "[Bridge] BlueTier0_GetAPI is missing.\n");
        return 0;
    }

    const BlueTier0API* api = query(
        1u,
        static_cast<uint32_t>(sizeof(BlueTier0API)));

    if (!api ||
        api->version != 1u ||
        api->size != sizeof(BlueTier0API) ||
        !api->WriteText ||
        !api->ThreadId ||
        !api->SleepMilliseconds ||
        !api->IsDebuggerAttached ||
        !api->ElapsedSeconds ||
        !api->ElapsedMilliseconds ||
        !api->TerminateProcess)
    {
        OutputDebugStringA(
            "[Bridge] Blue tier0 API is incompatible.\n");
        return 0;
    }

    // 先初始化周期计时，避免游戏 DLL 的静态初始化读取零频率。
    // Initialize cycle timing before game DLL static initialization.
    if (!BlueBridge_InitializeClock())
    {
        OutputDebugStringA(
            "[Bridge] Source clock initialization failed.\n");
        return 0;
    }

    // 在加载游戏 DLL 前，把 Launcher 当前线程登记为主线程。
    // Register the current Launcher thread before loading game DLLs.
    BlueBridge_RegisterMainThread();

    // Bridge 使用静态 CRT，Engine 的 terminate 处理器覆盖不到这里；
    // 必须在任何游戏 DLL 调用之前安装自己的捕获。
    // Bridge links the static CRT, so Engine's terminate handler cannot cover
    // it; install the Bridge-side capture before any game DLL call.
    BlueSource::Crash::Install();

    if (!BlueBridge_StartConsoleLog())
        BlueTier0Binding::Get().WriteText(BlueTier0LogLevel::Warning,
            "GameConsole", "Engine log subscription unavailable; update Blue tier0.dll.");

    // 时钟已初始化，现在登记 profiler 线程并设置 Telemetry 换算比例。
    // The clock is initialized; register the profiler thread and conversion.
    BlueBridge_InitializeVProf();
    BlueBridge_InitializeTelemetry();

    // 获取带模块引用保护的函数表，与 Source 兼容入口共用。
    // Use the retained binding shared with Source compatibility entry points.
    BlueTier0Binding::Get().WriteText(
        BlueTier0LogLevel::Info,
        "BlueBridge_Initialize",
        "Bridge runtime initialized; Blue tier0 API connected.");

    g_runtimeInitialized = true;
    return 1;
}

// 只关闭本入口管理的基础服务，不关闭 Launcher 拥有的 Engine。
// Shut down these services only; Engine remains owned by Launcher.
extern "C" BLUE_BRIDGE_API void __cdecl BlueBridge_Shutdown()
{
    std::lock_guard<std::mutex> lock(g_runtimeMutex);

    if (!g_runtimeInitialized)
        return;

    // 先释放 Client/Server，再关闭桥接基础服务。
    // Release Client/Server before shutting down bridge services.
    BlueBridge_UnloadGameModules();
    // 游戏模块停止使用世界查询后，再清理 Core 静态体积。
    // Clear world volumes after game modules stop using them.
    if (BlueBridge_ClearWorldBrushVolumes() != 1u)
    {
        BlueTier0Binding::Get().WriteText(
            BlueTier0LogLevel::Error,
            "BlueBridge_Shutdown",
            "Unable to clear Core world brush volumes.");
    }

    // 游戏模块卸载完成后，再清除主线程登记。
    // Clear main-thread registration after unloading game modules.
    BlueBridge_ResetMainThread();

    BlueTier0Binding::Get().WriteText(
        BlueTier0LogLevel::Info,
        "BlueBridge_Shutdown",
        "Bridge runtime shutdown.");

    BlueBridge_StopConsoleLog();
    g_runtimeInitialized = false;
}