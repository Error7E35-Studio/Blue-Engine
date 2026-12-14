// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

// Source ABI 兼容入口。
// Source ABI compatibility entry points.
//
// 此文件只做参数与调用约定适配；实际服务由 Blue 提供。
// This file adapts arguments and calling conventions to Blue services.
//
// 不在这里包含 Source 的实现代码，也不链接 Valve 的 tier0.lib。
// Do not include Source implementations or link Valve's tier0.lib here.

#include "BridgeExport.h"
#include "BridgeCrashCapture.h"
#include "SourceGameConsole.h"
#include "BlueTier0Binding.h"
#include "../../Blue Engine Core/tier0/DebugPolicy.h"

#include <cstdlib>
#include <cstdarg>
#include <cstdint>
#include <cstdio>

#if !defined(_WIN32) || !defined(_MSC_VER)
#error This adapter currently targets Windows with the MSVC ABI.
#endif

#define BLUE_SOURCE_C_EXPORT extern "C" BLUE_BRIDGE_API
#define BLUE_SOURCE_CPP_EXPORT BLUE_BRIDGE_API
namespace
{
    // 文本出口：日志与原生控制台各取一份。
    // Text sink: Blue log plus the native console when it exists.
    void Emit(BlueTier0LogLevel severity, const char* entry, const char* text)
    {
        BlueTier0Binding::Get().WriteText(severity, entry, text);
        if (!BlueBridge_HasNativeConsoleLog())
            BlueBridge_QueueConsoleText(text);
    }

    // Source 的格式化参数直接交给 Blue 日志接口。
    // Forward Source formatting arguments to the Blue logger.
    void ForwardLog(
        BlueTier0LogLevel severity,
        const char* entry,
        const char* format,
        va_list arguments)
    {
        if (!format)
            return;

        // 在桥接内部完成格式化，DLL 边界只传递普通文本。
        // Format inside the bridge; only plain text crosses the DLL boundary.
        char text[4096]{};

        _vsnprintf_s(
            text,
            sizeof(text),
            _TRUNCATE,
            format,
            arguments);

        Emit(severity, entry, text);
    }

    void ForwardDeveloperLog(
        BlueTier0LogLevel severity,
        int sourceLevel,
        const char* entry,
        const char* format,
        va_list arguments)
    {
        // 当前开发版本保留全部 developer 输出，
        // 最终过滤由 Blue 日志级别控制。
        // Preserve developer output in this development build;
        // Blue's minimum log level performs final filtering.
        //
        // 这尚未实现 Source 的 SpewActivate 分组级别系统。
        // Source's SpewActivate group-level filtering is not implemented yet.
        (void)sourceLevel;

        ForwardLog(severity, entry, format, arguments);
    }
}

// -----------------------------------------------------------------------------
// 普通日志：Source C ABI -> Blue::Log。
// General logging: Source C ABI -> Blue::Log.
// -----------------------------------------------------------------------------

BLUE_SOURCE_C_EXPORT void __cdecl Msg(const char* format, ...)
{
    va_list arguments;
    va_start(arguments, format);
    ForwardLog(BlueTier0LogLevel::Info, "Msg", format, arguments);
    va_end(arguments);
}

BLUE_SOURCE_C_EXPORT void __cdecl Warning(const char* format, ...)
{
    va_list arguments;
    va_start(arguments, format);
    ForwardLog(BlueTier0LogLevel::Warning, "Warning", format, arguments);
    va_end(arguments);
}

BLUE_SOURCE_C_EXPORT void __cdecl Log(const char* format, ...)
{
    va_list arguments;
    va_start(arguments, format);
    ForwardLog(BlueTier0LogLevel::Info, "Log", format, arguments);
    va_end(arguments);
}

BLUE_SOURCE_C_EXPORT void __cdecl COM_TimestampedLog(
    const char* format, ...)
{
    // Blue 日志记录器已经为每条记录添加时间戳。
    // Blue's logger already timestamps each record.
    va_list arguments;
    va_start(arguments, format);
    ForwardLog(
        BlueTier0LogLevel::Info,
        "COM_TimestampedLog",
        format,
        arguments);
    va_end(arguments);
}

// -----------------------------------------------------------------------------
// 带 level 参数的是 C 导出，默认 level 重载是 C++ 导出。
// The level-taking functions use C linkage; default-level overloads use C++.
// -----------------------------------------------------------------------------

BLUE_SOURCE_C_EXPORT void __cdecl DevMsg(
    int level, const char* format, ...)
{
    va_list arguments;
    va_start(arguments, format);
    ForwardDeveloperLog(
        BlueTier0LogLevel::Debug,
        level,
        "DevMsg",
        format,
        arguments);
    va_end(arguments);
}

BLUE_SOURCE_CPP_EXPORT void __cdecl DevMsg(const char* format, ...)
{
    va_list arguments;
    va_start(arguments, format);
    ForwardDeveloperLog(
        BlueTier0LogLevel::Debug,
        1,
        "DevMsg",
        format,
        arguments);
    va_end(arguments);
}

