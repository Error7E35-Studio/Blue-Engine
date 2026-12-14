// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#include "ArchitectureBackend.h"

// x86/x64 平台后端：联合 Windows 拓扑 API、CPUID 与 XGETBV 得出可安全使用的 CPU 能力。
// x86/x64 platform backend: combines Windows topology APIs, CPUID, and XGETBV to derive safely usable CPU capabilities.

#if defined(_M_X64) || defined(_M_IX86) || defined(__x86_64__) || defined(__i386__)

#if !defined(_WIN32)
#error The current x86 architecture backend requires the Windows HAL.
#endif

#include <windows.h>
#include <intrin.h>
#include <immintrin.h>

#ifdef YieldProcessor
#undef YieldProcessor
#endif
#ifdef MemoryBarrier
#undef MemoryBarrier
#endif

#include <array>
#include <atomic>
#include <cstring>
#include <string>
#include <vector>

namespace
{
    // Windows 的拓扑记录为变长结构，必须按每条记录的 Size 字段遍历。
    // Windows topology records are variable-sized and must be traversed using each record's Size field.
    uint32_t QueryPhysicalCoreCount()
    {
        // 第一次调用只取得所需缓冲区长度；失败时回退为逻辑处理器数。
        // The first call obtains the required buffer size only; failures fall back to the logical processor count.
        DWORD length = 0;
        GetLogicalProcessorInformationEx(RelationProcessorCore, nullptr, &length);
        if (length == 0)
            return GetActiveProcessorCount(ALL_PROCESSOR_GROUPS);

        std::vector<uint8_t> buffer(length);
        if (!GetLogicalProcessorInformationEx(RelationProcessorCore,
            reinterpret_cast<PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX>(buffer.data()), &length))
        {
            return GetActiveProcessorCount(ALL_PROCESSOR_GROUPS);
        }

        uint32_t cores = 0;
        size_t offset = 0;
        while (offset < length)
        {
            const auto* entry = reinterpret_cast<const SYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX*>(
                buffer.data() + offset);
            if (entry->Relationship == RelationProcessorCore)
                ++cores;
            if (entry->Size == 0)
                break;
            offset += entry->Size;
        }
        return cores > 0 ? cores : GetActiveProcessorCount(ALL_PROCESSOR_GROUPS);
    }

    uint32_t QueryCacheLineSize()
    {
        // 优先采用一级数据/统一缓存行尺寸；64 字节是现代 x86 的保守默认值。
        // Prefer the L1 data/unified cache line size; 64 bytes is a conservative modern-x86 default.
        DWORD length = 0;
        GetLogicalProcessorInformationEx(RelationCache, nullptr, &length);
        if (length == 0)
            return 64;

        std::vector<uint8_t> buffer(length);
        if (!GetLogicalProcessorInformationEx(RelationCache,
            reinterpret_cast<PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX>(buffer.data()), &length))
        {
            return 64;
        }

        size_t offset = 0;
        while (offset < length)
        {
            const auto* entry = reinterpret_cast<const SYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX*>(
                buffer.data() + offset);
            if (entry->Relationship == RelationCache && entry->Cache.Level == 1 &&
                (entry->Cache.Type == CacheData || entry->Cache.Type == CacheUnified) &&
                entry->Cache.LineSize > 0)
            {
                return entry->Cache.LineSize;
            }
            if (entry->Size == 0)
                break;
            offset += entry->Size;
        }
        return 64;
    }

    std::string TrimBrand(const char* text)
    {
        // CPUID 品牌字符串固定为 48 字节，厂商通常会用空格填充两端。
        // The CPUID brand string is fixed at 48 bytes and vendors commonly pad it with spaces.
        std::string result = text ? text : "";
        const size_t first = result.find_first_not_of(' ');
        if (first == std::string::npos)
            return {};
        const size_t last = result.find_last_not_of(" \0", std::string::npos, 2);
        return result.substr(first, last - first + 1);
    }

    class X86Architecture final : public Blue::Architecture::IArchitecture
    {
    public:
        X86Architecture()
        {
            Detect();
        }

        Blue::Architecture::Kind GetKind() const override
        {
#if defined(_M_X64) || defined(__x86_64__)
            return Blue::Architecture::Kind::X86_64;
#else
            return Blue::Architecture::Kind::X86;
#endif
        }

        const char* GetName() const override
        {
            return GetKind() == Blue::Architecture::Kind::X86_64 ? "x86-64" : "x86";
        }
        const char* GetVendor() const override { return m_vendor.data(); }
        const char* GetBrand() const override { return m_brand.c_str(); }
        uint32_t GetCoreCount() const override { return m_coreCount; }
        uint32_t GetThreadCount() const override { return m_threadCount; }
        uint32_t GetCacheLineSize() const override { return m_cacheLineSize; }

        bool HasSIMD(Blue::Architecture::SIMDType type) const override
        {
            const size_t index = static_cast<size_t>(type);
            return index < m_features.size() && m_features[index];
        }

        bool IsLittleEndian() const override { return true; }
        void MemoryBarrier() const override
        {
            std::atomic_thread_fence(std::memory_order_seq_cst);
        }
        void YieldProcessor() const override { _mm_pause(); }
        void PrefetchRead(const void* address) const override
        {
            if (address)
                _mm_prefetch(static_cast<const char*>(address), _MM_HINT_T0);
        }

