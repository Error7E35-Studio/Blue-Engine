// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#include "ArchitectureBackend.h"

// PowerPC64 platform backend: C++ detects VMX/VSX availability; all selected
// float SIMD operations live in SIMD_VSX_PPC64LE.S.

#if defined(__powerpc64__) || defined(__PPC64__)

#include <atomic>
#include <thread>

#if defined(__linux__)
#include <sys/auxv.h>
#if defined(__has_include)
#if __has_include(<asm/cputable.h>)
#include <asm/cputable.h>
#endif
#endif

// These ELF HWCAP values are part of the Linux PowerPC userspace ABI. Some
// libc development packages expose getauxval without installing cputable.h.
#ifndef PPC_FEATURE_HAS_ALTIVEC
#define PPC_FEATURE_HAS_ALTIVEC 0x10000000UL
#endif
#ifndef PPC_FEATURE_HAS_VSX
#define PPC_FEATURE_HAS_VSX 0x00000080UL
#endif
#endif

namespace
{
    // 后端对象只保存编译期/系统查询结果，因此通过单例共享时无需额外加锁。
    // The backend contains only compile-time or queried values, so its singleton needs no additional locking.
    class PowerPC64Architecture final : public Blue::Architecture::IArchitecture
    {
    public:
        PowerPC64Architecture()
        {
#if defined(__linux__)
            const unsigned long capabilities = getauxval(AT_HWCAP);
            m_altivec = (capabilities & PPC_FEATURE_HAS_ALTIVEC) != 0;
            m_vsx = (capabilities & PPC_FEATURE_HAS_VSX) != 0;
#else
#if defined(__ALTIVEC__)
            m_altivec = true;
#endif
#if defined(__VSX__)
            m_vsx = true;
#endif
#endif
        }
        Blue::Architecture::Kind GetKind() const override { return Blue::Architecture::Kind::PowerPC64; }
        const char* GetName() const override { return "PowerPC64"; }
        const char* GetVendor() const override { return "Power ISA"; }
        const char* GetBrand() const override { return "PowerPC64 CPU"; }
        uint32_t GetCoreCount() const override { return GetThreadCount(); }
        uint32_t GetThreadCount() const override
        {
            // hardware_concurrency 是提示值；未知时回退为 1，维持有效的调度下限。
            // hardware_concurrency is advisory; fall back to one to preserve a valid scheduling minimum.
            const uint32_t count = std::thread::hardware_concurrency();
            return count > 0 ? count : 1;
        }
        uint32_t GetCacheLineSize() const override { return 128; }
        bool HasSIMD(Blue::Architecture::SIMDType type) const override
        {
            if (type == Blue::Architecture::SIMDType::ALTIVEC) return m_altivec;
            if (type == Blue::Architecture::SIMDType::VSX ||
                type == Blue::Architecture::SIMDType::FMA) return m_vsx;
            return false;
        }
        bool IsLittleEndian() const override
        {
            // PowerPC64 同时存在大端与小端 ABI，必须依据编译器目标宏报告。
            // PowerPC64 has both big- and little-endian ABIs, so report the compiler target macro.
#if defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
            return true;
#else
            return false;
#endif
        }
        void MemoryBarrier() const override { std::atomic_thread_fence(std::memory_order_seq_cst); }
        void YieldProcessor() const override { __asm__ __volatile__("or 31,31,31"); }
        void PrefetchRead(const void* address) const override
        {
            if (address) __builtin_prefetch(address, 0, 3);
        }

    private:
        bool m_altivec = false;
        bool m_vsx = false;
    };
}

const Blue::Architecture::IArchitecture* Blue::Architecture::Detail::CreatePlatformArchitecture()
{
    // 函数局部静态对象提供线程安全、无显式销毁协议的只读平台实例。
    // A function-local static provides a thread-safe read-only platform instance without an explicit lifetime protocol.
    static const PowerPC64Architecture architecture;
    return &architecture;
}

#endif
