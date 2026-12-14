// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once

#include "BlueTier0Binding.h"
#include "../../Blue Engine Core/tier0/DebugPolicy.h"

#include <Windows.h>
#include <crtdbg.h>

#include <atomic>
#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <mutex>

#pragma comment(lib, "User32.lib")

namespace BlueSourceCRT
{
    struct Settings
    {
        std::mutex mutex;

        int modes[_CRT_ERRCNT]
        {
            _CRTDBG_MODE_DEBUG,
            _CRTDBG_MODE_DEBUG,
            _CRTDBG_MODE_DEBUG
        };

        void* files[_CRT_ERRCNT]
        {
            _CRTDBG_INVALID_HFILE,
            _CRTDBG_INVALID_HFILE,
            _CRTDBG_INVALID_HFILE
        };

        _CRT_REPORT_HOOK hook = nullptr;
    };

    inline Settings& Configuration()
    {
        static Settings settings;
        return settings;
    }

    inline std::atomic<long> breakAllocation{ -1 };
    inline std::atomic<uint64_t> allocationSequence{ 0 };
    inline std::atomic<uint64_t> operationSequence{ 0 };
    inline std::atomic<int> debugFlags{ 0 };

    inline bool ValidReportType(int type)
    {
        return type >= 0 && type < _CRT_ERRCNT;
    }

    inline long SetBreakAllocation(long number)
    {
        return breakAllocation.exchange(
            number, std::memory_order_acq_rel);
    }

    inline int SetReportMode(int type, int mode)
    {
        constexpr int allowed =
            _CRTDBG_MODE_FILE |
            _CRTDBG_MODE_DEBUG |
            _CRTDBG_MODE_WNDW;

        if (!ValidReportType(type) ||
            (mode != _CRTDBG_REPORT_MODE &&
                (mode < 0 || (mode & ~allowed) != 0)))
        {
            errno = EINVAL;
            return -1;
        }

        auto& settings = Configuration();
        std::lock_guard<std::mutex> lock(settings.mutex);

        const int previous = settings.modes[type];

        if (mode != _CRTDBG_REPORT_MODE)
            settings.modes[type] = mode;

        return previous;
    }

    inline void* SetReportFile(int type, void* file)
    {
        if (!ValidReportType(type))
        {
            errno = EINVAL;
            return _CRTDBG_HFILE_ERROR;
        }

        auto& settings = Configuration();
        std::lock_guard<std::mutex> lock(settings.mutex);

        void* previous = settings.files[type];

        if (file != _CRTDBG_REPORT_FILE)
            settings.files[type] = file;

        // 句柄归调用者所有，本接口不关闭句柄。
        // The caller owns the handle; this service never closes it.
        return previous;
    }

    inline void* SetReportHook(void* hook)
    {
        auto& settings = Configuration();
        std::lock_guard<std::mutex> lock(settings.mutex);

        const auto previous = settings.hook;
        settings.hook = reinterpret_cast<_CRT_REPORT_HOOK>(hook);

        return reinterpret_cast<void*>(previous);
    }

    inline bool WriteReportFile(void* target, const char* text)
    {
        HANDLE handle = static_cast<HANDLE>(target);

        if (target == _CRTDBG_FILE_STDOUT)
            handle = GetStdHandle(STD_OUTPUT_HANDLE);
        else if (target == _CRTDBG_FILE_STDERR)
            handle = GetStdHandle(STD_ERROR_HANDLE);

        if (!handle || handle == INVALID_HANDLE_VALUE ||
            target == _CRTDBG_HFILE_ERROR ||
            target == _CRTDBG_REPORT_FILE)
        {
            return false;
        }

        const char* cursor = text;
        size_t remaining = std::strlen(text);

        while (remaining != 0)
        {
            // 报告缓冲区小于 DWORD 上限。
            // Report buffers fit within DWORD.
            DWORD written = 0;

            if (!WriteFile(
                handle,
                cursor,
                static_cast<DWORD>(remaining),
                &written,
                nullptr) ||
                written == 0)
            {
                return false;
            }

            cursor += written;
            remaining -= written;
        }

        return true;
    }

