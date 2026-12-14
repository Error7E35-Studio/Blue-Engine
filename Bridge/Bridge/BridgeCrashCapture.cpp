// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

#include "../../Blue Engine Core/tier0/BlueCrashAPI.h"
// Bridge 崩溃捕获实现。
// Bridge crash capture implementation.
//
// 目标：Bridge 内部未捕获的 C++ 异常不再无声退出。
// 记录异常文本、当前 Bridge 操作和模块内偏移栈，尽力写 minidump，然后按
// fastfail 退出码终止进程，保持与原先 WER 记录一致的失败语义。
// Goal: an uncaught C++ exception inside Bridge no longer exits silently.
// The handler records the exception text, the current Bridge operation and a
// module-relative stack, writes a best-effort minidump, then terminates with
// the same fastfail exit code WER already reported.

#include "BridgeCrashCapture.h"

#include <windows.h>
#include <DbgHelp.h>

#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <exception>

#pragma comment(lib, "Dbghelp.lib")

namespace
{
constexpr DWORD kAbortExitCode = 0xC0000409u;
constexpr int kMaxFrames = 24;

std::atomic<bool> g_installed{false};
std::atomic<bool> g_terminating{false};

thread_local char g_operation[192] = {};
thread_local bool g_hasOperation = false;

// 无效参数（如错误的 printf 参数）会让 CRT 直接 __fastfail，绕过所有
// terminate / SEH 处理器；先记录现场再返回，函数本身会走安全失败路径。
// An invalid parameter (for example a bad printf argument) makes the CRT
// __fastfail past every terminate/SEH handler. Record the site and return so
// the CRT takes its safe-failure path instead.
void WriteInvalidParameter(const wchar_t* expression, const wchar_t* function,
                           const wchar_t* file, unsigned int line)
{
    CreateDirectoryA("crash_logs", nullptr);

    FILE* log = nullptr;

    if (fopen_s(&log, "crash_logs/bridge_invalid_parameter.log", "a") != 0 || !log)
        return;

    char narrowExpression[512] = {};
    char narrowFunction[256] = {};
    char narrowFile[512] = {};

    auto convert = [](const wchar_t* source, char* output, int capacity)
    {
        if (!source)
            return;
        WideCharToMultiByte(CP_UTF8, 0, source, -1, output, capacity, nullptr,
                            nullptr);
    };

    convert(expression, narrowExpression, sizeof(narrowExpression));
    convert(function, narrowFunction, sizeof(narrowFunction));
    convert(file, narrowFile, sizeof(narrowFile));

    std::time_t now = std::time(nullptr);
    char stamp[64] = {};
    ctime_s(stamp, sizeof(stamp), &now);

    std::fprintf(log, "========== Bridge invalid parameter ==========\n");
    std::fprintf(log, "Time: %s", stamp);
    std::fprintf(log, "Expression: %s\n", narrowExpression);
    std::fprintf(log, "Function: %s\n", narrowFunction);
    std::fprintf(log, "File: %s(%u)\n", narrowFile, line);
    std::fprintf(log, "Operation: %s\n",
                 g_hasOperation ? g_operation : "(none recorded)");
    std::fprintf(log, "==============================================\n\n");
    std::fflush(log);
    std::fclose(log);
}

void __cdecl OnInvalidParameter(const wchar_t* expression,
                                const wchar_t* function, const wchar_t* file,
                                unsigned int line, uintptr_t /*reserved*/)
{
    WriteInvalidParameter(expression, function, file, line);
}

void DescribeFrame(HANDLE process, int index, void* address, char* text,
                   size_t capacity)
{
    HMODULE module = nullptr;
    wchar_t widePath[MAX_PATH] = {};
    char narrowPath[MAX_PATH] = {};

    if (!address ||
        !GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                                GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                            reinterpret_cast<LPCWSTR>(address), &module) ||
        !GetModuleFileNameW(module, widePath, MAX_PATH))
    {
        _snprintf_s(text, capacity, _TRUNCATE, "  frame %02d: %p\n", index,
                    address);
        return;
    }

