// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#endif
#include "RuntimeServices.h"
#include "BlueCrashInternal.h"
#include "Log.h"

#include <chrono>
#include <cstdio>
#include <cstdlib>

namespace
{
    using RuntimeClock = std::chrono::steady_clock;

    // 不依赖 HAL 或日志的初始化顺序。
    // Does not depend on HAL or logger initialization order.
    const RuntimeClock::time_point g_runtimeStart = RuntimeClock::now();

    RuntimeClock::duration Elapsed()
    {
        return RuntimeClock::now() - g_runtimeStart;
    }
}

double Blue::Runtime::ElapsedSeconds()
{
    return std::chrono::duration<double>(Elapsed()).count();
}

uint32_t Blue::Runtime::ElapsedMilliseconds()
{
    const auto milliseconds =
        std::chrono::duration_cast<std::chrono::milliseconds>(
            Elapsed()).count();

    // 明确保留 32 位毫秒计数器的自然回绕行为。
    // Explicitly preserves natural wraparound of a 32-bit millisecond counter.
    return static_cast<uint32_t>(
        static_cast<uint64_t>(milliseconds));
}

[[noreturn]] void Blue::Runtime::TerminateProcess(int exitCode)
{
    Blue::Log::Flush();

#if defined(_WIN32)
    // The low-level runtime owns termination; no reverse dependency on Engine.
    if (exitCode != 0) {
        char note[64]{};
        std::snprintf(note,sizeof(note),"exit code %d",exitCode);
        BlueTier0Crash::ReportExternal("A Blue module requested a fatal process exit",note);
    }

    // 不走正常退出回调，避免致命错误后重新进入损坏的游戏状态。
    // Skips normal exit callbacks to avoid re-entering damaged game state.
    ::TerminateProcess(::GetCurrentProcess(), static_cast<unsigned int>(exitCode));
#endif
    std::_Exit(exitCode);
}