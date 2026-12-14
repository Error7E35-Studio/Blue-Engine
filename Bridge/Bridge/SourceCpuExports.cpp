// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

#if !defined(_MSC_VER) || !defined(_M_X64)
#error This Source CPU adapter requires Windows x64 with MSVC compatibility.
#endif

#ifndef COMPILER_MSVC
#define COMPILER_MSVC 1
#endif

#ifndef COMPILER_MSVC64
#define COMPILER_MSVC64 1
#endif

#ifndef PLATFORM_64BITS
#define PLATFORM_64BITS 1
#endif

// 本文件提供 platform.h 中 CPU 查询函数的实现。
// This translation unit implements the platform CPU query exports.
#ifndef TIER0_DLL_EXPORT
#define TIER0_DLL_EXPORT
#endif

#include "BridgeExport.h"
#include "BlueTier0Binding.h"

#include "../../Blue Engine Core/tier0/BlueCpuInfoAPI.h"

#include <algorithm>
#include <cstdint>
#include <cstring>

#include "tier0/platform.h"
#include "tier0/cpumonitoring.h"

// 由 SourceClockExports.cpp 提供。
// Provided by SourceClockExports.cpp.
bool BlueBridge_InitializeClock();

namespace
{
    const BlueCpuInfoAPI& Cpu()
    {
        static const BlueCpuInfoAPI* api =
            []() -> const BlueCpuInfoAPI*
            {
                HMODULE module = nullptr;

                if (!GetModuleHandleExW(0, L"tier0.dll", &module))
                {
                    BlueTier0Binding::Fail(
                        "Blue tier0.dll is not loaded for CPU queries.");
                }

                const auto query =
                    reinterpret_cast<BlueCpuInfoGetAPIFn>(
                        GetProcAddress(module, "BlueCpuInfo_GetAPI"));

                if (!query)
                {
                    BlueTier0Binding::Fail(
                        "BlueCpuInfo_GetAPI is missing.");
                }

                const BlueCpuInfoAPI* result = query(
                    1u,
                    static_cast<uint32_t>(sizeof(BlueCpuInfoAPI)));

                if (!result ||
                    result->version != 1u ||
                    result->size != sizeof(BlueCpuInfoAPI) ||
                    !result->QueryCpu ||
                    !result->QueryFrequency)
                {
                    BlueTier0Binding::Fail(
                        "Blue CPU information API is incompatible.");
                }

                // 保留模块引用，保证函数表生命周期。
                // Retain the module for the function table lifetime.
                return result;
            }();

        return *api;
    }

    bool HasBit(uint32_t value, unsigned bit)
    {
        return (value & (uint32_t{ 1 } << bit)) != 0;
    }

    struct CpuInformationStorage
    {
        CPUInformation information;
        char vendor[16]{};
        char brand[64]{};

        CpuInformationStorage()
        {
            BlueCpuSnapshot cpu{};

            if (!Cpu().QueryCpu(&cpu))
            {
                BlueTier0Binding::Fail(
                    "Unable to query Blue CPU information.");
            }

            if (!BlueBridge_InitializeClock())
            {
                BlueTier0Binding::Fail(
                    "CPU information requires an initialized cycle clock.");
            }

            std::memcpy(vendor, cpu.vendor, sizeof(vendor));
            std::memcpy(brand, cpu.brand, sizeof(brand));

            vendor[sizeof(vendor) - 1] = '\0';
            brand[sizeof(brand) - 1] = '\0';

            information.m_Size =
                static_cast<int>(sizeof(CPUInformation));

            // 基础 CPUID 功能位。
            // Basic CPUID feature bits.
            information.m_bRDTSC =
                HasBit(cpu.basicEdx, 4);

            information.m_bCMOV =
                HasBit(cpu.basicEdx, 15);

            information.m_bFCMOV =
                HasBit(cpu.basicEdx, 0) &&
                HasBit(cpu.basicEdx, 15);

            information.m_bSSE =
                HasBit(cpu.basicEdx, 25);

            information.m_bSSE2 =
                HasBit(cpu.basicEdx, 26);

            information.m_b3DNow =
                HasBit(cpu.extendedEdx, 31);

            information.m_bMMX =
                HasBit(cpu.basicEdx, 23);

            information.m_bHT =
                HasBit(cpu.basicEdx, 28);

            information.m_bSSE3 =
                HasBit(cpu.basicEcx, 0);

            information.m_bSSSE3 =
                HasBit(cpu.basicEcx, 9);

            information.m_bSSE4a =
                HasBit(cpu.extendedEcx, 6);

            information.m_bSSE41 =
                HasBit(cpu.basicEcx, 19);

            information.m_bSSE42 =
                HasBit(cpu.basicEcx, 20);

            // AVX 必须同时得到硬件和操作系统支持。
            // AVX requires both hardware and operating-system support.
            information.m_bAVX =
                cpu.avxUsable != 0;

            // SDK 的计数字段只有 8 位，避免截断回绕。
            // Saturate the SDK's eight-bit processor counts.
            information.m_nLogicalProcessors =
                static_cast<uint8>(
                    (std::min)(
                        cpu.logicalProcessors,
                        uint32_t{ 255 }));

            information.m_nPhysicalProcessors =
                static_cast<uint8>(
                    (std::min)(
                        cpu.physicalCores,
                        uint32_t{ 255 }));

            // 与 Source 周期计时器保持相同的频率基准。
            // Use the same frequency base as the Source cycle timer.
            information.m_Speed =
                static_cast<int64>(g_ClockSpeed);

            // 字符串由本对象持有，返回后仍保持有效。
            // This object owns the strings and preserves their lifetime.
            information.m_szProcessorID = vendor;
            information.m_szProcessorBrand = brand;

            information.m_nModel = cpu.signature;

            // 保存原始 CPUID 特征寄存器。
            // Preserve the raw CPUID feature registers.
            information.m_nFeatures[0] = cpu.basicEdx;
            information.m_nFeatures[1] = cpu.basicEcx;
            information.m_nFeatures[2] = cpu.extendedEdx;

            // 缓存容量和旧式描述符尚未查询，保持零表示未知。
            // Cache sizes and legacy descriptors remain unknown.
            information.m_nL1CacheSizeKb = 0;
            information.m_nL1CacheDesc = 0;
            information.m_nL2CacheSizeKb = 0;
            information.m_nL2CacheDesc = 0;
            information.m_nL3CacheSizeKb = 0;
            information.m_nL3CacheDesc = 0;
        }

        CpuInformationStorage(
            const CpuInformationStorage&) = delete;

        CpuInformationStorage& operator=(
            const CpuInformationStorage&) = delete;
    };
}

extern "C" BLUE_BRIDGE_API
const CPUInformation* __cdecl GetCPUInformation()
{
    static CpuInformationStorage storage;
    return &storage.information;
}

extern "C" BLUE_BRIDGE_API
CPUFrequencyResults __cdecl GetCPUFrequencyResults(
    bool /* getDisabledResults */)
{
    // 当前服务按需采样，内部限制系统查询频率。
    // Sample on demand; the service limits system query frequency.
    BlueCpuFrequencySnapshot sample{};
    CPUFrequencyResults result{};

    if (!Cpu().QueryFrequency(&sample))
    {
        // SDK 的 FPS 面板跳过 GHz 为零的无效结果。
        // The SDK FPS panel skips invalid results with zero GHz.
        return result;
    }

    result.m_timeStamp = sample.timestampSeconds;
    result.m_GHz = sample.gigahertz;
    result.m_percentage = sample.percentage;
    result.m_lowestPercentage = sample.lowestPercentage;

    return result;
}