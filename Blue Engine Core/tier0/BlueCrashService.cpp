// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#include "BlueCrashInternal.h"
#include "BlueCrashLog.h"
#include "CrashLocalization.h"
#include "BlueCrashScreenWin32.h"

#include <windows.h>
#include <DbgHelp.h>

#include <fstream>
#include <ctime>
#include <exception>
#include <atomic>
#include "DebugPolicy.h"
// Crash capture implementation / 崩溃捕获实现
//
// 中文：未处理异常过滤器只执行崩溃环境中可接受的最小工作：阻止递归进入、
// 保存异常码/地址、尽力写 minidump，再转交独立崩溃 UI。它不能假设渲染线程、
// 堆分配器或 Source 模块仍然健康。显式 Fatal 与 SEH 最终进入同一报告格式，
// 但 Fatal 还能保存源文件、函数与行号。渲染 Shutdown 回调只做尽力清理，
// 不是恢复机制；报告完成后必须终止进程，不能继续执行已经损坏的对象图。
// English: The exception filter performs only crash-safe work: recursion guard,
// exception metadata, best-effort minidump, then an independent UI. It cannot
// assume renderer threads, the heap, or Source modules remain healthy. Explicit
// Fatal and SEH converge on one format, while Fatal also records source context.
// Cleanup is best effort only; the corrupted process always terminates.

#pragma comment(lib, "Dbghelp.lib")

static bool g_installed = false;
static std::atomic<bool> g_crashing{false};
static void BeginCrashReport()
{
    if (g_crashing.exchange(true, std::memory_order_acq_rel))
        TerminateProcess(GetCurrentProcess(), 1);
    BlueCrashLog::Freeze();
}
static LPTOP_LEVEL_EXCEPTION_FILTER g_previousUnhandledFilter = nullptr;
static std::terminate_handler g_previousTerminateHandler = nullptr;
static void* g_mainWindowHandle = nullptr;
static bool g_hasMainWindow = false;



static void WriteCrashLog(const BlueCrashInfo& info)
{
    CreateDirectoryA("crash_logs", nullptr);

    std::ofstream file(
        "crash_logs/blue_engine_crash.log",
        std::ios::app
    );

    if (!file.is_open())
        return;

    std::time_t now = std::time(nullptr);

    char timeBuffer[64]{};
    ctime_s(timeBuffer, sizeof(timeBuffer), &now);

    file << "========== Blue Engine Crash ==========\n";
    file << "Time: " << timeBuffer;
    file << "Reason: " << (info.reason ? info.reason : "(null)") << "\n";
    const auto& localized=BlueCrashLocalization::GetReasonText(info.reason,info.exceptionCode);
    const int bytes=WideCharToMultiByte(CP_UTF8,0,localized.data(),int(localized.size()),nullptr,0,nullptr,nullptr);
    std::string translated(bytes,'\0');
    if(bytes)WideCharToMultiByte(CP_UTF8,0,localized.data(),int(localized.size()),translated.data(),bytes,nullptr,nullptr);
    file << "LocalizedReason: " << translated << "\n";
    file << "File: " << (info.file ? info.file : "(unknown)") << "\n";
    file << "Function: " << (info.function ? info.function : "(unknown)") << "\n";
    file << "Line: " << info.line << "\n";
    file << "ExceptionCode: 0x" << std::hex << info.exceptionCode << "\n";
    file << "ExceptionAddress: " << info.exceptionAddress << "\n";
    file << "Recent log (up to 32 records):\n" << BlueCrashLog::Frozen();
    file << "=======================================\n\n";
}

static void WriteMiniDump(EXCEPTION_POINTERS* exceptionPointers)
{
    CreateDirectoryA("crash_logs", nullptr);

    HANDLE file = CreateFileA(
        "crash_logs/blue_engine_crash.dmp",
        GENERIC_WRITE,
        0,
        nullptr,
        CREATE_ALWAYS,
        FILE_ATTRIBUTE_NORMAL,
        nullptr
    );

    if (file == INVALID_HANDLE_VALUE)
        return;

    MINIDUMP_EXCEPTION_INFORMATION dumpInfo{};
    dumpInfo.ThreadId = GetCurrentThreadId();
    dumpInfo.ExceptionPointers = exceptionPointers;
    dumpInfo.ClientPointers = FALSE;

    MiniDumpWriteDump(
        GetCurrentProcess(),
        GetCurrentProcessId(),
        file,
        MiniDumpNormal,
        exceptionPointers ? &dumpInfo : nullptr,
        nullptr,
        nullptr
    );

    CloseHandle(file);
}

void BlueTier0Crash::WaitIfCrashing()
{
    while(g_crashing.load(std::memory_order_acquire)){
        if(g_mainWindowHandle && GetWindowThreadProcessId(static_cast<HWND>(g_mainWindowHandle),nullptr)==GetCurrentThreadId()){
            BlueCrashScreenWin32::PumpHostMessages(g_mainWindowHandle);
        }
        Sleep(30);
    }
}

[[noreturn]]
static void DispatchCrashScreen(const BlueCrashInfo& info)
{
    BlueCrashScreenWin32::ShowCrashWindowAndExit(info, g_mainWindowHandle);
}