    WideCharToMultiByte(CP_UTF8, 0, widePath, -1, narrowPath, MAX_PATH, nullptr,
                        nullptr);

    const char* leaf = std::strrchr(narrowPath, '\\');
    leaf = leaf ? leaf + 1 : narrowPath;

    const auto offset = reinterpret_cast<uintptr_t>(address) -
                        reinterpret_cast<uintptr_t>(module);

    _snprintf_s(text, capacity, _TRUNCATE, "  frame %02d: %s+0x%llx\n", index,
                leaf, static_cast<unsigned long long>(offset));
    (void)process;
}

void WriteReport(const char* message)
{
    CreateDirectoryA("crash_logs", nullptr);

    FILE* file = nullptr;

    if (fopen_s(&file, "crash_logs/bridge_crash.log", "a") != 0 || !file)
        return;

    std::time_t now = std::time(nullptr);
    char stamp[64] = {};
    ctime_s(stamp, sizeof(stamp), &now);

    std::fprintf(file, "========== Bridge Crash ==========\n");
    std::fprintf(file, "Time: %s", stamp);
    std::fprintf(file, "Reason: std::terminate (uncaught C++ exception)\n");
    std::fprintf(file, "Message: %s\n", message ? message : "(null)");
    std::fprintf(file, "Operation: %s\n",
                 g_hasOperation ? g_operation : "(none recorded)");
    std::fprintf(file, "Thread: %lu\n",
                 static_cast<unsigned long>(GetCurrentThreadId()));

    void* frames[kMaxFrames] = {};
    const USHORT count = CaptureStackBackTrace(0, kMaxFrames, frames, nullptr);

    std::fprintf(file, "Stack:\n");

    char line[512] = {};

    for (USHORT index = 0; index < count; ++index)
    {
        DescribeFrame(GetCurrentProcess(), int(index), frames[index], line,
                      sizeof(line));
        std::fputs(line, file);
    }

    std::fprintf(file, "==================================\n\n");
    std::fflush(file);
    std::fclose(file);
}

void WriteDump()
{
    CreateDirectoryA("crash_logs", nullptr);

    HANDLE file = CreateFileA("crash_logs/bridge_crash.dmp", GENERIC_WRITE, 0,
                              nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL,
                              nullptr);

    if (file == INVALID_HANDLE_VALUE)
        return;

    // 没有 EXCEPTION_POINTERS 时仍能记录各线程栈。
    // Thread stacks are still recorded without EXCEPTION_POINTERS.
    MiniDumpWriteDump(GetCurrentProcess(), GetCurrentProcessId(), file,
                      MiniDumpNormal, nullptr, nullptr, nullptr);

    CloseHandle(file);
}

[[noreturn]] void OnTerminate() noexcept
{
    bool expected = false;

    if (!g_terminating.compare_exchange_strong(expected, true))
    {
        // 递归进入：立即结束，避免在已损坏状态里继续执行。
        // Re-entered while reporting: stop immediately.
        TerminateProcess(GetCurrentProcess(), kAbortExitCode);
    }

    const char* message = "unknown";

    if (const auto current = std::current_exception())
    {
        try
        {
            std::rethrow_exception(current);
        }
        catch (const std::exception& error)
        {
            message = error.what() ? error.what() : "(empty what())";
        }
        catch (...)
        {
            message = "(non-standard C++ exception)";
        }
    }

    WriteReport(message);
    WriteDump();

    // 崩溃界面统一走 tier0：Bridge 的静态 CRT 只是先落盘证据。
    // The crash UI stays in tier0; Bridge only records the evidence first.
    if (HMODULE tier0 = GetModuleHandleW(L"tier0.dll")) {
        auto get = reinterpret_cast<BlueCrashGetAPIFn>(GetProcAddress(tier0,"BlueCrash_GetAPI"));
        auto api = get ? get(1,sizeof(BlueCrashAPI)) : nullptr;
        if (api) api->ReportExternal(message,g_hasOperation ? g_operation : "(none recorded)");
    }

    // 不再弹 MessageBox：独占全屏下弹窗会抢不到前台、阻塞渲染线程，
    // 反而挡住 Engine 崩溃界面。证据已经落盘，直接按失败退出。
    // No MessageBox: in exclusive fullscreen it cannot take the foreground and
    // blocks the render thread, hiding Engine's crash screen. The evidence is on
    // disk; exit with the failure code.
    TerminateProcess(GetCurrentProcess(), kAbortExitCode);
}
} // namespace

