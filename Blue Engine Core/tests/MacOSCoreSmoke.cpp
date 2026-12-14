// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#include "BlueECS.h"
#include "BlueJobSystem.h"
#include "IArchitecture.h"
#include "OS.h"
#include "Tier0.h"

#include <atomic>
#include <cmath>
#include <cstdio>

namespace
{
    bool NearlyEqual(float left, float right)
    {
        return std::fabs(left - right) <= 0.00001f;
    }
}

int main()
{
    Blue::Tier0::Config config{};
    config.logging.writeToDebugger = false;
    if (!Blue::Tier0::Initialize(config)) return 1;

    const Blue::HAL::SystemInfo system = Blue::HAL::QuerySystemInfo();
    if (!system.appleSilicon || system.cpuBrand.empty() ||
        !Blue::HAL::HasSIMD(Blue::Architecture::SIMDType::NEON))
    {
        Blue::Tier0::Shutdown();
        return 2;
    }

    constexpr size_t count = 19; // Exercises both vector and scalar tail paths.
    float left[count]{};
    float right[count]{};
    float addend[count]{};
    float result[count]{};
    for (size_t index = 0; index < count; ++index)
    {
        left[index] = static_cast<float>(index + 1);
        right[index] = 2.0f;
        addend[index] = 3.0f;
    }
    Blue::HAL::SIMDAddFloat32(result, left, right, count);
    for (size_t index = 0; index < count; ++index)
        if (!NearlyEqual(result[index], left[index] + right[index]))
        {
            Blue::Tier0::Shutdown();
            return 3;
        }
    Blue::HAL::SIMDMultiplyFloat32(result, left, right, count);
    for (size_t index = 0; index < count; ++index)
        if (!NearlyEqual(result[index], left[index] * right[index]))
        {
            Blue::Tier0::Shutdown();
            return 3;
        }
    Blue::HAL::SIMDFusedMultiplyAddFloat32(
        result, left, right, addend, count);
    for (size_t index = 0; index < count; ++index)
    {
        if (!NearlyEqual(result[index], left[index] * 2.0f + 3.0f))
        {
            Blue::Tier0::Shutdown();
            return 3;
        }
    }

    Blue::Jobs::JobSystem jobs;
    if (!jobs.Initialize(Blue::HAL::QueryNumaTopology()))
    {
        Blue::Tier0::Shutdown();
        return 4;
    }
    std::atomic<uint32_t> completed{ 0 };
    jobs.ParallelFor(257, 8, [&completed](size_t begin, size_t end)
    {
        completed.fetch_add(static_cast<uint32_t>(end - begin),
            std::memory_order_relaxed);
    });
    const bool jobsPassed = completed.load(std::memory_order_relaxed) == 257;
    jobs.Shutdown();

    std::printf("Blue Engine macOS core: %s, M%u, P=%u E=%u, SIMD=%s\n",
        system.cpuBrand.c_str(), system.appleMSeriesGeneration,
        system.performanceCoreCount, system.efficiencyCoreCount,
        Blue::HAL::DefaultSIMDName());
    Blue::Tier0::Shutdown();
    return jobsPassed ? 0 : 5;
}