    inline int Report(
        int type,
        const char* file,
        int line,
        const char* module,
        const char* message)
    {
        if (!ValidReportType(type))
        {
            errno = EINVAL;
            return -1;
        }

        char text[4096]{};

        _snprintf_s(
            text, sizeof(text), _TRUNCATE,
            "%s(%d): CRT report %d\nModule: %s\n%s\n",
            file ? file : "",
            line,
            type,
            module ? module : "",
            message ? message : "");

        // 回调可能再次报告，递归时直接走调试输出。
        // Avoid recursively invoking a reporting hook.
        static thread_local bool insideReport = false;

        if (Blue::Debug::NoCoreDebug())
            BlueTier0Binding::Get().WriteText(BlueTier0LogLevel::Error, "CRTReport", text);

        if (insideReport)
        {
            OutputDebugStringA(text);
            return 0;
        }

        struct RecursionGuard
        {
            bool& flag;

            explicit RecursionGuard(bool& value) : flag(value)
            {
                flag = true;
            }

            ~RecursionGuard()
            {
                flag = false;
            }
        } recursionGuard(insideReport);

        int mode = 0;
        void* output = nullptr;
        _CRT_REPORT_HOOK hook = nullptr;

        {
            auto& settings = Configuration();
            std::lock_guard<std::mutex> lock(settings.mutex);

            mode = settings.modes[type];
            output = settings.files[type];
            hook = settings.hook;
        }

        // 不持有配置锁调用用户钩子，允许钩子修改报告设置。
        // Invoke user hooks outside the settings lock.
        if (hook)
        {
            int result = 0;
            int handled = 0;

            try
            {
                handled = hook(type, text, &result);
            }
            catch (...)
            {
                if (!Blue::Debug::NoCoreDebug())
                    BlueTier0Binding::Fail("The CRT report hook threw an exception.");
                BlueTier0Binding::Get().WriteText(BlueTier0LogLevel::Error,
                    "CRTReport", "The CRT report hook threw an exception; continuing.");
            }

            // 保证后面的字符串输出不会越过缓冲区。
            // Preserve termination after a mutable hook call.
            text[sizeof(text) - 1] = '\0';

            if (handled)
                return Blue::Debug::NoCoreDebug() ? 0 : result;
        }

        bool outputFailed = false;

        if ((mode & _CRTDBG_MODE_DEBUG) != 0)
            OutputDebugStringA(text);

        if ((mode & _CRTDBG_MODE_FILE) != 0)
        {
            if (!WriteReportFile(output, text))
            {
                outputFailed = true;

                OutputDebugStringA(
                    "[BlueCRT] Failed to write the configured report file.\n");
            }
        }

        // The original report has already been logged above. Do not request
        // an abort/retry dialog or a caller-side debugger break in this mode.
        if (Blue::Debug::NoCoreDebug())
            return 0;

        if ((mode & _CRTDBG_MODE_WNDW) != 0)
        {
            const int response = MessageBoxA(
                nullptr,
                text,
                "Blue Engine CRT report",
                MB_ABORTRETRYIGNORE |
                MB_ICONERROR |
                MB_TASKMODAL |
                MB_SETFOREGROUND);

            if (response == IDABORT)
            {
                BlueTier0Binding::Get().TerminateProcess(3);

                BlueTier0Binding::Fail(
                    "TerminateProcess unexpectedly returned.");
            }

            // CRT 返回 1，让调用者执行调试中断。
            // Return one so the caller can break into the debugger.
            if (response == IDRETRY)
                return 1;

            if (response == 0)
                outputFailed = true;
        }

        return outputFailed ? -1 : 0;
    }

    inline int SetDebugFlags(int flags)
    {
        if (flags == _CRTDBG_REPORT_FLAG)
            return debugFlags.load(std::memory_order_acquire);

        // 当前实现堆检查开关和高 16 位的检查间隔。
        // Support heap checking and the upper-16-bit check interval.
        constexpr uint32_t allowed =
            static_cast<uint32_t>(_CRTDBG_CHECK_ALWAYS_DF) |
            0xffff0000u;

        if ((static_cast<uint32_t>(flags) & ~allowed) != 0)
        {
            // 未实现的调试堆行为不能仅保存标志并假装生效。
            // Reject unsupported behavior instead of merely storing flags.
            errno = EINVAL;
            return -1;
        }

        return debugFlags.exchange(flags, std::memory_order_acq_rel);
    }

    inline void BeforeAllocation()
    {
        const uint64_t number =
            allocationSequence.fetch_add(
                1, std::memory_order_relaxed) + 1;

        const long requested =
            breakAllocation.load(std::memory_order_acquire);

        if (requested <= 0 ||
            number != static_cast<uint64_t>(requested))
        {
            return;
        }

        if (BlueTier0Binding::Get().IsDebuggerAttached())
        {
            DebugBreak();
        }
        else
        {
            BlueTier0Binding::Get().WriteText(
                BlueTier0LogLevel::Warning,
                "SourceMemory",
                "Allocation breakpoint reached without an attached debugger.");
        }
    }

    // 一个顶层分配、重分配或释放操作只计数一次。
    // Count a top-level allocation operation once.
    class HeapOperation
    {
    public:
        using ValidateFn = uint32_t(__cdecl*)();

        explicit HeapOperation(ValidateFn validate)
            : m_validate(validate)
        {
            m_outermost = Depth()++ == 0;

            if (!m_outermost)
                return;

            const uint64_t number =
                operationSequence.fetch_add(
                    1, std::memory_order_relaxed) + 1;

            const uint32_t flags = static_cast<uint32_t>(
                debugFlags.load(std::memory_order_acquire));

            const uint32_t interval = flags >> 16;

            m_check =
                (flags & _CRTDBG_CHECK_ALWAYS_DF) != 0 ||
                (interval != 0 && number % interval == 0);

            Check();
        }

        ~HeapOperation()
        {
            if (m_outermost)
                Check();

            --Depth();
        }

        HeapOperation(const HeapOperation&) = delete;
        HeapOperation& operator=(const HeapOperation&) = delete;

    private:
        static unsigned& Depth()
        {
            static thread_local unsigned depth = 0;
            return depth;
        }

        void Check() const
        {
            if (m_check && (!m_validate || !m_validate()))
            {
                BlueTier0Binding::Fail(
                    "Blue heap validation failed around an allocation operation.");
            }
        }

        ValidateFn m_validate;
        bool m_outermost = false;
        bool m_check = false;
    };
}