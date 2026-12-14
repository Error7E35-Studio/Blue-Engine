// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

// 使用原生 Blue 内存服务，保持跨 DLL 的 C++ 容器分配/释放一致。
// Use the native Blue allocator on both sides of C++ container boundaries.
// Include once in each participating module; no Source SDK dependency.
#include "BlueMemoryAPI.h"
#include "BlueTier0API.h"
#include <Windows.h>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <limits>
#include <new>

namespace
{
const BlueMemoryAPI *Memory() noexcept
{
    static const BlueMemoryAPI *api = []() noexcept -> const BlueMemoryAPI * {
        HMODULE module = nullptr;
        if (!GetModuleHandleExW(0, L"tier0.dll", &module))
            return nullptr;
        const auto query = reinterpret_cast<BlueMemoryGetAPIFn>(GetProcAddress(module, "BlueMemory_GetAPI"));
        const auto *result = query ? query(1, sizeof(BlueMemoryAPI)) : nullptr;
        if (!result || result->version != 1 || result->size != sizeof(*result) || !result->Allocate ||
            !result->Release)
        {
            FreeLibrary(module);
            return nullptr;
        }
        // 进程生命期内保留模块引用，覆盖使用方的静态对象析构。
        // Retain the module through module static destruction.
        return result;
    }();
    return api;
}

[[noreturn]] void InvalidRelease() noexcept
{
    OutputDebugStringA("[BlueMemory] C++ delete received a foreign pointer or a corrupted allocation.\n");
    // 堆损坏不能直接 abort：经 tier0 的统一退出转交 Engine 崩溃界面。
    // Heap corruption must not abort directly; route through tier0 so Engine's
    // crash screen sees it.
    using GetApi = const BlueTier0API *(__cdecl *)(uint32_t, uint32_t);

    if (HMODULE tier0 = GetModuleHandleW(L"tier0.dll"))
    {
        const auto query = reinterpret_cast<GetApi>(
            GetProcAddress(tier0, "BlueTier0_GetAPI"));

        if (query)
        {
            const auto *api = query(1u, static_cast<uint32_t>(sizeof(BlueTier0API)));
            if (api && api->size == sizeof(BlueTier0API) && api->TerminateProcess)
                api->TerminateProcess(3);
        }
    }

    ::TerminateProcess(::GetCurrentProcess(), 3u);
    std::_Exit(3);
}

void *Allocate(size_t bytes)
{
    for (;;)
    {
        const auto *api = Memory();
        if (api)
            if (void *result = api->Allocate(bytes ? bytes : 1))
                return result;
        const auto handler = std::get_new_handler();
        if (!handler)
            throw std::bad_alloc();
        handler();
    }
}

void Release(void *memory) noexcept
{
    if (!memory)
        return;
    const auto *api = Memory();
    if (!api || !api->Release(memory))
        InvalidRelease();
}

struct AlignmentHeader
{
    uintptr_t cookie;
    void *original;
};
constexpr uintptr_t kAlignedCookie = uintptr_t(0x424c5545414c4947ull);

void *AllocateAligned(size_t bytes, size_t alignment)
{
    if (!alignment || (alignment & (alignment - 1)) != 0 ||
        alignment > (std::numeric_limits<size_t>::max)() - sizeof(AlignmentHeader) ||
        bytes > (std::numeric_limits<size_t>::max)() - alignment - sizeof(AlignmentHeader))
        throw std::bad_alloc();
    void *original = Allocate(bytes + alignment + sizeof(AlignmentHeader));
    const auto address = (reinterpret_cast<uintptr_t>(original) + sizeof(AlignmentHeader) + alignment - 1) &
                         ~(uintptr_t(alignment) - 1);
    auto *header = reinterpret_cast<AlignmentHeader *>(address) - 1;
    header->cookie = kAlignedCookie ^ address;
    header->original = original;
    return reinterpret_cast<void *>(address);
}

void ReleaseAligned(void *memory) noexcept
{
    if (!memory)
        return;
    const auto *header = static_cast<AlignmentHeader *>(memory) - 1;
    if (header->cookie != (kAlignedCookie ^ reinterpret_cast<uintptr_t>(memory)))
        InvalidRelease();
    Release(header->original);
}
} // namespace

void *operator new(size_t bytes)
{
    return Allocate(bytes);
}
void *operator new[](size_t bytes)
{
    return Allocate(bytes);
}
void operator delete(void *memory) noexcept
{
    Release(memory);
}
void operator delete[](void *memory) noexcept
{
    Release(memory);
}
void operator delete(void *memory, size_t) noexcept
{
    Release(memory);
}
void operator delete[](void *memory, size_t) noexcept
{
    Release(memory);
}

void *operator new(size_t bytes, const std::nothrow_t &) noexcept
{
    try
    {
        return Allocate(bytes);
    }
    catch (...)
    {
        return nullptr;
    }
}
void *operator new[](size_t bytes, const std::nothrow_t &) noexcept
{
    try
    {
        return Allocate(bytes);
    }
    catch (...)
    {
        return nullptr;
    }
}
void operator delete(void *memory, const std::nothrow_t &) noexcept
{
    Release(memory);
}
void operator delete[](void *memory, const std::nothrow_t &) noexcept
{
    Release(memory);
}

void *operator new(size_t bytes, std::align_val_t alignment)
{
    return AllocateAligned(bytes, size_t(alignment));
}
void *operator new[](size_t bytes, std::align_val_t alignment)
{
    return AllocateAligned(bytes, size_t(alignment));
}
void operator delete(void *memory, std::align_val_t) noexcept
{
    ReleaseAligned(memory);
}
void operator delete[](void *memory, std::align_val_t) noexcept
{
    ReleaseAligned(memory);
}
void operator delete(void *memory, size_t, std::align_val_t) noexcept
{
    ReleaseAligned(memory);
}
void operator delete[](void *memory, size_t, std::align_val_t) noexcept
{
    ReleaseAligned(memory);
}
void *operator new(size_t bytes, std::align_val_t alignment, const std::nothrow_t &) noexcept
{
    try
    {
        return AllocateAligned(bytes, size_t(alignment));
    }
    catch (...)
    {
        return nullptr;
    }
}
void *operator new[](size_t bytes, std::align_val_t alignment, const std::nothrow_t &) noexcept
{
    try
    {
        return AllocateAligned(bytes, size_t(alignment));
    }
    catch (...)
    {
        return nullptr;
    }
}
void operator delete(void *memory, std::align_val_t, const std::nothrow_t &) noexcept
{
    ReleaseAligned(memory);
}
void operator delete[](void *memory, std::align_val_t, const std::nothrow_t &) noexcept
{
    ReleaseAligned(memory);
}
