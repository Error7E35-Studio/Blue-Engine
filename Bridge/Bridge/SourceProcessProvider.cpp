// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

#ifdef _UNICODE
#undef _UNICODE
#endif

#ifdef UNICODE
#undef UNICODE
#endif

#if !defined(_MSC_VER) || !defined(_M_X64) || defined(_DEBUG)
#error Build SourceProcessProvider.cpp as Release Windows x64.
#endif

#ifndef COMPILER_MSVC
#define COMPILER_MSVC 1
#endif

#ifndef COMPILER_MSVC64
#define COMPILER_MSVC64 1
#endif

#ifndef PLATFORM_64BITS
#define PLATFORM_64BITS 1
#endif

#include "BridgeExport.h"
#include "BlueTier0Binding.h"

#include "vstdlib/iprocessutils.h"

extern "C" BLUE_BRIDGE_API uint32_t __cdecl
BlueBridge_RegisterSourceTestInterface(
    const char* version,
    void* object);

void BlueBridge_UnregisterSourceTestInterface(
    const char* version,
    void* object);

namespace
{
    HMODULE g_vstdlib = nullptr;
    IProcessUtils* g_process = nullptr;

    bool g_connected = false;
    bool g_initialized = false;
    bool g_registered = false;

    void Report(BlueTier0LogLevel level, const char* message)
    {
        BlueTier0Binding::Get().WriteText(
            level, "SourceProcess", message);
    }

    void ReleaseProvider()
    {
        if (g_registered)
        {
            BlueBridge_UnregisterSourceTestInterface(
                PROCESS_UTILS_INTERFACE_VERSION,
                g_process);

            g_registered = false;
        }

        if (g_initialized)
        {
            g_initialized = false;
            g_process->Shutdown();
        }

        if (g_connected)
        {
            g_connected = false;
            g_process->Disconnect();
        }

        g_process = nullptr;

        if (g_vstdlib)
        {
            FreeLibrary(g_vstdlib);
            g_vstdlib = nullptr;
        }
    }
}

// 初始化和关闭均由宿主线程串行调用。
// Initialize and shut down serially on the host thread.
bool BlueBridge_InitializeProcessProvider(
    CreateInterfaceFn hostFactory)
{
    if (g_registered)
        return true;

    if (!hostFactory)
        return false;

    try
    {
        // 保留已加载依赖的模块引用。
        // Retain the already-loaded dependency.
        if (!GetModuleHandleExW(
            0, L"vstdlib.dll", &g_vstdlib))
        {
            Report(
                BlueTier0LogLevel::Warning,
                "Loaded vstdlib.dll was not found.");

            return false;
        }

        const auto factory =
            reinterpret_cast<CreateInterfaceFn>(
                GetProcAddress(g_vstdlib, "CreateInterface"));

        if (!factory)
        {
            Report(
                BlueTier0LogLevel::Warning,
                "vstdlib CreateInterface export is missing.");

            ReleaseProvider();
            return false;
        }

        int result = 1;

        g_process = static_cast<IProcessUtils*>(
            factory(PROCESS_UTILS_INTERFACE_VERSION, &result));

        if (!g_process || result != 0)
        {
            Report(
                BlueTier0LogLevel::Warning,
                "VProcessUtils001 is unavailable.");

            ReleaseProvider();
            return false;
        }

        if (!g_process->Connect(hostFactory))
        {
            Report(
                BlueTier0LogLevel::Warning,
                "IProcessUtils::Connect failed.");

            ReleaseProvider();
            return false;
        }

        g_connected = true;

        if (g_process->Init() != INIT_OK)
        {
            Report(
                BlueTier0LogLevel::Warning,
                "IProcessUtils::Init failed.");

            ReleaseProvider();
            return false;
        }

        g_initialized = true;

        if (BlueBridge_RegisterSourceTestInterface(
            PROCESS_UTILS_INTERFACE_VERSION,
            g_process) != 1u)
        {
            Report(
                BlueTier0LogLevel::Warning,
                "Unable to register VProcessUtils001.");

            ReleaseProvider();
            return false;
        }

        g_registered = true;

        Report(
            BlueTier0LogLevel::Info,
            "VProcessUtils001 initialized and registered.");

        return true;
    }
    catch (...)
    {
        BlueTier0Binding::Fail(
            "Exception while initializing the process provider.");
    }
}

// 必须在使用该服务的游戏模块关闭后调用。
// Shut down after game modules have stopped using this service.
void BlueBridge_ShutdownProcessProvider()
{
    if (!g_vstdlib)
        return;

    try
    {
        ReleaseProvider();
    }
    catch (...)
    {
        BlueTier0Binding::Fail(
            "Exception while shutting down the process provider.");
    }
}