// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once

#include <cstdint>

// Blue 自有线程宿主服务，不包含 Source 类型。
// Blue-owned thread host services without Source types.
struct BlueThreadHostAPI
{
    uint32_t size;
    uint32_t version;

    void* (__cdecl* CreateEventObject)(uint32_t manualReset);
    uint32_t(__cdecl* ResetEventObject)(void*);
    uint32_t(__cdecl* SignalEventObject)(void*);
    uint32_t(__cdecl* CloseObject)(void*);
    void* (__cdecl* DuplicateObject)(void*);

    uint32_t(__cdecl* InitializeCritical)(void*);
    void(__cdecl* DeleteCritical)(void*);
    void(__cdecl* EnterCritical)(void*);
    void(__cdecl* LeaveCritical)(void*);

    int32_t(__cdecl* GetPriority)(void*);
    uint32_t(__cdecl* SetPriority)(void*, int32_t);
};

using BlueThreadHostGetAPIFn =
const BlueThreadHostAPI* (__cdecl*)(uint32_t, uint32_t);