static LONG WINAPI BlueUnhandledExceptionFilter(EXCEPTION_POINTERS* exceptionPointers)
{
    BlueCrashInfo info{};
    info.reason = "Unhandled native exception";
    info.file = "(unknown)";
    info.function = "(unknown)";
    info.line = 0;

    if (exceptionPointers && exceptionPointers->ExceptionRecord)
    {
        info.exceptionCode =
            exceptionPointers->ExceptionRecord->ExceptionCode;

        info.exceptionAddress =
            exceptionPointers->ExceptionRecord->ExceptionAddress;
    }

    if (!Blue::Debug::NoCoreDebug()) BeginCrashReport();
    WriteCrashLog(info);
    WriteMiniDump(exceptionPointers);

    // 只记录，不由 Engine 的崩溃界面主动退出；未处理异常交还 Windows。
    // Do not resume a faulting instruction or swallow an SEH exception.
    if (Blue::Debug::NoCoreDebug())
        return EXCEPTION_CONTINUE_SEARCH;

    DispatchCrashScreen(info);
}

static void BlueTerminateHandler()
{
    BlueCrashInfo info{};
    info.reason = "std::terminate called";
    info.file = "(unknown)";
    info.function = "(unknown)";
    info.line = 0;
    info.exceptionCode = 0;
    info.exceptionAddress = nullptr;

    if (!Blue::Debug::NoCoreDebug()) BeginCrashReport();
    WriteCrashLog(info);

    DispatchCrashScreen(info);
}

void BlueTier0Crash::Install()
{
    // 幂等安装并保存旧过滤器，Shutdown 时恢复宿主原状态。
    // Idempotent installation preserves the previous filter for restoration.
    if (g_installed)
        return;

    g_previousUnhandledFilter = SetUnhandledExceptionFilter(BlueUnhandledExceptionFilter);
    // 强制继续模式不安装 Blue 的主动退出型 terminate 处理器。
    // Leave an unhandled C++ runtime termination to its existing owner.
    if (!Blue::Debug::NoCoreDebug())
        g_previousTerminateHandler = std::set_terminate(BlueTerminateHandler);

    g_installed = true;
}

void BlueTier0Crash::Shutdown()
{
    WaitIfCrashing();
    // 避免卸载 Engine 后系统仍持有指向其代码的处理器地址。
    // Restore the original handlers before Engine can be unloaded.
    if (g_installed)
    {
        SetUnhandledExceptionFilter(g_previousUnhandledFilter);
        if (g_previousTerminateHandler)
            std::set_terminate(g_previousTerminateHandler);
    }
    g_previousUnhandledFilter = nullptr;
    g_previousTerminateHandler = nullptr;
    g_installed = false;
    g_mainWindowHandle = nullptr;
    g_hasMainWindow = false;
}

void BlueTier0Crash::SetMainWindowHandle(void* hwnd)
{
    g_mainWindowHandle = hwnd;
    g_hasMainWindow = hwnd != nullptr;
}

void BlueTier0Crash::SetRendererShutdownCallback(
    BlueCrashShutdownCallback callback
)
{
    // Legacy API slot retained for ABI compatibility. A fatal path must not
    // enter the renderer, driver or GameUI, even for best-effort cleanup.
    (void)callback;
}

void BlueTier0Crash::Fatal(
    const char* reason,
    const char* file,
    const char* function,
    int line)
{    BlueCrashInfo info{};
    info.reason = reason;
    info.file = file;
    info.function = function;
    info.line = line;
    info.exceptionCode = 0;
    info.exceptionAddress = nullptr;

    // 即使禁止主动终止，也保留原始故障记录。
    // Preserve diagnostics even when termination is suppressed.
    if (!Blue::Debug::NoCoreDebug()) BeginCrashReport();
    WriteCrashLog(info);

    if (Blue::Debug::NoCoreDebug())
    {
        OutputDebugStringA(
            "[Blue] -nocoredebug 1: explicit Engine Fatal suppressed.\n");

        // 不关闭渲染器，不显示崩溃界面，不主动终止进程。
        // Keep rendering alive; do not enter the crash screen.
        return;
    }

    DispatchCrashScreen(info);
}

void BlueTier0Crash::ReportExternal(
    const char* reason,
    const char* operation)
{
    BlueCrashInfo info{};
    info.reason = reason ? reason : "External module termination";
    // 故障来自另一个模块的 CRT，这里没有它的源文件上下文。
    // The failure comes from another module's CRT; no source context exists.
    info.file = "(external module)";
    info.function = operation && *operation ? operation : "(unknown operation)";
    info.line = 0;
    info.exceptionCode = 0;
    info.exceptionAddress = nullptr;

    if (!Blue::Debug::NoCoreDebug()) BeginCrashReport();
    WriteCrashLog(info);

    if (Blue::Debug::NoCoreDebug())
    {
        OutputDebugStringA(
            "[Blue] -nocoredebug 1: external termination reported, screen suppressed.\n");
        return;
    }

    // 没有 EXCEPTION_POINTERS 时仍记录各线程栈，便于事后定位。
    // No EXCEPTION_POINTERS here; thread stacks are still captured.
    WriteMiniDump(nullptr);

    DispatchCrashScreen(info);
}


namespace {
const BlueCrashAPI crashAPI{sizeof(BlueCrashAPI),1,
    BlueTier0Crash::Install,BlueTier0Crash::Shutdown,
    BlueTier0Crash::SetMainWindowHandle,BlueTier0Crash::SetRendererShutdownCallback,
    BlueTier0Crash::Fatal,BlueTier0Crash::ReportExternal,BlueTier0Crash::WaitIfCrashing};
}
#if defined(_M_IX86) && !defined(BLUE_TIER0_STATIC)
#pragma comment(linker, "/EXPORT:BlueCrash_GetAPI=_BlueCrash_GetAPI")
#endif
extern "C" BLUE_TIER0_API const BlueCrashAPI* __cdecl BlueCrash_GetAPI(uint32_t version,uint32_t size)
{
    return version==1 && size==sizeof(BlueCrashAPI) ? &crashAPI : nullptr;
}
