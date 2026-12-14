// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#include "BlueSyncAPI.h"
#include "include/Platform.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <Windows.h>
#include <intrin.h>

#if defined(_M_IX86) && !defined(BLUE_TIER0_STATIC)
#pragma comment(linker, "/EXPORT:BlueSync_GetAPI=_BlueSync_GetAPI")
#endif

namespace
{
    void __cdecl EnterCritical(void* storage)
    {
        EnterCriticalSection(
            static_cast<CRITICAL_SECTION*>(storage));
    }

    uint32_t __cdecl SignalEvent(void* handle)
    {
        return SetEvent(static_cast<HANDLE>(handle)) ? 1u : 0u;
    }

    uint32_t __cdecl CloseObject(void* handle)
    {
        return CloseHandle(static_cast<HANDLE>(handle)) ? 1u : 0u;
    }

    uint64_t __cdecl CompareExchange64(
        volatile uint64_t* address,
        uint64_t desired,
        uint64_t expected)
    {
        return static_cast<uint64_t>(
            _InterlockedCompareExchange64(
                reinterpret_cast<volatile __int64*>(address),
                static_cast<__int64>(desired),
                static_cast<__int64>(expected)));
    }

    int32_t __cdecl Add32(
        volatile int32_t* address,
        int32_t amount)
    {
        static_assert(sizeof(long) == sizeof(int32_t));

        return static_cast<int32_t>(
            _InterlockedExchangeAdd(
                reinterpret_cast<volatile long*>(address),
                static_cast<long>(amount)));
    }

    const BlueSyncAPI g_syncAPI
    {
        static_cast<uint32_t>(sizeof(BlueSyncAPI)),
        1u,
        &EnterCritical,
        &SignalEvent,
        &CloseObject,
        &CompareExchange64,
        &Add32
    };
}

extern "C" BLUE_TIER0_API const BlueSyncAPI* __cdecl
BlueSync_GetAPI(uint32_t version, uint32_t size)
{
    if (version != g_syncAPI.version ||
        size != g_syncAPI.size)
    {
        return nullptr;
    }

    return &g_syncAPI;
}