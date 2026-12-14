// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once

#include <cstdint>

// Blue 自有线程兼容服务，不包含 Source 类型。
// Blue-owned services without Source types.
struct BlueThreadCompatAPI
{
    uint32_t size;
    uint32_t version;

    uint32_t(__cdecl* Is64BitOS)();
    void* (__cdecl* CurrentThreadHandle)();

    int32_t(__cdecl* GetPriority)(void* handle);
    uint32_t(__cdecl* SetPriority)(void* handle, int32_t priority);
    uint32_t(__cdecl* SetAffinity)(void* handle, uint64_t mask);

    uint32_t(__cdecl* TryEnterCritical)(void* storage);

    void(__cdecl* RunGuarded)(
        void(__cdecl* callback)(void*),
        void* context,
        uint32_t exitQuietly);
};