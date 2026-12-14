// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

#ifdef _UNICODE
#undef _UNICODE
#endif

#ifdef UNICODE
#undef UNICODE
#endif

#if !defined(_MSC_VER) || !defined(_M_X64) || defined(_DEBUG)
#error Build SourceRandomProvider.cpp as Release Windows x64.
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

#include "vstdlib/random.h"

extern "C" BLUE_BRIDGE_API uint32_t __cdecl
BlueBridge_RegisterSourceTestInterface(
    const char* version,
    void* object);

void BlueBridge_UnregisterSourceTestInterface(
    const char* version,
    void* object);

namespace
{
    constexpr const char* kInterfaceVersion = "VEngineRandom001";

    using RandomSeedFn = void(__cdecl*)(int);
    using RandomFloatFn = float(__cdecl*)(float, float);
    using RandomIntFn = int(__cdecl*)(int, int);
    using RandomFloatExpFn = float(__cdecl*)(float, float, float);

    HMODULE g_vstdlib = nullptr;
    RandomSeedFn g_seed = nullptr;
    RandomFloatFn g_float = nullptr;
    RandomIntFn g_int = nullptr;
    RandomFloatExpFn g_floatExp = nullptr;

    bool g_registered = false;

    void Report(BlueTier0LogLevel level, const char* text)
    {
        BlueTier0Binding::Get().WriteText(
            level, "SourceRandom", text);
    }

    // 接口与 vstdlib 的直接随机调用共用同一套状态。
    // Interface calls share state with direct vstdlib random calls.
    class RandomAdapter final : public IUniformRandomStream
    {
    public:
        void SetSeed(int seed) override
        {
            if (!g_seed)
                BlueTier0Binding::Fail(
                    "Random provider is not initialized.");

            g_seed(seed);
        }

        float RandomFloat(float minimum, float maximum) override
        {
            if (!g_float)
                BlueTier0Binding::Fail(
                    "Random provider is not initialized.");

            return g_float(minimum, maximum);
        }

        int RandomInt(int minimum, int maximum) override
        {
            if (!g_int)
                BlueTier0Binding::Fail(
                    "Random provider is not initialized.");

            return g_int(minimum, maximum);
        }

        float RandomFloatExp(
            float minimum,
            float maximum,
            float exponent) override
        {
            if (!g_floatExp)
                BlueTier0Binding::Fail(
                    "Random provider is not initialized.");

            return g_floatExp(minimum, maximum, exponent);
        }
    };

    RandomAdapter g_adapter;

    void ReleaseProvider()
    {
        if (g_registered)
        {
            BlueBridge_UnregisterSourceTestInterface(
                kInterfaceVersion, &g_adapter);

            g_registered = false;
        }

        g_seed = nullptr;
        g_float = nullptr;
        g_int = nullptr;
        g_floatExp = nullptr;

        if (g_vstdlib)
        {
            FreeLibrary(g_vstdlib);
            g_vstdlib = nullptr;
        }
    }
}

// 必须在 Client/Server 初始化前，由宿主线程调用。
// Call on the host thread before Client/Server initialization.
bool BlueBridge_InitializeRandomProvider()
{
    if (g_registered)
        return true;

    // 只使用已经加载的游戏依赖，不搜索其他 vstdlib 副本。
    // Use the already-loaded dependency, not another vstdlib copy.
    if (!GetModuleHandleExW(
        0, L"vstdlib.dll", &g_vstdlib))
    {
        Report(
            BlueTier0LogLevel::Error,
            "Loaded vstdlib.dll was not found.");

        return false;
    }

    g_seed = reinterpret_cast<RandomSeedFn>(
        GetProcAddress(g_vstdlib, "RandomSeed"));

    g_float = reinterpret_cast<RandomFloatFn>(
        GetProcAddress(g_vstdlib, "RandomFloat"));

    g_int = reinterpret_cast<RandomIntFn>(
        GetProcAddress(g_vstdlib, "RandomInt"));

    g_floatExp = reinterpret_cast<RandomFloatExpFn>(
        GetProcAddress(g_vstdlib, "RandomFloatExp"));

    if (!g_seed || !g_float || !g_int || !g_floatExp)
    {
        Report(
            BlueTier0LogLevel::Error,
            "vstdlib is missing a required random export.");

        ReleaseProvider();
        return false;
    }

    // 不在初始化时重设随机种子。
    // Do not unexpectedly reset the shared random seed.
    if (BlueBridge_RegisterSourceTestInterface(
        kInterfaceVersion, &g_adapter) != 1u)
    {
        Report(
            BlueTier0LogLevel::Error,
            "Unable to register VEngineRandom001.");

        ReleaseProvider();
        return false;
    }

    g_registered = true;

    Report(
        BlueTier0LogLevel::Info,
        "VEngineRandom001 registered; "
        "sharing the native vstdlib random stream.");

    return true;
}

// 游戏线程必须已经停止，Client/Server 已关闭并卸载。
// Game threads must be stopped and game DLLs unloaded first.
void BlueBridge_ShutdownRandomProvider()
{
    ReleaseProvider();
}