    private:
        void Detect()
        {
            using Blue::Architecture::SIMDType;

            // CPUID leaf 0 同时给出最高基本 leaf 与 EBX-EDX-ECX 排列的厂商 ID。
            // CPUID leaf 0 supplies both the highest basic leaf and the EBX-EDX-ECX vendor ID.
            int registers[4]{};
            __cpuid(registers, 0);
            const int maximumBasicLeaf = registers[0];
            std::memcpy(m_vendor.data(), &registers[1], 4);
            std::memcpy(m_vendor.data() + 4, &registers[3], 4);
            std::memcpy(m_vendor.data() + 8, &registers[2], 4);
            m_vendor[12] = '\0';

            bool operatingSystemAVX = false;
            bool operatingSystemAVX512 = false;
            if (maximumBasicLeaf >= 1)
            {
                // CPU 宣称 AVX 仍不够：操作系统必须启用 XSAVE 并保存 XMM/YMM 状态。
                // A CPU AVX bit is insufficient: the OS must enable XSAVE and preserve XMM/YMM state.
                __cpuidex(registers, 1, 0);
                m_features[static_cast<size_t>(SIMDType::SSE2)] = (registers[3] & (1 << 26)) != 0;
                m_features[static_cast<size_t>(SIMDType::SSE3)] = (registers[2] & (1 << 0)) != 0;
                m_features[static_cast<size_t>(SIMDType::SSSE3)] = (registers[2] & (1 << 9)) != 0;
                m_features[static_cast<size_t>(SIMDType::SSE41)] = (registers[2] & (1 << 19)) != 0;
                m_features[static_cast<size_t>(SIMDType::SSE42)] = (registers[2] & (1 << 20)) != 0;
                m_features[static_cast<size_t>(SIMDType::AES)] = (registers[2] & (1 << 25)) != 0;

                const bool osxsave = (registers[2] & (1 << 27)) != 0;
                const bool cpuAVX = (registers[2] & (1 << 28)) != 0;
                if (osxsave)
                {
                    const uint64_t xcr0 = _xgetbv(0);
                    // XCR0[1:2] 对应 XMM/YMM；AVX-512 还要求 opmask、ZMM_Hi256 与 Hi16_ZMM（位 5、6、7）。
                    // XCR0[1:2] cover XMM/YMM; AVX-512 additionally requires opmask, ZMM_Hi256, and Hi16_ZMM (bits 5, 6, 7).
                    operatingSystemAVX = (xcr0 & 0x6) == 0x6;
                    operatingSystemAVX512 = (xcr0 & 0xE6) == 0xE6;
                }
                m_features[static_cast<size_t>(SIMDType::AVX)] = cpuAVX && operatingSystemAVX;
                m_features[static_cast<size_t>(SIMDType::FMA)] =
                    (registers[2] & (1 << 12)) != 0 && operatingSystemAVX;
            }

            if (maximumBasicLeaf >= 7)
            {
                // 结构化扩展 leaf 7 枚举 AVX2、BMI 与 AVX-512F；向量特征同时受 OS 状态门控。
                // Structured extended leaf 7 enumerates AVX2, BMI, and AVX-512F; vector features are also gated by OS state.
                __cpuidex(registers, 7, 0);
                m_features[static_cast<size_t>(SIMDType::BMI1)] = (registers[1] & (1 << 3)) != 0;
                m_features[static_cast<size_t>(SIMDType::AVX2)] =
                    (registers[1] & (1 << 5)) != 0 && operatingSystemAVX;
                m_features[static_cast<size_t>(SIMDType::BMI2)] = (registers[1] & (1 << 8)) != 0;
                m_features[static_cast<size_t>(SIMDType::AVX512F)] =
                    (registers[1] & (1 << 16)) != 0 && operatingSystemAVX512;
            }

            __cpuid(registers, static_cast<int>(0x80000000));
            const uint32_t maximumExtendedLeaf = static_cast<uint32_t>(registers[0]);
            if (maximumExtendedLeaf >= 0x80000004)
            {
                // 扩展 leaf 0x80000002..4 连续组成 48 字节的人类可读 CPU 品牌字符串。
                // Extended leaves 0x80000002..4 concatenate into the 48-byte human-readable CPU brand string.
                std::array<int, 12> brandRegisters{};
                for (uint32_t leaf = 0; leaf < 3; ++leaf)
                    __cpuid(brandRegisters.data() + leaf * 4, static_cast<int>(0x80000002 + leaf));
                char brand[49]{};
                std::memcpy(brand, brandRegisters.data(), 48);
                m_brand = TrimBrand(brand);
            }

            if (m_brand.empty())
                m_brand = m_vendor.data();
            // 拓扑数据仅在构造阶段写入；构造完成后所有 getter 都是无锁只读访问。
            // Topology data is written only during construction; all getters are lock-free reads after publication.
            m_threadCount = GetActiveProcessorCount(ALL_PROCESSOR_GROUPS);
            m_coreCount = QueryPhysicalCoreCount();
            m_cacheLineSize = QueryCacheLineSize();
        }

        std::array<char, 13> m_vendor{};
        std::string m_brand{ "Unknown CPU" };
        std::array<bool, static_cast<size_t>(Blue::Architecture::SIMDType::Count)> m_features{};
        uint32_t m_coreCount = 1;
        uint32_t m_threadCount = 1;
        uint32_t m_cacheLineSize = 64;
    };
}

const Blue::Architecture::IArchitecture* Blue::Architecture::Detail::CreatePlatformArchitecture()
{
    // 单例在首次访问时完成探测，C++11 的静态初始化屏障保证其他线程看到完整状态。
    // Detection runs on first access; the C++11 static-initialization barrier publishes complete state to other threads.
    static const X86Architecture architecture;
    return &architecture;
}

#endif
