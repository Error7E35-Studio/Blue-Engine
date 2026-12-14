// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

#include "BridgeExport.h"
#include "BlueTier0Binding.h"
#include "BridgeCrashCapture.h"
#include "../../Blue Engine Core/tier0/DebugPolicy.h"

#include <atomic>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace
{
    // Source ABI 数值，仅用于桥接内部转换。
    // Source ABI values used only inside the compatibility bridge.
    enum SourceSpewType : int
    {
        SourceMessage = 0,
        SourceWarning = 1,
        SourceAssert = 2,
        SourceError = 3,
        SourceLog = 4
    };

    enum SourceSpewResult : int
    {
        SourceDebugger = 0,
        SourceContinue = 1,
        SourceAbort = 2
    };

    using AssertNotifyFn = void(__cdecl*)(
        const char* file,
        int line,
        const char* message);

    std::atomic<AssertNotifyFn> g_assertNotify{ nullptr };

    struct SpewContext
    {
        int type = SourceMessage;
        int line = 0;
        char file[1024]{};
    };

    // 不同线程分别保存断言现场。
    // Preserve assertion context separately for each thread.
    thread_local SpewContext g_spewContext;
    thread_local bool g_insideNotify = false;

    void WriteDiagnostic(
        BlueTier0LogLevel severity,
        const char* entry,
        const char* file,
        int line,
        const char* message)
    {
        char record[4096]{};

        _snprintf_s(
            record,
            sizeof(record),
            _TRUNCATE,
            "%s:%d: %s",
            file && file[0] ? file : "<unknown>",
            line,
            message ? message : "");

        // 通过函数表调用 Blue 日志，不链接 tier0 导入库。
        // Call Blue logging through the table, without linking tier0's import library.
        BlueTier0Binding::Get().WriteText(
            severity,
            entry,
            record);
    }
}

// 保存下一次消息使用的类型、文件和行号。
// Save the type, file, and line for the next message.
extern "C" BLUE_BRIDGE_API void __cdecl
_SpewInfo(int type, const char* file, int line)
{
    g_spewContext.type = type;
    g_spewContext.line = line;

    strncpy_s(
        g_spewContext.file,
        sizeof(g_spewContext.file),
        file ? file : "",
        _TRUNCATE);
}

extern "C" BLUE_BRIDGE_API int __cdecl
_SpewMessage(const char* format, ...)
{
    const SpewContext context = g_spewContext;

    // 在输出前重置，避免嵌套消息覆盖旧现场。
    // Reset before output so nested messages use a fresh context.
    g_spewContext = SpewContext{};

    char message[3072]{};

    if (format)
    {
        va_list arguments;
        va_start(arguments, format);

        _vsnprintf_s(
            message,
            sizeof(message),
            _TRUNCATE,
            format,
            arguments);

        va_end(arguments);
    }

    BlueTier0LogLevel severity = BlueTier0LogLevel::Info;

    switch (context.type)
    {
    case SourceWarning:
        severity = BlueTier0LogLevel::Warning;
        break;

    case SourceAssert:
        severity = BlueTier0LogLevel::Error;
        break;

    case SourceError:
        severity = BlueTier0LogLevel::Fatal;
        break;

    default:
        break;
    }

    WriteDiagnostic(
        severity,
        "_SpewMessage",
        context.file,
        context.line,
        message);

    // Continue prevents SDK AssertFatal from taking its break/exit branch.
    if (Blue::Debug::NoCoreDebug())
        return SourceContinue;

    if (context.type == SourceError)
        BlueSource::Crash::Fatal(message && *message ? message : "Source Error");

    // SDK 的 AssertFatal 在 SourceDebugger 分支中执行致命退出。
    // The SDK performs AssertFatal termination in the SourceDebugger branch.
    if (context.type == SourceAssert)
        return SourceDebugger;

    return SourceContinue;
}

// 让 SDK 通过 DoNewAssertDialog 决定是否进入调试器。
// Let the SDK consult DoNewAssertDialog before breaking into a debugger.
extern "C" BLUE_BRIDGE_API bool __cdecl
ShouldUseNewAssertDialog()
{
    return true;
}

extern "C" BLUE_BRIDGE_API bool __cdecl
DoNewAssertDialog(
    const char* file,
    int line,
    const char* expression)
{
    // 当前采用无弹窗策略；断言已由 _SpewMessage 写入日志。
    // Use a non-modal policy; _SpewMessage already logged the assertion.
    (void)file;
    (void)line;
    (void)expression;

    // 返回 true 后，由 SDK 执行 DebuggerBreak。
    // The SDK executes DebuggerBreak when this returns true.
    return !Blue::Debug::NoCoreDebug() &&
        BlueTier0Binding::Get().IsDebuggerAttached() != 0;
}

extern "C" BLUE_BRIDGE_API void __cdecl
_ExitOnFatalAssert(const char* file, int line)
{
    WriteDiagnostic(
        BlueTier0LogLevel::Fatal,
        "_ExitOnFatalAssert",
        file,
        line,
        "Fatal Source assertion.");

    if (Blue::Debug::NoCoreDebug())
        return;

    // 断言失败也走 Engine 崩溃界面，保留 Source 的文件与行号信息。
    // A fatal assertion goes through Engine's crash screen with file/line.
    char text[512]{};
    std::snprintf(text, sizeof(text), "Fatal Source assertion: %s(%d)",
                  file ? file : "(unknown)", line);
    BlueSource::Crash::Fatal(text);
}

extern "C" BLUE_BRIDGE_API void __cdecl
SetAssertFailedNotifyFunc(AssertNotifyFn callback)
{
    // 注册方卸载前必须清空回调，并确保在途调用已结束。
    // Clear the callback and drain in-flight calls before unloading its owner.
    g_assertNotify.store(callback, std::memory_order_release);
}

extern "C" BLUE_BRIDGE_API void __cdecl
CallAssertFailedNotifyFunc(
    const char* file,
    int line,
    const char* message)
{
    const AssertNotifyFn callback =
        g_assertNotify.load(std::memory_order_acquire);

    if (!callback || g_insideNotify)
        return;

    // 防止回调内部再次触发断言时无限递归。
    // Prevent recursive notification if the callback triggers an assertion.
    struct NotifyScope
    {
        NotifyScope() { g_insideNotify = true; }
        ~NotifyScope() { g_insideNotify = false; }
    } scope;

    callback(
        file ? file : "",
        line,
        message ? message : "");
}