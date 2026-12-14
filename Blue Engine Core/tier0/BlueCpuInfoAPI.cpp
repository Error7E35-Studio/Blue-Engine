// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#include "BlueCpuInfoAPI.h"
#include "include/Platform.h"
#include "include/OS.h"
#include "RuntimeServices.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <Windows.h>
#include <powrprof.h>
#include <intrin.h>

#include <cstring>
#include <mutex>
#include <vector>

#pragma comment(lib, "PowrProf.lib")

#if !defined(_M_X64)
#error BlueCpuInfoAPI currently requires Windows x64.
#endif

namespace
{
    uint32_t __cdecl QueryCpu(BlueCpuSnapshot* output)
    {
        if (!output)
            return 0;

        *output = {};

        try
        {
            const auto system = Blue::HAL::QuerySystemInfo();

            output->logicalProcessors =
                system.logicalProcessorCount;

            output->physicalCores =
                system.physicalCoreCount;

            int registers[4]{};

            __cpuid(registers, 0);
            const uint32_t maximumBasic =
                static_cast<uint32_t>(registers[0]);

            std::memcpy(output->vendor, &registers[1], 4);
            std::memcpy(output->vendor + 4, &registers[3], 4);
            std::memcpy(output->vendor + 8, &registers[2], 4);
            output->vendor[12] = '\0';

            if (maximumBasic >= 1)
            {
                __cpuid(registers, 1);

                output->signature =
                    static_cast<uint32_t>(registers[0]);

                output->basicEcx =
                    static_cast<uint32_t>(registers[2]);

                output->basicEdx =
                    static_cast<uint32_t>(registers[3]);

                const bool hardwareAvx =
                    (output->basicEcx & (1u << 28)) != 0;

                const bool osXsave =
                    (output->basicEcx & (1u << 27)) != 0;

                // AVX 同时要求硬件支持和 OS 保存 XMM/YMM 状态。
                // AVX requires hardware support and OS XMM/YMM state support.
                if (hardwareAvx && osXsave)
                {
                    output->avxUsable =
                        (_xgetbv(0) & 0x6) == 0x6 ? 1u : 0u;
                }
            }

            __cpuid(registers, 0x80000000);

            const uint32_t maximumExtended =
                static_cast<uint32_t>(registers[0]);

            if (maximumExtended >= 0x80000001u)
            {
                __cpuid(registers, static_cast<int>(0x80000001u));

                output->extendedEcx =
                    static_cast<uint32_t>(registers[2]);

                output->extendedEdx =
                    static_cast<uint32_t>(registers[3]);
            }

            // CPU 品牌字符串由三个扩展 CPUID 叶组成。
            // The CPU brand string spans three extended CPUID leaves.
            if (maximumExtended >= 0x80000004u)
            {
                for (uint32_t index = 0; index < 3; ++index)
                {
                    __cpuid(
                        registers,
                        static_cast<int>(0x80000002u + index));

                    std::memcpy(
                        output->brand + index * 16,
                        registers,
                        16);
                }

                output->brand[48] = '\0';
            }

            if (output->logicalProcessors == 0)
            {
                output->logicalProcessors =
                    GetActiveProcessorCount(ALL_PROCESSOR_GROUPS);
            }

            return 1;
        }
        catch (...)
        {
            *output = {};
            return 0;
        }
    }

    // Windows ProcessorInformation 返回的固定布局。
    // Fixed layout returned by Windows ProcessorInformation.
    struct ProcessorPowerRecord
    {
        ULONG number;
        ULONG maxMhz;
        ULONG currentMhz;
        ULONG mhzLimit;
        ULONG maxIdleState;
        ULONG currentIdleState;
    };

    static_assert(
        sizeof(ProcessorPowerRecord) == 24,
        "Unexpected processor power record layout.");

    uint32_t __cdecl QueryFrequency(
        BlueCpuFrequencySnapshot* output)
    {
        if (!output)
            return 0;

        *output = {};

        try
        {
            static std::mutex frequencyMutex;
            static BlueCpuFrequencySnapshot cached{};
            static double lastAttempt = -1.0;
            static float lowestPercentage = 0.0f;
            static bool haveLowest = false;
            static bool valid = false;

            std::lock_guard<std::mutex> lock(frequencyMutex);

            const double now = Blue::Runtime::ElapsedSeconds();

            // 成功和失败的查询都限频，避免每帧调用电源管理接口。
            // Rate-limit both successful and failed power queries.
            if (lastAttempt >= 0.0 &&
                now >= lastAttempt &&
                now - lastAttempt < 1.0)
            {
                if (valid)
                    *output = cached;

                return valid ? 1u : 0u;
            }

            lastAttempt = now;
            valid = false;

            // 此接口尚未实现多处理器组的频率合并。
            // Multi-group frequency aggregation is not implemented.
            if (GetActiveProcessorGroupCount() != 1)
                return 0;

            const DWORD count = GetActiveProcessorCount(0);
            if (count == 0 || count > 64)
                return 0;

            std::vector<ProcessorPowerRecord> records(count);

            const ULONG byteCount = static_cast<ULONG>(
                records.size() * sizeof(ProcessorPowerRecord));

            const auto status = CallNtPowerInformation(
                ProcessorInformation,
                nullptr,
                0,
                records.data(),
                byteCount);

            if (status != 0)
                return 0;

            double totalMhz = 0.0;
            double totalPercentage = 0.0;

            for (const ProcessorPowerRecord& record : records)
            {
                // 不把无效读数作为真实的零频率返回。
                // Reject unavailable readings instead of reporting zero GHz.
                if (record.maxMhz == 0 || record.currentMhz == 0)
                    return 0;

                totalMhz += static_cast<double>(record.currentMhz);

                totalPercentage +=
                    100.0 * static_cast<double>(record.currentMhz) /
                    static_cast<double>(record.maxMhz);
            }

            BlueCpuFrequencySnapshot sample{};
            sample.timestampSeconds = now;

            sample.gigahertz = static_cast<float>(
                totalMhz / static_cast<double>(count) / 1000.0);

            sample.percentage = static_cast<float>(
                totalPercentage / static_cast<double>(count));

            // 保存本次进程运行期间观察到的最低平均频率百分比。
            // Track the lowest observed average percentage in this process.
            if (!haveLowest ||
                sample.percentage < lowestPercentage)
            {
                lowestPercentage = sample.percentage;
                haveLowest = true;
            }

            sample.lowestPercentage = lowestPercentage;

            cached = sample;
            valid = true;
            *output = sample;
            return 1;
        }
        catch (...)
        {
            *output = {};
            return 0;
        }
    }

    const BlueCpuInfoAPI g_api{
        static_cast<uint32_t>(sizeof(BlueCpuInfoAPI)),
        1u,
        &QueryCpu,
        &QueryFrequency
    };
}

// 导出 Blue 自有接口，不依赖 Source 类型。
// Export the Blue-owned API without Source types.
extern "C" BLUE_TIER0_API
const BlueCpuInfoAPI* __cdecl BlueCpuInfo_GetAPI(
    uint32_t version,
    uint32_t size)
{
    if (version != 1u || size != sizeof(BlueCpuInfoAPI))
        return nullptr;

    return &g_api;
}