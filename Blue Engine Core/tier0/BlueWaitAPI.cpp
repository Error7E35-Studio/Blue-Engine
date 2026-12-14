// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#include "BlueWaitAPI.h"
#include "include/Platform.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <Windows.h>

#if defined(_M_IX86) && !defined(BLUE_TIER0_STATIC)
#pragma comment(linker, "/EXPORT:BlueWait_GetAPI=_BlueWait_GetAPI")
#endif

namespace
{
    BlueWaitStatus __cdecl Wait(
        uint32_t count,
        void* const* handles,
        uint32_t waitAll,
        uint32_t timeoutMilliseconds,
        uint32_t* resultIndex)
    {
        if (resultIndex)
            *resultIndex = 0;

        if (!handles || count == 0 ||
            count > MAXIMUM_WAIT_OBJECTS)
        {
            SetLastError(ERROR_INVALID_PARAMETER);
            return BlueWaitStatus::Failed;
        }

        HANDLE nativeHandles[MAXIMUM_WAIT_OBJECTS]{};

        for (uint32_t i = 0; i < count; ++i)
            nativeHandles[i] = handles[i];

        const DWORD result = WaitForMultipleObjects(
            count,
            nativeHandles,
            waitAll ? TRUE : FALSE,
            timeoutMilliseconds);

        if (result == WAIT_FAILED)
            return BlueWaitStatus::Failed;

        if (result == WAIT_TIMEOUT)
            return BlueWaitStatus::Timeout;

        if (result >= WAIT_ABANDONED_0 &&
            result < WAIT_ABANDONED_0 + count)
        {
            if (resultIndex)
                *resultIndex = result - WAIT_ABANDONED_0;

            return BlueWaitStatus::Abandoned;
        }

        if (result >= WAIT_OBJECT_0 &&
            result < WAIT_OBJECT_0 + count)
        {
            if (resultIndex)
                *resultIndex = result - WAIT_OBJECT_0;

            return BlueWaitStatus::Signaled;
        }

        SetLastError(ERROR_INVALID_DATA);
        return BlueWaitStatus::Failed;
    }

    const BlueWaitAPI g_waitAPI
    {
        static_cast<uint32_t>(sizeof(BlueWaitAPI)),
        1u,
        &Wait
    };
}

// 通用 Blue 等待服务，Source 返回值转换由桥接负责。
// Generic Blue waiting service; Bridge translates Source return values.
extern "C" BLUE_TIER0_API const BlueWaitAPI* __cdecl
BlueWait_GetAPI(uint32_t version, uint32_t size)
{
    if (version != g_waitAPI.version ||
        size != g_waitAPI.size)
    {
        return nullptr;
    }

    return &g_waitAPI;
}