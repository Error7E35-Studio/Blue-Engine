// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#include "BlueDiagnosticsAPI.h"
#include "include/Platform.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <Windows.h>
#include <DbgHelp.h>

#include <atomic>
#include <cstdio>
#include <mutex>
#include <string>

// 这是 Windows SDK 的库，不是 Source 的 tier0.lib。
// This is a Windows SDK library, not Source's tier0.lib.
#pragma comment(lib, "Dbghelp.lib")

#if defined(_M_IX86) && !defined(BLUE_TIER0_STATIC)
#pragma comment(linker, "/EXPORT:BlueDiagnostics_GetAPI=_BlueDiagnostics_GetAPI")
#endif

namespace
{
    std::mutex& DumpMutex()
    {
        static std::mutex mutex;
        return mutex;
    }

    uint32_t __cdecl QueryMemory(BlueMemorySnapshot* output)
    {
        if (!output)
            return 0;

        *output = {};

        MEMORYSTATUSEX information{};
        information.dwLength = sizeof(information);

        if (!GlobalMemoryStatusEx(&information))
            return 0;

        output->physicalTotal = information.ullTotalPhys;
        output->physicalAvailable = information.ullAvailPhys;
        output->virtualTotal = information.ullTotalVirtual;
        output->virtualAvailable = information.ullAvailVirtual;

        return 1;
    }

    // 只允许后缀参与文件名，不允许它改变输出目录。
    // Treat the suffix as a filename component, never as a path.
    std::wstring SanitizeSuffix(const char* suffix)
    {
        if (!suffix || !*suffix)
            return L"manual";

        // 限制输入长度，避免无界分配。
        // Bound the input length.
        size_t length = 0;
        while (suffix[length] && length < 128)
            ++length;

        const int required = MultiByteToWideChar(
            CP_UTF8,
            MB_ERR_INVALID_CHARS,
            suffix,
            static_cast<int>(length),
            nullptr,
            0);

        if (required <= 0)
            return L"manual";

        std::wstring result(static_cast<size_t>(required), L'\0');

        if (!MultiByteToWideChar(
            CP_UTF8,
            MB_ERR_INVALID_CHARS,
            suffix,
            static_cast<int>(length),
            result.data(),
            required))
        {
            return L"manual";
        }

        for (wchar_t& ch : result)
        {
            if (ch < 32 ||
                ch == L'<' || ch == L'>' || ch == L':' ||
                ch == L'"' || ch == L'/' || ch == L'\\' ||
                ch == L'|' || ch == L'?' || ch == L'*')
            {
                ch = L'_';
            }
        }

        return result;
    }

