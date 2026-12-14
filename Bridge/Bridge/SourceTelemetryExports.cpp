// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

#include "BridgeExport.h"

#include <cstddef>
#include <cstdint>

// 对应本地 SDK 的 TelemetryData 布局。
// Matches the local SDK TelemetryData layout.
//
// 当前没有 RAD Telemetry 会话，所有上下文保持为空。
// There are no RAD Telemetry sessions; all contexts remain null.
struct TelemetryData
{
    char* tmContext[32];
    float flRDTSCToMilliSeconds;
    uint32_t FrameCount;
    char ServerAddress[128];
    int playbacktick;
    uint32_t DemoTickStart;
    uint32_t DemoTickEnd;
    uint32_t Level;
};

#if !defined(_M_X64)
#error This Telemetry compatibility state requires Windows x64.
#endif

static_assert(sizeof(TelemetryData) == 408);
static_assert(offsetof(TelemetryData, flRDTSCToMilliSeconds) == 256);
static_assert(offsetof(TelemetryData, ServerAddress) == 264);
static_assert(offsetof(TelemetryData, Level) == 404);

extern "C"
{
    BLUE_BRIDGE_API TelemetryData g_Telemetry{};

    // 由 SourceClockExports.cpp 定义。
    // Defined in SourceClockExports.cpp.
    extern double g_ClockSpeedMillisecondsMultiplier;
}

void BlueBridge_InitializeTelemetry()
{
    // 只设置换算比例；不伪造有效采集上下文。
    // Set the conversion factor without inventing capture contexts.
    g_Telemetry.flRDTSCToMilliSeconds =
        static_cast<float>(g_ClockSpeedMillisecondsMultiplier);
}