BLUE_SOURCE_C_EXPORT void __cdecl DevWarning(
    int level, const char* format, ...)
{
    va_list arguments;
    va_start(arguments, format);
    ForwardDeveloperLog(
        BlueTier0LogLevel::Warning,
        level,
        "DevWarning",
        format,
        arguments);
    va_end(arguments);
}

BLUE_SOURCE_CPP_EXPORT void __cdecl DevWarning(
    const char* format, ...)
{
    va_list arguments;
    va_start(arguments, format);
    ForwardDeveloperLog(
        BlueTier0LogLevel::Warning,
        1,
        "DevWarning",
        format,
        arguments);
    va_end(arguments);
}

BLUE_SOURCE_CPP_EXPORT void __cdecl ConMsg(const char* format, ...)
{
    // 当前输出到 Blue 日志；尚未接入游戏控制台 UI。
    // Currently routes to Blue logging, not an in-game console UI.
    va_list arguments;
    va_start(arguments, format);
    ForwardLog(BlueTier0LogLevel::Info, "ConMsg", format, arguments);
    va_end(arguments);
}

// -----------------------------------------------------------------------------
// 致命错误必须终止，不能记录后返回。
// Fatal errors must terminate rather than return after logging.
// Override: -nocoredebug 1 deliberately changes this policy to log and return.
// -----------------------------------------------------------------------------

BLUE_SOURCE_C_EXPORT void __cdecl Error(
    const char* format, ...)
{
    char text[4096]{};
    va_list arguments;
    va_start(arguments, format);
    if (format)
        _vsnprintf_s(text, sizeof(text), _TRUNCATE, format, arguments);
    va_end(arguments);

    Emit(BlueTier0LogLevel::Fatal, "Error", text);

    if (Blue::Debug::NoCoreDebug())
    {
        BlueTier0Binding::Get().WriteText(BlueTier0LogLevel::Warning, "Error",
            "-nocoredebug 1: Error returns to its caller; Source execution continues.");
        return;
    }

    // Source 的致命错误必须走 Engine 崩溃界面，而不是静默退出。
    // Source fatal errors go through Engine's crash screen, not a silent exit.
    BlueSource::Crash::Fatal(text[0] ? text : "Source Error");
}

BLUE_SOURCE_C_EXPORT void __cdecl ErrorV(const char* format, va_list arguments)
{
    char text[4096]{};
    if (format)
        _vsnprintf_s(text, sizeof(text), _TRUNCATE, format, arguments);

    Emit(BlueTier0LogLevel::Fatal, "ErrorV", text);

    if (Blue::Debug::NoCoreDebug())
        return;

    BlueSource::Crash::Fatal(text[0] ? text : "Source ErrorV");
}

BLUE_SOURCE_C_EXPORT void __cdecl Plat_ExitProcess(int exitCode)
{
    char note[64]{};
    std::snprintf(note, sizeof(note), "Plat_ExitProcess(%d)", exitCode);
    BlueSource::Crash::SetOperation(note);

    if (Blue::Debug::NoCoreDebug())
    {
        char message[160]{};
        std::snprintf(message, sizeof(message),
            "-nocoredebug 1: Plat_ExitProcess(%d) suppressed; returning to caller.", exitCode);
        BlueTier0Binding::Get().WriteText(BlueTier0LogLevel::Error, "Plat_ExitProcess", message);
        return;
    }
    BlueTier0Binding::Exit(exitCode);
}

// -----------------------------------------------------------------------------
// 时间、调试器与基础线程服务。
// Time, debugger, and basic thread services.
// -----------------------------------------------------------------------------

BLUE_SOURCE_C_EXPORT double __cdecl Plat_FloatTime()
{
    return BlueTier0Binding::Get().ElapsedSeconds();
}

BLUE_SOURCE_C_EXPORT uint32_t __cdecl Plat_MSTime()
{
    return BlueTier0Binding::Get().ElapsedMilliseconds();
}

BLUE_SOURCE_C_EXPORT bool __cdecl Plat_IsInDebugSession()
{
    return (BlueTier0Binding::Get().IsDebuggerAttached() != 0);
}

BLUE_SOURCE_C_EXPORT void __cdecl ThreadSleep(unsigned duration)
{
    BlueTier0Binding::Get().SleepMilliseconds(static_cast<uint32_t>(duration));
}

#if defined(_WIN64)
using SourceThreadId = uint64_t;
#else
using SourceThreadId = uint32_t;
#endif

BLUE_SOURCE_C_EXPORT SourceThreadId __cdecl ThreadGetCurrentId()
{
    // Windows 线程 ID 本身是 DWORD；按 Source ABI 扩展返回类型。
    // Windows thread IDs are DWORDs; widen to the Source ABI return type.
    return static_cast<SourceThreadId>(BlueTier0Binding::Get().ThreadId());
}

#undef BLUE_SOURCE_C_EXPORT
#undef BLUE_SOURCE_CPP_EXPORT
