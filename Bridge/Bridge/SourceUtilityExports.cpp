// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

#include "BridgeExport.h"
#include "BlueTier0Binding.h"
#include "../../Blue Engine Core/tier0/BlueUtilityAPI.h"

#include <ctime>
#include <cstring>
#include <vector>

#if defined(_M_X64)
#include <emmintrin.h>
#endif

namespace
{
    const BlueUtilityAPI& Utilities()
    {
        static const BlueUtilityAPI* api = []() -> const BlueUtilityAPI*
            {
                HMODULE module = nullptr;

                if (!GetModuleHandleExW(0, L"tier0.dll", &module))
                    BlueTier0Binding::Fail("Blue tier0.dll is not loaded.");

                const auto query = reinterpret_cast<BlueUtilityGetAPIFn>(
                    GetProcAddress(module, "BlueUtility_GetAPI"));

                if (!query)
                    BlueTier0Binding::Fail("BlueUtility_GetAPI is missing.");

                const BlueUtilityAPI* result = query(
                    1u, static_cast<uint32_t>(sizeof(BlueUtilityAPI)));

                if (!result ||
                    result->version != 1u ||
                    result->size != sizeof(BlueUtilityAPI) ||
                    !result->LocalTime ||
                    !result->Allocate ||
                    !result->Release ||
                    !result->CompareExchange128)
                {
                    BlueTier0Binding::Fail("Blue utility API is incompatible.");
                }

                // 保留模块引用，保证内存释放函数始终有效。
                // Retain the module reference to keep release functions valid.
                return result;
            }();

        return *api;
    }

    struct ScratchAllocation
    {
        void* memory;
        void(__cdecl* release)(void*);
    };

    struct ScratchStack
    {
        std::vector<ScratchAllocation> allocations;

        ~ScratchStack()
        {
            // 线程退出时释放尚未归还的临时分配。
            // Release outstanding temporary allocations on thread exit.
            while (!allocations.empty())
            {
                const ScratchAllocation item = allocations.back();
                allocations.pop_back();
                item.release(item.memory);
            }
        }
    };

    // 临时分配按线程隔离，并按后进先出的顺序释放。
    // Temporary allocations are per-thread and released in LIFO order.
    thread_local ScratchStack g_scratch;
}

extern "C" BLUE_BRIDGE_API tm* __cdecl
Plat_localtime(const time_t* timestamp, tm* output)
{
    if (!timestamp || !output)
        return nullptr;

    BlueCalendar calendar{};

    if (!Utilities().LocalTime(
        static_cast<int64_t>(*timestamp), &calendar))
    {
        return nullptr;
    }

    *output = {};
    output->tm_sec = calendar.second;
    output->tm_min = calendar.minute;
    output->tm_hour = calendar.hour;
    output->tm_mday = calendar.day;
    output->tm_mon = calendar.month;
    output->tm_year = calendar.year;
    output->tm_wday = calendar.weekDay;
    output->tm_yday = calendar.yearDay;
    output->tm_isdst = calendar.daylight;

    return output;
}

extern "C" BLUE_BRIDGE_API void* __cdecl
MemAllocScratch(int bytes)
{
    if (bytes < 0)
        BlueTier0Binding::Fail("MemAllocScratch received a negative size.");

    const BlueUtilityAPI& api = Utilities();
    void* memory = api.Allocate(static_cast<uint64_t>(bytes));

    if (!memory)
        BlueTier0Binding::Fail("MemAllocScratch allocation failed.");

    try
    {
        g_scratch.allocations.push_back({ memory, api.Release });
    }
    catch (...)
    {
        api.Release(memory);
        BlueTier0Binding::Fail("Unable to track scratch allocation.");
    }

    return memory;
}

extern "C" BLUE_BRIDGE_API void __cdecl
MemFreeScratch()
{
    if (g_scratch.allocations.empty())
    {
        BlueTier0Binding::Fail(
            "MemFreeScratch has no matching allocation on this thread.");
    }

    const ScratchAllocation item = g_scratch.allocations.back();
    g_scratch.allocations.pop_back();

    item.release(item.memory);
}

#if defined(_M_X64)

// 签名对应 SDK 的 int128（__m128i）接口。
// Signature matches the SDK int128 (__m128i) interface.
extern "C" BLUE_BRIDGE_API bool __cdecl
ThreadInterlockedAssignIf128(
    volatile __m128i* destination,
    const __m128i& desired,
    const __m128i& expected)
{
    if (!destination ||
        (reinterpret_cast<uintptr_t>(destination) & 15u) != 0)
    {
        BlueTier0Binding::Fail(
            "ThreadInterlockedAssignIf128 requires a 16-byte-aligned destination.");
    }

    uint64_t desiredWords[2]{};
    uint64_t expectedWords[2]{};

    std::memcpy(desiredWords, &desired, sizeof(desiredWords));
    std::memcpy(expectedWords, &expected, sizeof(expectedWords));

    return Utilities().CompareExchange128(
        destination, desiredWords, expectedWords) != 0;
}
#endif