// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

#ifdef _UNICODE
#undef _UNICODE
#endif

#ifdef UNICODE
#undef UNICODE
#endif

#if !defined(_MSC_VER) || !defined(_M_X64) || defined(_DEBUG)
#error Build SourceCvarProvider.cpp as Release Windows x64.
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
#include "SourceGameConsole.h"

#include <cstring>

#include "tier0/platform.h"
#include "icvar.h"

// 在 SourceInitTest.cpp 中实现。
// Implemented in SourceInitTest.cpp.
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
    ICvar* g_cvar = nullptr;
    CreateInterfaceFn g_hostFactory = nullptr;

    bool g_connected = false;
    bool g_initialized = false;
    bool g_displayInstalled = false;
    bool g_registered = false;

    void Report(BlueTier0LogLevel level, const char* text)
    {
        BlueTier0Binding::Get().WriteText(
            level,
            "SourceCvar",
            text ? text : "");
    }

    // Source 控制台文本转发到 Blue 日志。
    // Forward Source console text to Blue logging.
    class ConsoleDisplay final : public IConsoleDisplayFunc
    {
    public:
        void ColorPrint(const Color&, const char* message) override
        {
            // 当前日志接口不携带颜色，仅保留文本。
            // The current log API preserves text, not console colors.
            BlueBridge_RecordConsoleOutput(BlueTier0LogLevel::Info, message);
        }

        void Print(const char* message) override
        {
            BlueBridge_RecordConsoleOutput(BlueTier0LogLevel::Info, message);
        }

        void DPrint(const char* message) override
        {
            BlueBridge_RecordConsoleOutput(BlueTier0LogLevel::Debug, message);
        }
    };

    ConsoleDisplay g_display;

    void* __cdecl ProviderFactory(
        const char* name,
        int* returnCode)
    {
        if (name &&
            std::strcmp(name, CVAR_INTERFACE_VERSION) == 0 &&
            g_cvar)
        {
            if (returnCode)
                *returnCode = 0;

            return g_cvar;
        }

        if (g_hostFactory)
            return g_hostFactory(name, returnCode);

        if (returnCode)
            *returnCode = 1;

        return nullptr;
    }

    void ReleaseProvider()
    {
        if (g_registered)
        {
            BlueBridge_UnregisterSourceTestInterface(
                CVAR_INTERFACE_VERSION, g_cvar);

            g_registered = false;
        }

        // Shutdown 期间仍保留日志接收器。
        // Keep the display receiver alive during shutdown.
        if (g_initialized)
        {
            g_initialized = false;
            g_cvar->Shutdown();
        }

        if (g_displayInstalled)
        {
            g_displayInstalled = false;
            g_cvar->RemoveConsoleDisplayFunc(&g_display);
        }

        if (g_connected)
        {
            g_connected = false;
            g_cvar->Disconnect();
        }

        g_cvar = nullptr;
        g_hostFactory = nullptr;

        if (g_vstdlib)
        {
            FreeLibrary(g_vstdlib);
            g_vstdlib = nullptr;
        }
    }
}

// 在游戏 DLL Init 之前调用。
// 所有生命周期操作由 Launcher 所在线程串行执行。
// Call before game DLL initialization, on the host lifecycle thread.
bool BlueBridge_InitializeCvarProvider(
    CreateInterfaceFn hostFactory)
{
    if (g_registered)
        return true;

    if (!hostFactory)
        return false;

    try
    {
        // 只取得已由游戏依赖链加载的模块，不额外搜索其他目录。
        // Retain the already-loaded dependency instead of searching for a DLL.
        if (!GetModuleHandleExW(
            0, L"vstdlib.dll", &g_vstdlib))
        {
            Report(
                BlueTier0LogLevel::Error,
                "Loaded vstdlib.dll was not found.");
            return false;
        }

        // SDK 声明：
        // CreateInterfaceFn VStdLib_GetICVarFactory();
        using GetCvarFactoryFn =
            CreateInterfaceFn(__cdecl*)();

        const auto getFactory =
            reinterpret_cast<GetCvarFactoryFn>(
                GetProcAddress(
                    g_vstdlib,
                    "VStdLib_GetICVarFactory"));

        if (!getFactory)
        {
            Report(
                BlueTier0LogLevel::Error,
                "vstdlib.dll is missing VStdLib_GetICVarFactory.");

            ReleaseProvider();
            return false;
        }

        const CreateInterfaceFn factory = getFactory();

        if (!factory)
        {
            Report(
                BlueTier0LogLevel::Error,
                "VStdLib_GetICVarFactory returned null.");

            ReleaseProvider();
            return false;
        }

        int result = 1;
        g_cvar = static_cast<ICvar*>(
            factory(CVAR_INTERFACE_VERSION, &result));

        if (!g_cvar || result != 0)
        {
            Report(
                BlueTier0LogLevel::Error,
                "vstdlib does not provide VEngineCvar004.");

            ReleaseProvider();
            return false;
        }

        g_hostFactory = hostFactory;

        Report(
            BlueTier0LogLevel::Info,
            "Connecting VEngineCvar004.");

        if (!g_cvar->Connect(&ProviderFactory))
        {
            Report(
                BlueTier0LogLevel::Error,
                "ICvar::Connect returned false.");

            ReleaseProvider();
            return false;
        }

        g_connected = true;

        if (g_cvar->Init() != INIT_OK)
        {
            Report(
                BlueTier0LogLevel::Error,
                "ICvar::Init failed.");

            ReleaseProvider();
            return false;
        }

        g_initialized = true;

        g_cvar->InstallConsoleDisplayFunc(&g_display);
        g_displayInstalled = true;

        if (BlueBridge_RegisterSourceTestInterface(
            CVAR_INTERFACE_VERSION, g_cvar) != 1u)
        {
            Report(
                BlueTier0LogLevel::Error,
                "Unable to register VEngineCvar004 in Bridge.");

            ReleaseProvider();
            return false;
        }

        g_registered = true;

        Report(
            BlueTier0LogLevel::Info,
            "VEngineCvar004 initialized and registered; "
            "console output connected to Blue logging.");

        return true;
    }
    catch (...)
    {
        // 异常意味着提供者可能处于未知状态，不执行猜测性回滚。
        // An exception may leave provider state unknown; do not guess rollback.
        BlueTier0Binding::Fail(
            "Exception while initializing the Cvar provider.");
    }
}

// 必须晚于 Client/Server 的 Shutdown 和 FreeLibrary。
// Run after game DLL shutdown and unloading.
void BlueBridge_ShutdownCvarProvider()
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
            "Exception while shutting down the Cvar provider.");
    }
}

// 只借用接口；调用方不得 Shutdown、Disconnect 或删除它。
// Borrowed interface; callers must not shut down or delete it.
ICvar* BlueBridge_GetCvarInterface()
{
    return g_registered && g_initialized
        ? g_cvar
        : nullptr;
}