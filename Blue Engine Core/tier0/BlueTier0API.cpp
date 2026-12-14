// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#include "BlueTier0API.h"
#include "include/Log.h"
#include "include/OS.h"
#include "RuntimeServices.h"

#if defined(_M_IX86) && !defined(BLUE_TIER0_STATIC)
#pragma comment(linker, "/EXPORT:BlueTier0_GetAPI=_BlueTier0_GetAPI")
#endif

namespace
{
    void __cdecl WriteText(BlueTier0LogLevel level, const char* entry, const char* text)
    {
        Blue::Log::Level severity = Blue::Log::Level::Info;
        switch (level)
        {
        case BlueTier0LogLevel::Debug: severity = Blue::Log::Level::Debug; break;
        case BlueTier0LogLevel::Info: severity = Blue::Log::Level::Info; break;
        case BlueTier0LogLevel::Warning: severity = Blue::Log::Level::Warning; break;
        case BlueTier0LogLevel::Error: severity = Blue::Log::Level::Error; break;
        case BlueTier0LogLevel::Fatal: severity = Blue::Log::Level::Fatal; break;
        default: break;
        }
        // 只借用文本，不跨模块传递 va_list 或 STL 所有权。
        // Borrow text only; do not transfer va_list or STL ownership across modules.
        Blue::Log::Write(severity, "Bridge", nullptr, 0, entry, "%s", text ? text : "");
    }
    uint32_t __cdecl ThreadId() { return Blue::HAL::ThreadId(); }
    void __cdecl SleepMilliseconds(uint32_t ms) { Blue::HAL::SleepMilliseconds(ms); }
    uint32_t __cdecl IsDebuggerAttached() { return Blue::HAL::IsDebuggerAttached() ? 1u : 0u; }
    double __cdecl ElapsedSeconds() { return Blue::Runtime::ElapsedSeconds(); }
    uint32_t __cdecl ElapsedMilliseconds() { return Blue::Runtime::ElapsedMilliseconds(); }
    void __cdecl TerminateProcess(int code) { Blue::Runtime::TerminateProcess(code); }

    const BlueTier0API g_api {
        static_cast<uint32_t>(sizeof(BlueTier0API)), 1u,
        &WriteText, &ThreadId, &SleepMilliseconds, &IsDebuggerAttached,
        &ElapsedSeconds, &ElapsedMilliseconds, &TerminateProcess
    };
}

// 通用 Blue 服务查询入口，不承担 Source 兼容逻辑。
// Generic Blue service discovery; Source adaptation remains in Bridge.
extern "C" BLUE_TIER0_API const BlueTier0API* __cdecl BlueTier0_GetAPI(
    uint32_t version, uint32_t size)
{
    return version == g_api.version && size == g_api.size ? &g_api : nullptr;
}
