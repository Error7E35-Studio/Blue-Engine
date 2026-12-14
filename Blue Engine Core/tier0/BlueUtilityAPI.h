// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once

#include <cstdint>

// Blue 自有日历数据，字段含义与 C 日历约定一致。
// Blue-owned calendar data using C calendar conventions.
struct BlueCalendar
{
    int32_t second;
    int32_t minute;
    int32_t hour;
    int32_t day;
    int32_t month;       // 0..11
    int32_t year;        // Years since 1900
    int32_t weekDay;     // Sunday = 0
    int32_t yearDay;     // 0..365
    int32_t daylight;
};

struct BlueUtilityAPI
{
    uint32_t size;
    uint32_t version;

    uint32_t(__cdecl* LocalTime)(
        int64_t unixSeconds, BlueCalendar* output);

    // 内存必须由同一服务释放；保证至少 16 字节对齐。
    // Release through this service; memory is at least 16-byte aligned.
    void* (__cdecl* Allocate)(uint64_t bytes);
    void(__cdecl* Release)(void* memory);

    // 两个 uint64_t 按低位、高位排列；目标必须 16 字节对齐。
    // Words are ordered low then high; destination must be 16-byte aligned.
    uint32_t(__cdecl* CompareExchange128)(
        volatile void* destination,
        const uint64_t* desired,
        const uint64_t* expected);
};

using BlueUtilityGetAPIFn = const BlueUtilityAPI* (__cdecl*)(
    uint32_t version, uint32_t size);