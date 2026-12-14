// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#include "BlueTraceAPI.h"
#include "include/Platform.h"
#include <Windows.h>
#include <winmeta.h>
#include <TraceLoggingProvider.h>
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#ifndef NOMINMAX
#define NOMINMAX
#endif
#pragma comment(lib, "Advapi32.lib")

// Blue 独立的 ETW provider。
// Blue's independent ETW provider.
TRACELOGGING_DEFINE_PROVIDER(
    g_blueTraceProvider,
    "Blue.Engine.Runtime",
    (0x673b039a, 0x4c22, 0x4a51,
        0xa5, 0xc0, 0x23, 0x5c, 0xc7, 0x18, 0x90, 0x6e));

namespace
{
    class TraceProviderLifetime
    {
    public:
        TraceProviderLifetime()
        {
            LARGE_INTEGER frequency{};

            if (QueryPerformanceFrequency(&frequency))
                m_frequency = frequency.QuadPart;

            const ULONG status =
                TraceLoggingRegister(g_blueTraceProvider);

            m_registered = status == ERROR_SUCCESS;

            if (!m_registered)
            {
                OutputDebugStringA(
                    "[BlueTrace] ETW provider registration failed.\n");
            }
        }

        ~TraceProviderLifetime()
        {
            if (m_registered)
                TraceLoggingUnregister(g_blueTraceProvider);
        }

        bool Registered() const
        {
            return m_registered;
        }

        int64_t Frequency() const
        {
            return m_frequency;
        }

        TraceProviderLifetime(const TraceProviderLifetime&) = delete;
        TraceProviderLifetime& operator=(
            const TraceProviderLifetime&) = delete;

    private:
        bool m_registered = false;
        int64_t m_frequency = 0;
    };

    TraceProviderLifetime& Provider()
    {
        // 第一次使用时注册；避免主动在 DllMain 中初始化。
        // Register on first use, not proactively from DllMain.
        static TraceProviderLifetime provider;
        return provider;
    }

    int64_t Timestamp()
    {
        LARGE_INTEGER counter{};

        if (!QueryPerformanceCounter(&counter))
            return 0;

        return counter.QuadPart;
    }

    int64_t __cdecl Begin(const char* name)
    {
        auto& provider = Provider();
        const int64_t timestamp = Timestamp();

        if (provider.Registered() &&
            TraceLoggingProviderEnabled(
                g_blueTraceProvider,
                WINEVENT_LEVEL_VERBOSE,
                0))
        {
            TraceLoggingWrite(
                g_blueTraceProvider,
                "ScopeBegin",
                TraceLoggingLevel(WINEVENT_LEVEL_VERBOSE),
                TraceLoggingString(name ? name : "", "Name"),
                TraceLoggingInt64(timestamp, "StartQpc"),
                TraceLoggingInt64(provider.Frequency(), "QpcFrequency"));
        }

        // 即使没有 ETW 采集会话，也返回真实时间戳。
        // Return a real timestamp even without an active ETW session.
        return timestamp;
    }

    int64_t __cdecl End(const char* name, int64_t start)
    {
        auto& provider = Provider();
        const int64_t timestamp = Timestamp();

        const bool valid =
            start > 0 &&
            timestamp >= start &&
            provider.Frequency() > 0;

        const double milliseconds = valid
            ? static_cast<double>(timestamp - start) * 1000.0 /
            static_cast<double>(provider.Frequency())
            : 0.0;

        if (provider.Registered() &&
            TraceLoggingProviderEnabled(
                g_blueTraceProvider,
                WINEVENT_LEVEL_VERBOSE,
                0))
        {
            TraceLoggingWrite(
                g_blueTraceProvider,
                "ScopeEnd",
                TraceLoggingLevel(WINEVENT_LEVEL_VERBOSE),
                TraceLoggingString(name ? name : "", "Name"),
                TraceLoggingInt64(start, "StartQpc"),
                TraceLoggingInt64(timestamp, "EndQpc"),
                TraceLoggingInt64(provider.Frequency(), "QpcFrequency"),
                TraceLoggingBool(valid, "ValidDuration"),
                TraceLoggingFloat64(milliseconds, "DurationMs"));
        } // 结束 ETW 条件分支。
          // End the conditional ETW block.

        return timestamp;
    } // 结束 End 函数。
      // End the End function.

    const BlueTraceAPI g_api
    {
        static_cast<uint32_t>(sizeof(BlueTraceAPI)),
        1u,
        &Begin,
        &End
    };
}

#if defined(_M_IX86) && !defined(BLUE_TIER0_STATIC)
#pragma comment(linker, "/EXPORT:BlueTrace_GetAPI=_BlueTrace_GetAPI")
#endif

extern "C" BLUE_TIER0_API
const BlueTraceAPI* __cdecl BlueTrace_GetAPI(
    uint32_t version,
    uint32_t size)
{
    if (version != 1u || size != sizeof(BlueTraceAPI))
        return nullptr;

    return &g_api;
}