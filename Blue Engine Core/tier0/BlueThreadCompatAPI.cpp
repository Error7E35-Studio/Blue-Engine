// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#include "BlueThreadCompatAPI.h"
#include "DebugPolicy.h"
#include "include/Platform.h"
#include "RuntimeServices.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <Windows.h>

#if !defined(_M_X64)
#error BlueThreadCompatAPI requires Windows x64.
#endif

// 在 BlueDiagnosticsAPI.cpp 内实现，共用原有 DbgHelp 锁。
// Implemented in BlueDiagnosticsAPI.cpp using its existing DbgHelp lock.
uint32_t BlueWriteExceptionDump(
    EXCEPTION_POINTERS* exception,
    uint32_t* error);

namespace
{
    uint32_t __cdecl Is64BitOSImpl()
    {
        // 当前模块只能在 Windows x64 进程中运行。
        // This module only runs in a Windows x64 process.
        return 1;
    }

    void* __cdecl CurrentThreadHandleImpl()
    {
        // 返回当前线程伪句柄，调用方不得关闭或跨线程传递。
        // Return a pseudo-handle; do not close or transfer it.
        return GetCurrentThread();
    }

    int32_t __cdecl GetPriorityImpl(void* handle)
    {
        return GetThreadPriority(
            handle ? handle : GetCurrentThread());
    }

    uint32_t __cdecl SetPriorityImpl(
        void* handle,
        int32_t priority)
    {
        return SetThreadPriority(
            handle ? handle : GetCurrentThread(),
            priority) ? 1u : 0u;
    }

    uint32_t __cdecl SetAffinityImpl(
        void* handle,
        uint64_t mask)
    {
        if (mask == 0)
        {
            SetLastError(ERROR_INVALID_PARAMETER);
            return 0;
        }

        return SetThreadAffinityMask(
            handle ? handle : GetCurrentThread(),
            static_cast<DWORD_PTR>(mask)) != 0 ? 1u : 0u;
    }

    uint32_t __cdecl TryEnterCriticalImpl(void* storage)
    {
        if (!storage)
            return 0;

        return TryEnterCriticalSection(
            static_cast<CRITICAL_SECTION*>(storage)) ? 1u : 0u;
    }

    LONG ExceptionFilter(
        EXCEPTION_POINTERS* exception,
        uint32_t exitQuietly)
    {
        // 防止转储过程自身出错时递归生成转储。
        // Prevent recursive dump generation.
        static thread_local bool handling = false;

        if (handling)
            return EXCEPTION_CONTINUE_SEARCH;

        handling = true;

        uint32_t error = 0;
        if (!BlueWriteExceptionDump(exception, &error))
        {
            OutputDebugStringA(
                "[Blue] Exception dump failed; "
                "the original exception will not be ignored.\n");
        }

        handling = false;

        // 非静默模式继续异常搜索，保留原始异常和上下文。
        // Continue the original exception when quiet exit is disabled.
        return exitQuietly
            ? EXCEPTION_EXECUTE_HANDLER
            : EXCEPTION_CONTINUE_SEARCH;
    }

    // 此函数不能放入需要 C++ 栈展开的局部对象。
    // Keep this SEH function free of local C++ unwind objects.
    void __cdecl RunGuardedImpl(
        void(__cdecl* callback)(void*),
        void* context,
        uint32_t exitQuietly)
    {
        if (!callback)
        {
            OutputDebugStringA(
                "[Blue] RunGuarded received a null callback.\n");
            if (Blue::Debug::NoCoreDebug())
                return;
            Blue::Runtime::TerminateProcess(3);
        }

        __try
        {
            callback(context);
        }
        __except (
            ExceptionFilter(GetExceptionInformation(),
                Blue::Debug::NoCoreDebug() ? 0u : exitQuietly))
        {
            Blue::Runtime::TerminateProcess(3);
        }
    }

    const BlueThreadCompatAPI g_api{
        static_cast<uint32_t>(sizeof(BlueThreadCompatAPI)),
        1u,
        &Is64BitOSImpl,
        &CurrentThreadHandleImpl,
        &GetPriorityImpl,
        &SetPriorityImpl,
        &SetAffinityImpl,
        &TryEnterCriticalImpl,
        &RunGuardedImpl
    };
}

extern "C" BLUE_TIER0_API
const BlueThreadCompatAPI* __cdecl BlueThreadCompat_GetAPI(
    uint32_t version,
    uint32_t size)
{
    if (version != g_api.version || size != g_api.size)
        return nullptr;

    return &g_api;
}