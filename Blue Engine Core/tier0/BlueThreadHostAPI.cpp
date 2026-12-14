// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#include "BlueThreadHostAPI.h"
#include "include/Platform.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <Windows.h>

#if defined(_M_IX86) && !defined(BLUE_TIER0_STATIC)
#pragma comment(linker, "/EXPORT:BlueThreadHost_GetAPI=_BlueThreadHost_GetAPI")
#endif

namespace
{
    void* __cdecl CreateEventObject(uint32_t manualReset)
    {
        return CreateEventW(
            nullptr, manualReset ? TRUE : FALSE, FALSE, nullptr);
    }

    uint32_t __cdecl ResetEventObject(void* handle)
    {
        return ResetEvent(handle) ? 1u : 0u;
    }

    uint32_t __cdecl SignalEventObject(void* handle)
    {
        return SetEvent(handle) ? 1u : 0u;
    }

    uint32_t __cdecl CloseObject(void* handle)
    {
        return CloseHandle(handle) ? 1u : 0u;
    }

    void* __cdecl DuplicateObject(void* handle)
    {
        HANDLE duplicate = nullptr;

        if (!DuplicateHandle(
            GetCurrentProcess(),
            handle,
            GetCurrentProcess(),
            &duplicate,
            0,
            FALSE,
            DUPLICATE_SAME_ACCESS))
        {
            return nullptr;
        }

        return duplicate;
    }

    uint32_t __cdecl InitializeCritical(void* storage)
    {
        return InitializeCriticalSectionEx(
            static_cast<CRITICAL_SECTION*>(storage), 0, 0) ? 1u : 0u;
    }

    void __cdecl DeleteCritical(void* storage)
    {
        DeleteCriticalSection(
            static_cast<CRITICAL_SECTION*>(storage));
    }

    void __cdecl EnterCritical(void* storage)
    {
        EnterCriticalSection(
            static_cast<CRITICAL_SECTION*>(storage));
    }

    void __cdecl LeaveCritical(void* storage)
    {
        LeaveCriticalSection(
            static_cast<CRITICAL_SECTION*>(storage));
    }

    int32_t __cdecl GetPriority(void* handle)
    {
        return GetThreadPriority(handle);
    }

    uint32_t __cdecl SetPriority(void* handle, int32_t priority)
    {
        return SetThreadPriority(handle, priority) ? 1u : 0u;
    }

    const BlueThreadHostAPI g_api
    {
        static_cast<uint32_t>(sizeof(BlueThreadHostAPI)),
        1u,
        &CreateEventObject,
        &ResetEventObject,
        &SignalEventObject,
        &CloseObject,
        &DuplicateObject,
        &InitializeCritical,
        &DeleteCritical,
        &EnterCritical,
        &LeaveCritical,
        &GetPriority,
        &SetPriority
    };
}

extern "C" BLUE_TIER0_API const BlueThreadHostAPI* __cdecl
BlueThreadHost_GetAPI(uint32_t version, uint32_t size)
{
    return version == g_api.version && size == g_api.size
        ? &g_api : nullptr;
}