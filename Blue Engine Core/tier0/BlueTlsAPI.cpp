// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#include "BlueTlsAPI.h"
#include "include/Platform.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <Windows.h>

#if defined(_M_IX86) && !defined(BLUE_TIER0_STATIC)
#pragma comment(linker, "/EXPORT:BlueTls_GetAPI=_BlueTls_GetAPI")
#endif

namespace
{
    uint32_t __cdecl Allocate(uint32_t* index)
    {
        if (!index)
        {
            SetLastError(ERROR_INVALID_PARAMETER);
            return 0;
        }

        const DWORD slot = TlsAlloc();
        *index = static_cast<uint32_t>(slot);

        return slot != TLS_OUT_OF_INDEXES ? 1u : 0u;
    }

    uint32_t __cdecl Release(uint32_t index)
    {
        // 只释放槽位，不释放调用者存储的对象。
        // Release the slot, not the caller-owned stored object.
        return TlsFree(index) ? 1u : 0u;
    }

    uint32_t __cdecl Read(uint32_t index, void** value)
    {
        if (!value)
        {
            SetLastError(ERROR_INVALID_PARAMETER);
            return 0;
        }

        *value = nullptr;

        // nullptr 是合法存储值，不能单凭空指针判断失败。
        // A null pointer is a valid stored value, not necessarily a failure.
        SetLastError(ERROR_SUCCESS);
        void* result = TlsGetValue(index);
        const DWORD error = GetLastError();

        if (!result && error != ERROR_SUCCESS)
            return 0;

        *value = result;
        return 1;
    }

    uint32_t __cdecl Write(uint32_t index, void* value)
    {
        return TlsSetValue(index, value) ? 1u : 0u;
    }

    const BlueTlsAPI g_tlsAPI
    {
        static_cast<uint32_t>(sizeof(BlueTlsAPI)),
        1u,
        &Allocate,
        &Release,
        &Read,
        &Write
    };
}

// Blue 通用接口，不暴露 Source 的 CThreadLocalBase。
// Generic Blue interface; does not expose Source's CThreadLocalBase.
extern "C" BLUE_TIER0_API const BlueTlsAPI* __cdecl
BlueTls_GetAPI(uint32_t version, uint32_t size)
{
    if (version != g_tlsAPI.version || size != g_tlsAPI.size)
        return nullptr;

    return &g_tlsAPI;
}