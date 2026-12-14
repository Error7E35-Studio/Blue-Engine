// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#include "BlueMemoryAPI.h"
#include "include/Platform.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <Windows.h>
#include <utility>

#include <cstddef>
#include <functional>
#include <limits>
#include <map>
#include <mutex>
#include <new>

// 当前实现对应 Windows x64。
// This implementation targets Windows x64.
#if !defined(_WIN32) || !defined(_M_X64)
#error BlueMemoryAPI currently requires Windows x64.
#endif

static_assert(
    MEMORY_ALLOCATION_ALIGNMENT >= 16,
    "Blue memory requires at least 16-byte alignment.");

namespace
{
    class MemoryState
    {
    public:
        MemoryState()
        {
            // 可增长的独立堆，不与 Source 或其他模块的分配器混用。
            // A growable private heap, independent of Source allocators.
            heap = HeapCreate(0, 0, 0);

            if (!heap)
                throw std::bad_alloc();
        }

        ~MemoryState()
        {
            // tier0 必须晚于所有使用其内存的模块卸载。
            // tier0 must outlive every module using its allocations.
            if (heap)
                HeapDestroy(heap);
        }

        MemoryState(const MemoryState&) = delete;
        MemoryState& operator=(const MemoryState&) = delete;

        void RecordFailure(uint64_t bytes)
        {
            ++stats.allocationFailures;
            stats.lastFailedBytes = bytes;
        }

        void UpdatePeak()
        {
            if (stats.liveBytes > stats.peakBytes)
                stats.peakBytes = stats.liveBytes;
        }

        HANDLE heap = nullptr;
        std::mutex mutex;

        // 元数据使用 tier0 自己的 CRT，不能给本文件接入 Source memoverride。
        // Metadata uses tier0's CRT; do not add Source memoverride to this module.
        std::map<void*, uint64_t, std::less<void*>> blocks;

        BlueMemoryStats stats{};
    };

    MemoryState& State()
    {
        static MemoryState state;
        return state;
    }

    bool ConvertSize(uint64_t bytes, SIZE_T& actual)
    {
        if (bytes > static_cast<uint64_t>(
            (std::numeric_limits<SIZE_T>::max)()))
        {
            return false;
        }

        // 实际分配至少一字节，统计仍保留调用者请求的大小。
        // Allocate at least one byte while tracking the requested size.
        actual = static_cast<SIZE_T>(bytes == 0 ? 1 : bytes);
        return true;
    }

    // 调用方必须持有 state.mutex。
    // The caller must hold state.mutex.
    void* AllocateLocked(MemoryState& state, uint64_t bytes)
    {
        SIZE_T actual = 0;

        if (!ConvertSize(bytes, actual))
        {
            state.RecordFailure(bytes);
            return nullptr;
        }

        void* memory = HeapAlloc(state.heap, 0, actual);

        if (!memory)
        {
            state.RecordFailure(bytes);
            return nullptr;
        }

        try
        {
            state.blocks.emplace(memory, bytes);
        }
        catch (...)
        {
            // 元数据分配失败也要回滚实际分配。
            // Roll back the allocation if metadata allocation fails.
            HeapFree(state.heap, 0, memory);
            state.RecordFailure(bytes);
            return nullptr;
        }

        ++state.stats.liveBlocks;
        state.stats.liveBytes += bytes;
        state.UpdatePeak();

        return memory;
    }

    uint32_t ReleaseLocked(MemoryState& state, void* memory)
    {
        if (!memory)
            return 1;

        const auto found = state.blocks.find(memory);

        if (found == state.blocks.end())
            return 0;

        const uint64_t bytes = found->second;

        if (!HeapFree(state.heap, 0, memory))
            return 0;

        state.blocks.erase(found);
        --state.stats.liveBlocks;
        state.stats.liveBytes -= bytes;

        return 1;
    }

    void* __cdecl Allocate(uint64_t bytes)
    {
        auto& state = State();
        std::lock_guard<std::mutex> lock(state.mutex);
        return AllocateLocked(state, bytes);
    }

