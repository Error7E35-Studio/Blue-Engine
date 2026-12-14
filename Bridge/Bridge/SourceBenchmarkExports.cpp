// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

#include "BridgeExport.h"

#include <atomic>

namespace
{
    // Benchmark 模式状态由 Bridge 保存。
    // Bridge owns the benchmark mode state.
    std::atomic<bool> g_benchmarkMode{ false };
}

extern "C" BLUE_BRIDGE_API void Plat_SetBenchmarkMode(bool enabled)
{
    g_benchmarkMode.store(enabled, std::memory_order_release);
}

extern "C" BLUE_BRIDGE_API bool Plat_IsInBenchmarkMode()
{
    return g_benchmarkMode.load(std::memory_order_acquire);
}