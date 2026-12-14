// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#include "BlueClockAPI.h"
#include "include/Platform.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <Windows.h>
#include <intrin.h>

#include <algorithm>
#include <cstdint>

#if !defined(_M_X64)
#error BlueClockAPI currently requires Windows x64.
#endif

namespace
{
    uint64_t __cdecl ReadCycles()
    {
        // 阻止周围指令跨越读周期操作。
        // Order surrounding instructions around the counter read.
        _mm_lfence();
        const uint64_t value = __rdtsc();
        _mm_lfence();
        return value;
    }

    bool HasInvariantTsc()
    {
        int registers[4]{};

        __cpuid(registers, 0x80000000);

        if (static_cast<uint32_t>(registers[0]) < 0x80000007u)
            return false;

        __cpuid(registers, 0x80000007);

        return
            (static_cast<uint32_t>(registers[3]) & (1u << 8)) != 0;
    }

    bool PlausibleFrequency(uint64_t frequency)
    {
        return frequency >= 1000000ull &&
            frequency <= 10000000000000ull;
    }

    uint64_t FrequencyFromCpuId()
    {
        int registers[4]{};
        __cpuid(registers, 0);

        if (registers[0] < 0x15)
            return 0;

        __cpuidex(registers, 0x15, 0);

        const uint64_t denominator =
            static_cast<uint32_t>(registers[0]);

        const uint64_t numerator =
            static_cast<uint32_t>(registers[1]);

        const uint64_t crystalHz =
            static_cast<uint32_t>(registers[2]);

        if (!denominator || !numerator || !crystalHz)
            return 0;

        const uint64_t frequency =
            crystalHz * numerator / denominator;

        return PlausibleFrequency(frequency) ? frequency : 0;
    }

    // 测量时固定当前线程到一个逻辑处理器。
    // Pin the measuring thread to one logical processor.
    class ScopedAffinity
    {
    public:
        ScopedAffinity()
        {
            PROCESSOR_NUMBER processor{};
            GetCurrentProcessorNumberEx(&processor);

            if (processor.Number >= sizeof(KAFFINITY) * 8)
                return;

            GROUP_AFFINITY selected{};
            selected.Group = processor.Group;
            selected.Mask =
                static_cast<KAFFINITY>(1) << processor.Number;

            m_active = SetThreadGroupAffinity(
                GetCurrentThread(),
                &selected,
                &m_previous) != FALSE;
        }

        ~ScopedAffinity()
        {
            if (m_active)
            {
                if (!SetThreadGroupAffinity(
                    GetCurrentThread(), &m_previous, nullptr))
                {
                    OutputDebugStringA(
                        "[BlueClock] Unable to restore thread affinity.\n");
                }
            }
        }

        bool Active() const
        {
            return m_active;
        }

        ScopedAffinity(const ScopedAffinity&) = delete;
        ScopedAffinity& operator=(const ScopedAffinity&) = delete;

    private:
        GROUP_AFFINITY m_previous{};
        bool m_active = false;
    };

    uint64_t MeasureFrequency()
    {
        LARGE_INTEGER qpcFrequency{};

        if (!QueryPerformanceFrequency(&qpcFrequency) ||
            qpcFrequency.QuadPart <= 0)
        {
            return 0;
        }

        ScopedAffinity affinity;

        if (!affinity.Active())
        {
            OutputDebugStringA(
                "[BlueClock] Unable to pin the calibration thread.\n");
            return 0;
        }

        // 每次至少测量 20ms，取三次测量的中位数。
        // Measure at least 20 ms per sample and take the median.
        const int64_t interval =
            (std::max)(int64_t{ 1 }, qpcFrequency.QuadPart / 50);

        uint64_t samples[3]{};

        for (unsigned index = 0; index < 3; ++index)
        {
            LARGE_INTEGER begin{};
            LARGE_INTEGER end{};

            if (!QueryPerformanceCounter(&begin))
                return 0;

            const uint64_t firstCycle = ReadCycles();

            do
            {
                _mm_pause();

                if (!QueryPerformanceCounter(&end))
                    return 0;
            } while (end.QuadPart - begin.QuadPart < interval);

            const uint64_t lastCycle = ReadCycles();
            const int64_t elapsed = end.QuadPart - begin.QuadPart;

            if (elapsed <= 0 || lastCycle <= firstCycle)
                return 0;

            const long double measured =
                static_cast<long double>(lastCycle - firstCycle) *
                static_cast<long double>(qpcFrequency.QuadPart) /
                static_cast<long double>(elapsed);

            if (measured < 1000000.0L ||
                measured > 10000000000000.0L)
            {
                return 0;
            }

            samples[index] =
                static_cast<uint64_t>(measured + 0.5L);
        }

        std::sort(samples, samples + 3);

        // 大幅不一致时拒绝生成一个貌似有效的频率。
        // Reject substantially inconsistent measurements.
        if (samples[2] - samples[0] > samples[1] / 100)
        {
            OutputDebugStringA(
                "[BlueClock] TSC calibration samples differ by more than 1%.\n");
            return 0;
        }

        return samples[1];
    }

    uint64_t InitializeFrequency()
    {
        if (!HasInvariantTsc())
        {
            OutputDebugStringA(
                "[BlueClock] An invariant TSC is required by this adapter.\n");
            return 0;
        }

        const uint64_t cpuIdFrequency = FrequencyFromCpuId();

        if (cpuIdFrequency)
            return cpuIdFrequency;

        return MeasureFrequency();
    }

    uint32_t __cdecl GetFrequency(uint64_t* output)
    {
        if (!output)
            return 0;

        // 初始化结果在整个 tier0 生命周期内保持不变。
        // Keep one frequency for the lifetime of tier0.
        static const uint64_t frequency = InitializeFrequency();

        *output = frequency;
        return frequency != 0 ? 1u : 0u;
    }

    const BlueClockAPI g_api
    {
        static_cast<uint32_t>(sizeof(BlueClockAPI)),
        1u,
        &GetFrequency,
        &ReadCycles
    };
}

extern "C" BLUE_TIER0_API
const BlueClockAPI* __cdecl BlueClock_GetAPI(
    uint32_t version,
    uint32_t size)
{
    if (version != 1u || size != sizeof(BlueClockAPI))
        return nullptr;

    return &g_api;
}