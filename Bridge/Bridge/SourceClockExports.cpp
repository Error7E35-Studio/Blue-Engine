// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

#include "BridgeExport.h"
#include "BlueTier0Binding.h"

#include "../../Blue Engine Core/tier0/BlueClockAPI.h"

#include <cstdint>
#include <cstdio>
#include <mutex>

#if !defined(_M_X64)
#error This Source clock adapter currently requires Windows x64.
#endif

// Source fasttimer.h 使用的全局变量。
// Globals consumed by Source fasttimer.h.
//
// 必须在加载游戏模块前完成初始化。
// Initialize them before loading game modules.
extern "C"
{
    BLUE_BRIDGE_API uint64_t g_ClockSpeed = 0;

    BLUE_BRIDGE_API double
        g_ClockSpeedMicrosecondsMultiplier = 0.0;

    BLUE_BRIDGE_API double
        g_ClockSpeedMillisecondsMultiplier = 0.0;

    BLUE_BRIDGE_API double
        g_ClockSpeedSecondsMultiplier = 0.0;
}

namespace
{
    std::once_flag g_clockOnce;
    bool g_clockReady = false;

    bool ReportFailure(const char* message)
    {
        BlueTier0Binding::Get().WriteText(
            BlueTier0LogLevel::Error,
            "SourceClock",
            message);

        return false;
    }

    bool InitializeClock()
    {
        HMODULE module = nullptr;

        if (!GetModuleHandleExW(0, L"tier0.dll", &module))
            return ReportFailure("Blue tier0.dll is not loaded.");

        const auto query = reinterpret_cast<BlueClockGetAPIFn>(
            GetProcAddress(module, "BlueClock_GetAPI"));

        if (!query)
        {
            FreeLibrary(module);
            return ReportFailure("BlueClock_GetAPI is missing.");
        }

        const BlueClockAPI* api = query(
            1u,
            static_cast<uint32_t>(sizeof(BlueClockAPI)));

        if (!api ||
            api->version != 1u ||
            api->size != sizeof(BlueClockAPI) ||
            !api->GetFrequency ||
            !api->ReadCycles)
        {
            FreeLibrary(module);
            return ReportFailure("Blue clock API is incompatible.");
        }

        uint64_t frequency = 0;

        const bool valid =
            api->GetFrequency(&frequency) != 0 &&
            frequency != 0;

        // 本适配器只保存换算结果，不保留函数表。
        // Retain conversion values only, not the function table.
        FreeLibrary(module);

        if (!valid)
        {
            return ReportFailure(
                "Unable to determine a stable TSC frequency.");
        }

        g_ClockSpeed = frequency;

        const double cyclesPerSecond =
            static_cast<double>(frequency);

        g_ClockSpeedMicrosecondsMultiplier =
            1000000.0 / cyclesPerSecond;

        g_ClockSpeedMillisecondsMultiplier =
            1000.0 / cyclesPerSecond;

        g_ClockSpeedSecondsMultiplier =
            1.0 / cyclesPerSecond;

        char message[192]{};

        snprintf(
            message,
            sizeof(message),
            "Source cycle timer initialized: TSC=%llu ticks/second.",
            static_cast<unsigned long long>(frequency));

        BlueTier0Binding::Get().WriteText(
            BlueTier0LogLevel::Info,
            "SourceClock",
            message);

        return true;
    }
}

// Bridge 内部初始化入口。
// Internal Bridge initialization entry point.
bool BlueBridge_InitializeClock()
{
    std::call_once(g_clockOnce, []()
        {
            g_clockReady = InitializeClock();
        });

    return g_clockReady;
}

// 只适配 SDK 的静态成员函数，不引入 fasttimer.h 的整类导出。
// Adapt the SDK static entry point without exporting unrelated SDK classes.
class CClockSpeedInit
{
public:
    static BLUE_BRIDGE_API void Init();
};

void CClockSpeedInit::Init()
{
    if (!BlueBridge_InitializeClock())
    {
        BlueTier0Binding::Fail(
            "Source clock initialization failed.");
    }
}