// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#include "ArchitectureBackend.h"

// RISC-V 64 platform backend: performs C++ OS capability detection only. RVV
// numerical work lives exclusively in SIMD_RVV_RV64.S.

#if defined(__riscv) && __riscv_xlen == 64

#include <atomic>
#include <thread>

#if defined(__linux__)
#include <sys/auxv.h>
#include <unistd.h>
#if defined(__has_include)
#if __has_include(<asm/hwprobe.h>) && __has_include(<sys/syscall.h>)
#include <asm/hwprobe.h>
#include <sys/syscall.h>
#define BLUE_HAS_RISCV_HWPROBE 1
#endif
#endif
#endif

namespace
{
    bool DetectRVV()
    {
#if defined(BLUE_HAS_RISCV_HWPROBE) && defined(__NR_riscv_hwprobe)
        riscv_hwprobe probe{};
        probe.key = RISCV_HWPROBE_KEY_IMA_EXT_0;
        const long result = syscall(__NR_riscv_hwprobe,
            &probe, 1, 0, nullptr, 0);
        if (result == 0 && probe.key == RISCV_HWPROBE_KEY_IMA_EXT_0 &&
            (probe.value & RISCV_HWPROBE_IMA_V) == 0)
        {
            return false;
        }
#endif
#if defined(__linux__)
        // The kernels use vector Float32 instructions, so both V and scalar F
        // must be present. Linux ELF HWCAP uses canonical ISA-letter bits.
        constexpr unsigned long vectorBit = 1UL << ('V' - 'A');
        constexpr unsigned long floatBit = 1UL << ('F' - 'A');
        const unsigned long capabilities = getauxval(AT_HWCAP);
        return (capabilities & vectorBit) != 0 &&
            (capabilities & floatBit) != 0;
#elif defined(__riscv_vector) && defined(__riscv_flen) && __riscv_flen >= 32
        return true;
#else
        return false;
#endif
    }

    class RISCV64Architecture final : public Blue::Architecture::IArchitecture
    {
    public:
        RISCV64Architecture() : m_rvv(DetectRVV()) {}
        Blue::Architecture::Kind GetKind() const override { return Blue::Architecture::Kind::RISCV64; }
        const char* GetName() const override { return "RISC-V 64"; }
        const char* GetVendor() const override { return "RISC-V"; }
        const char* GetBrand() const override { return "RISC-V 64 CPU"; }
        uint32_t GetCoreCount() const override { return GetThreadCount(); }
        uint32_t GetThreadCount() const override
        {
            // 查询失败时返回 1，避免上层根据零线程创建空工作池。
            // Return one when discovery fails so callers do not construct an empty worker pool.
            const uint32_t count = std::thread::hardware_concurrency();
            return count > 0 ? count : 1;
        }
        uint32_t GetCacheLineSize() const override { return 64; }
        bool HasSIMD(Blue::Architecture::SIMDType type) const override
        {
            return type == Blue::Architecture::SIMDType::RVV && m_rvv;
        }
        bool IsLittleEndian() const override { return true; }
        void MemoryBarrier() const override { std::atomic_thread_fence(std::memory_order_seq_cst); }
        void YieldProcessor() const override { __asm__ __volatile__("nop"); }
        void PrefetchRead(const void* address) const override
        {
            if (address) __builtin_prefetch(address, 0, 3);
        }

    private:
        bool m_rvv = false;
    };
}

const Blue::Architecture::IArchitecture* Blue::Architecture::Detail::CreatePlatformArchitecture()
{
    // C++ 运行时保证并发首次调用时只构造一次。
    // The C++ runtime guarantees exactly-once construction under concurrent first use.
    static const RISCV64Architecture architecture;
    return &architecture;
}

#endif
