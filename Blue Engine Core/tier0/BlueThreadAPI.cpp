// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#include "BlueThreadAPI.h"
#include "include/Platform.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <Windows.h>
#include <process.h>
#include <memory>
#include <new>

#if defined(_M_IX86) && !defined(BLUE_TIER0_STATIC)
#pragma comment(linker, "/EXPORT:BlueThread_GetAPI=_BlueThread_GetAPI")
#endif

namespace
{
    struct ThreadStart
    {
        BlueThreadEntry entry;
        void* context;
    };

    unsigned __stdcall RunThread(void* argument)
    {
        // 启动包在 Blue 模块内分配并释放。
        // Allocate and free the startup packet inside the Blue module.
        std::unique_ptr<ThreadStart> start(
            static_cast<ThreadStart*>(argument));

        const BlueThreadEntry entry = start->entry;
        void* context = start->context;
        start.reset();

        // Windows 原生线程退出码为 32 位。
        // Native Windows thread exit codes are 32-bit.
        return static_cast<unsigned>(entry(context));
    }

    void* __cdecl Create(
        BlueThreadEntry entry,
        void* context,
        uint32_t stackBytes,
        uint64_t* threadId)
    {
        if (threadId)
            *threadId = 0;

        if (!entry)
        {
            SetLastError(ERROR_INVALID_PARAMETER);
            return nullptr;
        }

        auto* start = new (std::nothrow) ThreadStart{ entry, context };

        if (!start)
        {
            SetLastError(ERROR_NOT_ENOUGH_MEMORY);
            return nullptr;
        }

        unsigned nativeId = 0;

        // 使用 CRT 线程入口，正确管理线程局部 CRT 状态。
        // Use the CRT thread entry to manage per-thread CRT state.
        const uintptr_t handle = _beginthreadex(
            nullptr,
            static_cast<unsigned>(stackBytes),
            &RunThread,
            start,
            0,
            &nativeId);

        if (!handle)
        {
            delete start;
            return nullptr;
        }

        // 启动成功后 start 已由线程接管，不得再次访问。
        // The worker owns start after successful creation.
        if (threadId)
            *threadId = static_cast<uint64_t>(nativeId);

        return reinterpret_cast<void*>(handle);
    }

    uint32_t __cdecl Release(void* handle)
    {
        if (!handle || handle == INVALID_HANDLE_VALUE)
        {
            SetLastError(ERROR_INVALID_HANDLE);
            return 0;
        }

        return CloseHandle(static_cast<HANDLE>(handle)) ? 1u : 0u;
    }

    const BlueThreadAPI g_api
    {
        static_cast<uint32_t>(sizeof(BlueThreadAPI)),
        1u,
        &Create,
        &Release
    };
}

// Blue 通用线程服务查询入口。
// Generic Blue thread service discovery.
extern "C" BLUE_TIER0_API const BlueThreadAPI* __cdecl
BlueThread_GetAPI(uint32_t version, uint32_t size)
{
    if (version != g_api.version || size != g_api.size)
        return nullptr;

    return &g_api;
}