    uint32_t WriteDumpInternal(
        const char* suffix,
        uint32_t* error,
        EXCEPTION_POINTERS* exception)
    {
        if (error)
            *error = ERROR_SUCCESS;

        try
        {
            // DbgHelp 调用在本服务内串行执行。
            // Serialize DbgHelp calls within this service.
            std::lock_guard<std::mutex> lock(DumpMutex());

            wchar_t executable[32768]{};

            const DWORD length = GetModuleFileNameW(
                nullptr,
                executable,
                static_cast<DWORD>(
                    sizeof(executable) / sizeof(executable[0])));

            if (length == 0 ||
                length >= sizeof(executable) / sizeof(executable[0]))
            {
                if (error)
                {
                    *error = length == 0
                        ? GetLastError()
                        : ERROR_INSUFFICIENT_BUFFER;
                }

                return 0;
            }

            std::wstring directory(executable, length);
            const size_t separator = directory.find_last_of(L"\\/");

            if (separator == std::wstring::npos)
            {
                if (error)
                    *error = ERROR_BAD_PATHNAME;

                return 0;
            }

            directory.resize(separator + 1);
            directory += L"crashdumps";

            if (!CreateDirectoryW(directory.c_str(), nullptr))
            {
                const DWORD code = GetLastError();

                if (code != ERROR_ALREADY_EXISTS)
                {
                    if (error)
                        *error = code;

                    return 0;
                }
            }

            SYSTEMTIME time{};
            GetSystemTime(&time);

            static std::atomic<unsigned long> sequence{ 0 };
            const unsigned long serial =
                sequence.fetch_add(1, std::memory_order_relaxed);

            wchar_t basename[192]{};

            swprintf_s(
                basename,
                L"\\Blue_%04u%02u%02u_%02u%02u%02u_%03u_%lu_%lu_",
                static_cast<unsigned>(time.wYear),
                static_cast<unsigned>(time.wMonth),
                static_cast<unsigned>(time.wDay),
                static_cast<unsigned>(time.wHour),
                static_cast<unsigned>(time.wMinute),
                static_cast<unsigned>(time.wSecond),
                static_cast<unsigned>(time.wMilliseconds),
                GetCurrentProcessId(),
                serial);

            const std::wstring path =
                directory + basename + SanitizeSuffix(suffix) + L".dmp";

            HANDLE file = CreateFileW(
                path.c_str(),
                GENERIC_WRITE,
                FILE_SHARE_READ,
                nullptr,
                CREATE_NEW,
                FILE_ATTRIBUTE_NORMAL,
                nullptr);

            if (file == INVALID_HANDLE_VALUE)
            {
                if (error)
                    *error = GetLastError();

                return 0;
            }

            // 手动转储不附带异常；异常转储保留故障线程的真实上下文。
            // Manual dumps omit exception data; crash dumps preserve fault context.
            MINIDUMP_EXCEPTION_INFORMATION exceptionInfo{};
            exceptionInfo.ThreadId = GetCurrentThreadId();
            exceptionInfo.ExceptionPointers = exception;
            exceptionInfo.ClientPointers = FALSE;

            const BOOL written = MiniDumpWriteDump(
                GetCurrentProcess(),
                GetCurrentProcessId(),
                file,
                static_cast<MINIDUMP_TYPE>(
                    MiniDumpNormal |
                    MiniDumpWithThreadInfo |
                    MiniDumpWithUnloadedModules),
                exception ? &exceptionInfo : nullptr,
                nullptr,
                nullptr);

            const DWORD writeError =
                written ? ERROR_SUCCESS : GetLastError();

            const BOOL closed = CloseHandle(file);
            const DWORD closeError =
                closed ? ERROR_SUCCESS : GetLastError();

            if (!written || !closed)
            {
                // 删除不完整转储，避免把残缺文件当成成功结果。
                // Remove incomplete output rather than report success.
                DeleteFileW(path.c_str());

                if (error)
                    *error = !written ? writeError : closeError;

                return 0;
            }

            OutputDebugStringW(L"[Blue] Dump written: ");
            OutputDebugStringW(path.c_str());
            OutputDebugStringW(L"\n");

            return 1;
        }
        catch (...)
        {
            // 不让 C++ 异常跨越函数表边界。
            // Do not propagate C++ exceptions across the API boundary.
            if (error)
                *error = ERROR_NOT_ENOUGH_MEMORY;

            return 0;
        }
    }

    // 保留原有手动快照 API，函数表布局不变。
    // Preserve the existing manual-snapshot API and table layout.
    uint32_t __cdecl WriteDump(
        const char* suffix,
        uint32_t* error)
    {
        return WriteDumpInternal(suffix, error, nullptr);
    }

    const BlueDiagnosticsAPI g_api
    {
        static_cast<uint32_t>(sizeof(BlueDiagnosticsAPI)),
        1u,
        &QueryMemory,
        &WriteDump
    };
}

extern "C" BLUE_TIER0_API
const BlueDiagnosticsAPI* __cdecl BlueDiagnostics_GetAPI(
    uint32_t version,
    uint32_t size)
{
    if (version != 1u || size != sizeof(BlueDiagnosticsAPI))
        return nullptr;

    return &g_api;
}

// Blue 内部调用，不导出 Source 符号。
// Internal Blue function; this is not a Source export.
uint32_t BlueWriteExceptionDump(
    EXCEPTION_POINTERS* exception,
    uint32_t* error)
{
    if (!exception ||
        !exception->ExceptionRecord ||
        !exception->ContextRecord)
    {
        if (error)
            *error = ERROR_INVALID_PARAMETER;

        return 0;
    }

    return WriteDumpInternal("exception", error, exception);
}