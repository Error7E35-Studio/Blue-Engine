// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once

#include <cstdint>

// Blue 自有同步原语接口，不包含 Source 类。
// Blue-owned synchronization primitives without Source classes.
struct BlueSyncAPI
{
    uint32_t size;
    uint32_t version;

    // 接收 Windows HAL 管理的临界区存储。
    // Accept critical-section storage managed by the Windows HAL.
    void(__cdecl* EnterCritical)(void* storage);

    uint32_t(__cdecl* SignalEvent)(void* handle);
    uint32_t(__cdecl* CloseObject)(void* handle);

    // 返回交换前的值；地址必须满足对应原子操作的对齐要求。
    // Return the previous value; addresses must be properly aligned.
    uint64_t(__cdecl* CompareExchange64)(
        volatile uint64_t* address,
        uint64_t desired,
        uint64_t expected);

    int32_t(__cdecl* Add32)(
        volatile int32_t* address,
        int32_t amount);
};

using BlueSyncGetAPIFn = const BlueSyncAPI* (__cdecl*)(
    uint32_t version,
    uint32_t size);