// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

#include "SourceGameHostBinding.h"
namespace
{
    BlueGameHost g_host = 0;
    uint32_t g_capacity = 0;
    uint32_t g_thread = 0;
}
bool BlueBridge_InitializeGameHost(uint32_t maxClients)
{
    if (g_host) return g_capacity == maxClients && g_thread == BlueTier0Binding::Get().ThreadId();
    // DLL 尚未开始初始化时，旧 Engine 可明确报告版本问题并返回失败。
    // Diagnose an outdated Engine before attempting either game DLL's initialization.
    HMODULE engine = GetModuleHandleW(L"Engine.dll");
    const auto query = engine ? reinterpret_cast<BlueGameHostGetAPIFn>(
        GetProcAddress(engine, "BlueEngine_GetGameHostAPI")) : nullptr;
    if (!query || !BlueGameHostBinding::Compatible(query(1, sizeof(BlueGameHostAPI))))
    {
        BlueTier0Binding::Get().WriteText(BlueTier0LogLevel::Error, "SourceGameHost",
            "Engine.dll has no compatible BlueEngine_GetGameHostAPI v1; rebuild and deploy Engine first.");
        return false;
    }
    BlueGameHost pending = 0;
    const auto status = BlueGameHostBinding::Get().Create(maxClients, &pending);
    if (status != BlueEntityResult::Ok || !pending) return false;
    g_host = pending; g_capacity = maxClients; g_thread = BlueTier0Binding::Get().ThreadId();
    BlueTier0Binding::Get().WriteText(BlueTier0LogLevel::Info, "SourceGameHost",
        "Engine game-host state initialized; no clients are registered before a real connection is accepted.");
    return true;
}
void BlueBridge_ShutdownGameHost()
{
    if (!g_host) return;
    if (g_thread != BlueTier0Binding::Get().ThreadId())
        BlueTier0Binding::Fail("Shut down the Source game-host adapter on its lifecycle thread.");
    const auto status = BlueGameHostBinding::Get().Destroy(g_host);
    if (status != BlueEntityResult::Ok && status != BlueEntityResult::InvalidHandle)
        BlueTier0Binding::Fail("Unable to destroy the Engine game-host context.");
    g_host = 0; g_capacity = 0; g_thread = 0;
}
BlueGameHost BlueBridge_GetGameHost()
{
    if (g_host && g_thread != BlueTier0Binding::Get().ThreadId())
        BlueTier0Binding::Fail("Source game-host ABI queries require the lifecycle thread.");
    return g_host;
}
