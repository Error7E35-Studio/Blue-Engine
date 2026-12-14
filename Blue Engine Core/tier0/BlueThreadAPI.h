// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once

#include <cstdint>

// Blue 自有线程回调，不依赖 Source SDK 类型。
// Blue-owned thread callback, independent of Source SDK types.
using BlueThreadEntry = uintptr_t(__cdecl*)(void*);

struct BlueThreadAPI
{
    uint32_t size;
    uint32_t version;

    // 返回拥有的线程句柄；失败返回 nullptr。
    // Returns an owned thread handle, or nullptr on failure.
    void* (__cdecl* Create)(
        BlueThreadEntry entry,
        void* context,
        uint32_t stackBytes,
        uint64_t* threadId);

    // 只释放句柄，不终止线程，也不等待线程退出。
    // Releases the handle without terminating or joining the thread.
    uint32_t(__cdecl* Release)(void* handle);
};

using BlueThreadGetAPIFn = const BlueThreadAPI* (__cdecl*)(
    uint32_t version,
    uint32_t size);