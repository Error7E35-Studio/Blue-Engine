// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#include "IArchitectureFactory.h"
#include "ArchitectureBackend.h"
#include "SIMDBackend.h"

// 架构子系统入口：管理平台后端和默认 SIMD 后端的发布状态。
// Architecture subsystem entry point: manages publication of the platform and default SIMD backends.

#include <atomic>

namespace
{
    // release/acquire 配对保证读线程在 initialized=true 后能看到已发布的 SIMD 指针。
    // The release/acquire pairing ensures readers observing initialized=true also see the published SIMD pointer.
    std::atomic<bool> g_initialized{ false };
    std::atomic<const Blue::Architecture::ISIMD*> g_defaultSIMD{ nullptr };
}

uint32_t BlueArchitecture_GetInterfaceVersion()
{
    // C ABI 版本用于独立 engine 与模块在装载时拒绝不兼容接口。
    // The C ABI version lets the standalone engine and modules reject incompatible interfaces at load time.
    return Blue::Architecture::InterfaceVersion;
}

bool BlueArchitecture_Initialize()
{
    const Blue::Architecture::IArchitecture* architecture =
        Blue::Architecture::Detail::CreatePlatformArchitecture();
    if (!architecture)
        return false;

    // SIMD 后端只能在 CPU/OS 能力检测完成后选择，避免非法指令异常。
    // Select a SIMD backend only after CPU/OS detection to avoid illegal-instruction faults.
    const Blue::Architecture::ISIMD* simd =
        Blue::Architecture::Detail::CreateDefaultSIMD(*architecture);
    if (!simd)
        return false;

    g_defaultSIMD.store(simd, std::memory_order_release);
    g_initialized.store(true, std::memory_order_release);
    return true;
}

void BlueArchitecture_Shutdown()
{
    // 后端是静态对象，无需释放；这里只撤销对调用方的可用状态与已发布指针。
    // Backends are static objects and require no deallocation; only availability and the published pointer are revoked.
    g_initialized.store(false, std::memory_order_release);
    g_defaultSIMD.store(nullptr, std::memory_order_release);
}

bool BlueArchitecture_IsInitialized()
{
    return g_initialized.load(std::memory_order_acquire);
}

const Blue::Architecture::IArchitecture* BlueArchitecture_Get()
{
    // 延迟初始化使 HAL 的查询接口即使未显式启动，也能安全取得平台信息。
    // Lazy initialization lets HAL queries safely obtain platform information before an explicit startup call.
    if (!BlueArchitecture_IsInitialized() && !BlueArchitecture_Initialize())
        return nullptr;
    return Blue::Architecture::Detail::CreatePlatformArchitecture();
}

const Blue::Architecture::ISIMD* BlueArchitecture_GetDefaultSIMD()
{
    if (!BlueArchitecture_IsInitialized() && !BlueArchitecture_Initialize())
        return nullptr;
    return g_defaultSIMD.load(std::memory_order_acquire);
}

const char* Blue::Architecture::SIMDTypeName(SIMDType type)
{
    switch (type)
    {
    case SIMDType::SSE2: return "SSE2";
    case SIMDType::SSE3: return "SSE3";
    case SIMDType::SSSE3: return "SSSE3";
    case SIMDType::SSE41: return "SSE4.1";
    case SIMDType::SSE42: return "SSE4.2";
    case SIMDType::AVX: return "AVX";
    case SIMDType::AVX2: return "AVX2";
    case SIMDType::AVX512F: return "AVX512F";
    case SIMDType::FMA: return "FMA";
    case SIMDType::AES: return "AES";
    case SIMDType::BMI1: return "BMI1";
    case SIMDType::BMI2: return "BMI2";
    case SIMDType::NEON: return "NEON";
    case SIMDType::SVE: return "SVE";
    case SIMDType::RVV: return "RVV";
    case SIMDType::ALTIVEC: return "ALTIVEC";
    case SIMDType::VSX: return "VSX";
    default: return "Unknown";
    }
}

#if !defined(_M_X64) && !defined(_M_IX86) && !defined(_M_ARM64) && \
    !defined(__x86_64__) && !defined(__i386__) && !defined(__aarch64__) && \
    !defined(__powerpc64__) && !defined(__riscv)
namespace
{
    // 未识别目标的保守后端：不宣称 SIMD，避免在新平台上错误执行专用指令。
    // Conservative backend for unknown targets: advertises no SIMD to avoid executing unsupported instructions.
    class GenericArchitecture final : public Blue::Architecture::IArchitecture
    {
    public:
        Blue::Architecture::Kind GetKind() const override { return Blue::Architecture::Kind::Unknown; }
        const char* GetName() const override { return "Unknown"; }
        const char* GetVendor() const override { return "Unknown"; }
        const char* GetBrand() const override { return "Unknown CPU"; }
        uint32_t GetCoreCount() const override { return 1; }
        uint32_t GetThreadCount() const override { return 1; }
        uint32_t GetCacheLineSize() const override { return 64; }
        bool HasSIMD(Blue::Architecture::SIMDType) const override { return false; }
        bool IsLittleEndian() const override
        {
            // 运行时读取最低地址字节，避免对未知编译器的字节序宏作假设。
            // Inspect the lowest-addressed byte at runtime rather than assuming unknown compiler endian macros.
            const uint16_t value = 1;
            return *reinterpret_cast<const uint8_t*>(&value) == 1;
        }
        void MemoryBarrier() const override { std::atomic_thread_fence(std::memory_order_seq_cst); }
        void YieldProcessor() const override {}
        void PrefetchRead(const void*) const override {}
    };
}

const Blue::Architecture::IArchitecture* Blue::Architecture::Detail::CreatePlatformArchitecture()
{
    static const GenericArchitecture architecture;
    return &architecture;
}
#endif