namespace BlueSource::Crash
{
void Install()
{
    if (g_installed.exchange(true))
        return;

    std::set_terminate(&OnTerminate);

    // CRT 无效参数默认直接终止进程（0xC0000409），必须先接管。
    // The CRT terminates on invalid parameters by default (0xC0000409).
    _set_invalid_parameter_handler(&OnInvalidParameter);
}

void SetOperation(const char* operation) noexcept
{
    if (!operation)
    {
        g_hasOperation = false;
        g_operation[0] = '\0';
        return;
    }

    strncpy_s(g_operation, sizeof(g_operation), operation, _TRUNCATE);
    g_hasOperation = true;
    // Always retain crash context in memory. Per-operation synchronous disk I/O
    // is diagnostic-only: model submissions call this hundreds of times a frame.
    static const bool flushOperations=[] {
        const char *line=GetCommandLineA(),*at=line;
        constexpr char flag[]="-blue_flush_operations";
        while((at=std::strstr(at,flag))!=nullptr){
            const char after=at[sizeof(flag)-1];
            if((at==line||at[-1]==' '||at[-1]=='"')&&(!after||after==' '||after=='"'))return true;
            ++at;
        }
        return false;
    }();
    if(!flushOperations)return;


    // 快速失败（__fastfail）绕过所有处理器，只能靠这条即时落盘的痕迹判断
    // 崩溃前最后执行到哪个 Bridge 操作。
    // __fastfail bypasses every handler, so the last operation is flushed to
    // disk immediately and read after the crash.
    CreateDirectoryA("crash_logs", nullptr);

    FILE* trace = nullptr;

    if (fopen_s(&trace, "crash_logs/bridge_operation.log", "a") != 0 || !trace)
        return;

    std::time_t now = std::time(nullptr);
    char stamp[32] = {};
    std::tm local{};
    localtime_s(&local, &now);
    std::strftime(stamp, sizeof(stamp), "%H:%M:%S", &local);

    std::fprintf(trace, "%s %s\n", stamp, g_operation);
    std::fflush(trace);
    std::fclose(trace);
}
void Fatal(const char* message) noexcept
{
    const char* text = message && *message ? message : "Explicit Bridge fatal";

    WriteReport(text);
    WriteDump();

    // 交给 tier0：崩溃界面、报告格式、退出路径都只有一个。
    // Hand over to tier0: one crash screen, one report format, one exit path.
    if (HMODULE tier0 = GetModuleHandleW(L"tier0.dll")) {
        auto get = reinterpret_cast<BlueCrashGetAPIFn>(GetProcAddress(tier0,"BlueCrash_GetAPI"));
        auto api = get ? get(1,sizeof(BlueCrashAPI)) : nullptr;
        if (api) api->ReportExternal(text,g_hasOperation ? g_operation : "(none recorded)");
    }

    // 不再弹 MessageBox：它会阻塞渲染线程、在独占全屏下抢不到前台，
    // 反而掩盖 Engine 的崩溃界面。报告已落盘，直接退出。
    // No MessageBox: it blocks the render thread and cannot take the foreground
    // in exclusive fullscreen, hiding Engine's crash screen. The report is on
    // disk already.
    TerminateProcess(GetCurrentProcess(), 1u);
}
} // namespace BlueSource::Crash
