// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once

#include <cstdint>

// Blue 自己的周期计时服务。
// Blue-owned cycle timing service.
struct BlueClockAPI
{
    uint32_t size;
    uint32_t version;

    // 成功返回 1，输出 TSC 每秒计数。
    // Return one on success and write TSC ticks per second.
    uint32_t(__cdecl* GetFrequency)(uint64_t* frequency);

    // 返回当前 TSC 周期计数。
    // Return the current TSC counter.
    uint64_t(__cdecl* ReadCycles)();
};

using BlueClockGetAPIFn =
const BlueClockAPI* (__cdecl*)(uint32_t version, uint32_t size);