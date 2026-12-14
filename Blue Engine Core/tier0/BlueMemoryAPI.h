// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once

#include <cstdint>

// Blue 自己的内存统计。
// Blue-owned allocation statistics.
struct BlueMemoryStats
{
    uint64_t liveBlocks;
    uint64_t liveBytes;
    uint64_t peakBytes;
    uint64_t allocationFailures;
    uint64_t lastFailedBytes;
};

struct BlueMemoryAPI
{
    uint32_t size;
    uint32_t version;

    // 分配失败返回 nullptr。零字节分配仍返回可释放的独立地址。
    // Failure returns nullptr. Zero-size allocations remain independently freeable.
    void* (__cdecl* Allocate)(uint64_t bytes);

    // nullptr 等同 Allocate；bytes==0 时释放原块并返回 nullptr。
    // nullptr means Allocate; bytes==0 frees an existing block.
    // 其他情况下失败保留原块。
    // Otherwise, failure preserves the original allocation.
    void* (__cdecl* Reallocate)(void* memory, uint64_t bytes);

    // nullptr 可以释放；非本服务的地址返回 0。
    // nullptr is accepted; foreign pointers return zero.
    uint32_t(__cdecl* Release)(void* memory);

    // 成功返回 1，并写入请求的分配大小。
    // Return one and write the requested allocation size on success.
    uint32_t(__cdecl* GetSize)(const void* memory, uint64_t* bytes);

    uint32_t(__cdecl* Owns)(const void* memory);
    uint32_t(__cdecl* GetStats)(BlueMemoryStats* output);

    uint32_t(__cdecl* ValidateHeap)();

    // 返回整理后最大的连续空闲块大小，不保证能立即分配该大小。
    // Return the largest free block after compaction, not an allocation guarantee.
    uint64_t(__cdecl* Compact)();
};

using BlueMemoryGetAPIFn =
const BlueMemoryAPI* (__cdecl*)(uint32_t version, uint32_t size);