    void* __cdecl Reallocate(void* memory, uint64_t bytes)
    {
        auto& state = State();
        std::lock_guard<std::mutex> lock(state.mutex);

        if (!memory)
            return AllocateLocked(state, bytes);

        const auto found = state.blocks.find(memory);

        if (found == state.blocks.end())
        {
            // 不向 Windows 堆传入不属于我们的指针。
            // Never pass foreign pointers to the private heap.
            return nullptr;
        }

        if (bytes == 0)
        {
            ReleaseLocked(state, memory);
            return nullptr;
        }

        SIZE_T actual = 0;

        if (!ConvertSize(bytes, actual))
        {
            state.RecordFailure(bytes);
            return nullptr;
        }

        const uint64_t previousBytes = found->second;

        void* replacement = HeapReAlloc(
            state.heap,
            0,
            memory,
            actual);

        if (!replacement)
        {
            // Windows 保留原块；记录也保持不变。
            // Windows preserves the old block; leave its record unchanged.
            state.RecordFailure(bytes);
            return nullptr;
        }

        // C++17 节点句柄让地址改变时无需重新分配元数据。
        // C++17 node handles update the address without allocating metadata.
        auto node = state.blocks.extract(found);
        node.key() = replacement;
        node.mapped() = bytes;
        state.blocks.insert(std::move(node));

        state.stats.liveBytes -= previousBytes;
        state.stats.liveBytes += bytes;
        state.UpdatePeak();

        return replacement;
    }

    uint32_t __cdecl Release(void* memory)
    {
        auto& state = State();
        std::lock_guard<std::mutex> lock(state.mutex);
        return ReleaseLocked(state, memory);
    }

    uint32_t __cdecl GetSize(const void* memory, uint64_t* bytes)
    {
        if (!bytes)
            return 0;

        *bytes = 0;

        if (!memory)
            return 0;

        auto& state = State();
        std::lock_guard<std::mutex> lock(state.mutex);

        const auto found =
            state.blocks.find(const_cast<void*>(memory));

        if (found == state.blocks.end())
            return 0;

        *bytes = found->second;
        return 1;
    }

    uint32_t __cdecl Owns(const void* memory)
    {
        if (!memory)
            return 0;

        auto& state = State();
        std::lock_guard<std::mutex> lock(state.mutex);

        return state.blocks.find(const_cast<void*>(memory))
            != state.blocks.end() ? 1u : 0u;
    }

    uint32_t __cdecl GetStats(BlueMemoryStats* output)
    {
        if (!output)
            return 0;

        auto& state = State();
        std::lock_guard<std::mutex> lock(state.mutex);

        *output = state.stats;
        return 1;
    }

    uint32_t __cdecl ValidateHeap()
    {
        auto& state = State();
        std::lock_guard<std::mutex> lock(state.mutex);

        return HeapValidate(state.heap, 0, nullptr) ? 1u : 0u;
    }

    uint64_t __cdecl Compact()
    {
        auto& state = State();
        std::lock_guard<std::mutex> lock(state.mutex);

        return static_cast<uint64_t>(
            HeapCompact(state.heap, 0));
    }

    const BlueMemoryAPI g_api
    {
        static_cast<uint32_t>(sizeof(BlueMemoryAPI)),
        1u,
        &Allocate,
        &Reallocate,
        &Release,
        &GetSize,
        &Owns,
        &GetStats,
        &ValidateHeap,
        &Compact
    };
}

// 只导出 Blue 服务发现入口。
// Export only the Blue service discovery entry point.
extern "C" BLUE_TIER0_API
const BlueMemoryAPI* __cdecl BlueMemory_GetAPI(
    uint32_t version,
    uint32_t size)
{
    if (version != 1u || size != sizeof(BlueMemoryAPI))
        return nullptr;

    try
    {
        // 查询成功意味着底层堆已经初始化。
        // Successful discovery means the underlying heap is initialized.
        (void)State();
        return &g_api;
    }
    catch (...)
    {
        return nullptr;
    }
}