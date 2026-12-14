// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#include "BlueUtilityAPI.h"
#include "include/Platform.h"

#include <ctime>
#include <cstring>
#include <limits>
#include <malloc.h>
#include <intrin.h>

#if defined(_M_IX86) && !defined(BLUE_TIER0_STATIC)
#pragma comment(linker, "/EXPORT:BlueUtility_GetAPI=_BlueUtility_GetAPI")
#endif

namespace
{
    uint32_t __cdecl LocalTime(
        int64_t unixSeconds, BlueCalendar* output)
    {
        if (!output)
            return 0;

        *output = {};

        const __time64_t timestamp =
            static_cast<__time64_t>(unixSeconds);

        tm result{};

        if (_localtime64_s(&result, &timestamp) != 0)
            return 0;

        *output =
        {
            result.tm_sec,
            result.tm_min,
            result.tm_hour,
            result.tm_mday,
            result.tm_mon,
            result.tm_year,
            result.tm_wday,
            result.tm_yday,
            result.tm_isdst
        };

        return 1;
    }

    void* __cdecl Allocate(uint64_t bytes)
    {
        if (bytes > (std::numeric_limits<size_t>::max)())
            return nullptr;

        // 零长度请求也返回可释放的分配。
        // Zero-length requests still produce a releasable allocation.
        const size_t size =
            bytes == 0 ? 1 : static_cast<size_t>(bytes);

        return _aligned_malloc(size, 16);
    }

    void __cdecl Release(void* memory)
    {
        _aligned_free(memory);
    }

    uint32_t __cdecl CompareExchange128(
        volatile void* destination,
        const uint64_t* desired,
        const uint64_t* expected)
    {
#if defined(_M_X64)
        if (!destination || !desired || !expected ||
            (reinterpret_cast<uintptr_t>(destination) & 15u) != 0)
        {
            return 0;
        }

        __int64 replacement[2]{};
        alignas(16) __int64 comparison[2]{};

        std::memcpy(replacement, desired, sizeof(replacement));
        std::memcpy(comparison, expected, sizeof(comparison));

        // 真正的原子比较交换，不使用普通读写模拟。
        // Perform a real atomic compare-exchange, not ordinary loads/stores.
        return _InterlockedCompareExchange128(
            reinterpret_cast<volatile __int64*>(destination),
            replacement[1],
            replacement[0],
            comparison) ? 1u : 0u;
#else
        // 当前的 128 位服务仅实现 Windows x64。
        // The current 128-bit operation supports Windows x64 only.
        (void)destination;
        (void)desired;
        (void)expected;
        return 0;
#endif
    }

    const BlueUtilityAPI g_api
    {
        static_cast<uint32_t>(sizeof(BlueUtilityAPI)),
        1u,
        &LocalTime,
        &Allocate,
        &Release,
        &CompareExchange128
    };
}

extern "C" BLUE_TIER0_API const BlueUtilityAPI* __cdecl
BlueUtility_GetAPI(uint32_t version, uint32_t size)
{
    if (version != g_api.version || size != g_api.size)
        return nullptr;

    return &g_api;
}