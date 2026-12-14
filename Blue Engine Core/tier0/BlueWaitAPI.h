// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once

#include <cstdint>

// Blue 自有等待结果，不向调用者暴露 Windows 常量。
// Blue-owned wait results, independent of Windows constants.
enum class BlueWaitStatus : uint32_t
{
    Failed = 0,
    Signaled,
    Abandoned,
    Timeout
};

struct BlueWaitAPI
{
    uint32_t size;
    uint32_t version;

    // 句柄仅借用。等待期间不得关闭这些句柄。
    // Handles are borrowed and must remain open throughout the wait.
    BlueWaitStatus(__cdecl* Wait)(
        uint32_t count,
        void* const* handles,
        uint32_t waitAll,
        uint32_t timeoutMilliseconds,
        uint32_t* resultIndex);
};

using BlueWaitGetAPIFn = const BlueWaitAPI* (__cdecl*)(
    uint32_t version,
    uint32_t size);