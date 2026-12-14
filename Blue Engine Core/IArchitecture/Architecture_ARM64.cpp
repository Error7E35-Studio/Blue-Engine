// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#include "ArchitectureBackend.h"

// ARM64 platform backend: caches topology and Apple Silicon identity once, then
// exposes immutable data to the engine and SIMD dispatcher.

#if defined(_M_ARM64) || defined(__aarch64__)

#include <algorithm>
#include <atomic>
#include <string>
#include <thread>

#if defined(_WIN32)
#include <windows.h>
#ifdef YieldProcessor
#undef YieldProcessor
#endif
#elif defined(__APPLE__)
#include <sys/sysctl.h>
#endif

#if defined(__APPLE__) && defined(__aarch64__)
extern "C"
{
    void BlueARM64_MemoryBarrier();
    void BlueARM64_YieldProcessor();
    void BlueARM64_PrefetchRead(const void* address);
}
#endif

namespace
{
#if defined(__APPLE__)
    uint32_t ReadSysctlU32(const char* name, uint32_t fallback = 0)
    {
        uint32_t value = fallback;
        size_t size = sizeof(value);
        return sysctlbyname(name, &value, &size, nullptr, 0) == 0 &&
            size == sizeof(value) ? value : fallback;
    }

    std::string ReadSysctlString(const char* name)
    {
        size_t size = 0;
        if (sysctlbyname(name, nullptr, &size, nullptr, 0) != 0 || size <= 1)
            return {};
        std::string value(size, '\0');
        if (sysctlbyname(name, value.data(), &size, nullptr, 0) != 0)
            return {};
        while (!value.empty() && value.back() == '\0') value.pop_back();
        return value;
    }
#endif

    class ARM64Architecture final : public Blue::Architecture::IArchitecture
    {
    public:
        ARM64Architecture()
        {
#if defined(_WIN32)
            m_threadCount = std::max<uint32_t>(1,
                GetActiveProcessorCount(ALL_PROCESSOR_GROUPS));
            m_coreCount = m_threadCount;
#elif defined(__APPLE__)
            // machdep.cpu.brand_string identifies Apple M-series SoCs. hw.model
            // remains a useful diagnostic fallback on future kernels.
            m_brand = ReadSysctlString("machdep.cpu.brand_string");
            if (m_brand.empty()) m_brand = ReadSysctlString("hw.model");
            if (m_brand.empty()) m_brand = "Apple Silicon";
            const size_t series = m_brand.find("Apple M");
            if (series != std::string::npos)
            {
                size_t digit = series + 7;
                while (digit < m_brand.size() && m_brand[digit] >= '0' &&
                    m_brand[digit] <= '9')
                {
                    m_appleMSeriesGeneration =
                        m_appleMSeriesGeneration * 10 +
                        static_cast<uint32_t>(m_brand[digit] - '0');
                    ++digit;
                }
            }

            m_coreCount = std::max<uint32_t>(1,
                ReadSysctlU32("hw.physicalcpu", 1));
            m_threadCount = std::max<uint32_t>(1,
                ReadSysctlU32("hw.logicalcpu", m_coreCount));
            m_cacheLineSize = std::max<uint32_t>(1,
                ReadSysctlU32("hw.cachelinesize", 64));

            // Performance-level keys are optional. Missing keys are tolerated so
            // a new macOS release cannot prevent the engine from starting.
            m_performanceCoreCount = ReadSysctlU32("hw.perflevel0.physicalcpu");
            m_efficiencyCoreCount = ReadSysctlU32("hw.perflevel1.physicalcpu");
            if (m_performanceCoreCount + m_efficiencyCoreCount > m_coreCount)
            {
                m_performanceCoreCount = 0;
                m_efficiencyCoreCount = 0;
            }
#else
            const uint32_t count = std::thread::hardware_concurrency();
            m_threadCount = count > 0 ? count : 1;
            m_coreCount = m_threadCount;
#endif
        }

        Blue::Architecture::Kind GetKind() const override
        {
            return Blue::Architecture::Kind::ARM64;
        }
        const char* GetName() const override { return "ARM64"; }
#if defined(__APPLE__)
        const char* GetVendor() const override { return "Apple"; }
#else
        const char* GetVendor() const override { return "ARM"; }
#endif
        const char* GetBrand() const override { return m_brand.c_str(); }
        uint32_t GetCoreCount() const override { return m_coreCount; }
        uint32_t GetThreadCount() const override { return m_threadCount; }
        uint32_t GetCacheLineSize() const override { return m_cacheLineSize; }
        bool IsAppleSilicon() const override
        {
#if defined(__APPLE__)
            return true;
#else
            return false;
#endif
        }
        uint32_t GetAppleMSeriesGeneration() const override
        {
            return m_appleMSeriesGeneration;
        }
        uint32_t GetPerformanceCoreCount() const override
        {
            return m_performanceCoreCount;
        }
        uint32_t GetEfficiencyCoreCount() const override
        {
            return m_efficiencyCoreCount;
        }
        bool HasSIMD(Blue::Architecture::SIMDType type) const override
        {
            // Advanced SIMD (NEON) and fused multiply-add are mandatory in A64.
            return type == Blue::Architecture::SIMDType::NEON ||
                type == Blue::Architecture::SIMDType::FMA;
        }
        bool IsLittleEndian() const override { return true; }
        void MemoryBarrier() const override
        {
#if defined(__APPLE__) && defined(__aarch64__)
            BlueARM64_MemoryBarrier();
#else
            std::atomic_thread_fence(std::memory_order_seq_cst);
#endif
        }
        void YieldProcessor() const override
        {
#if defined(__APPLE__) && defined(__aarch64__)
            BlueARM64_YieldProcessor();
#else
            std::this_thread::yield();
#endif
        }
        void PrefetchRead(const void* address) const override
        {
#if defined(__APPLE__) && defined(__aarch64__)
            BlueARM64_PrefetchRead(address);
#elif defined(__GNUC__) || defined(__clang__)
            if (address) __builtin_prefetch(address, 0, 3);
#else
            (void)address;
#endif
        }

    private:
        std::string m_brand{ "ARM64 CPU" };
        uint32_t m_coreCount = 1;
        uint32_t m_threadCount = 1;
        uint32_t m_cacheLineSize = 64;
        uint32_t m_performanceCoreCount = 0;
        uint32_t m_efficiencyCoreCount = 0;
        uint32_t m_appleMSeriesGeneration = 0;
    };
}

const Blue::Architecture::IArchitecture* Blue::Architecture::Detail::CreatePlatformArchitecture()
{
    static const ARM64Architecture architecture;
    return &architecture;
}

#endif
