// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once

#include <cstdint>

// 架构层拥有独立的二进制边界；导出宏保证 Engine/tier0 只通过稳定接口访问它。
// The architecture layer has its own binary boundary; this macro keeps Engine/tier0
// access behind a stable exported interface.
#if defined(_WIN32)
#if defined(BLUE_ARCHITECTURE_BUILD)
#define BLUE_ARCHITECTURE_API __declspec(dllexport)
#else
#define BLUE_ARCHITECTURE_API __declspec(dllimport)
#endif
#else
#define BLUE_ARCHITECTURE_API
#endif

namespace Blue::Architecture
{
    // CPU 指令集家族，而不是操作系统类型。HAL 可利用它选择平台相关实现。
    // CPU instruction-set family, not an operating-system identifier. HAL uses it
    // to select architecture-specific behavior without knowing backend details.
    enum class Kind : uint8_t
    {
        Unknown = 0,
        X86,
        X86_64,
        ARM64,
        PowerPC64,
        RISCV64
    };

    // 可独立查询的 SIMD/指令扩展。枚举值描述能力，不代表当前默认后端。
    // Individually queryable SIMD/instruction extensions. A value describes a
    // capability; it does not imply that the corresponding backend is selected.
    enum class SIMDType : uint8_t
    {
        SSE2 = 0,
        SSE3,
        SSSE3,
        SSE41,
        SSE42,
        AVX,
        AVX2,
        AVX512F,
        FMA,
        AES,
        BMI1,
        BMI2,
        NEON,
        SVE,
        RVV,
        ALTIVEC,
        VSX,
        Count
    };

    // 只读 CPU 能力与低层原语接口。
    // Read-only CPU capability and low-level primitive interface.
    //
    // 返回的字符串和对象均由架构模块持有，调用方不得释放。实现必须可供多个
    // Engine 线程并发调用；探测结果应在构造阶段缓存，避免每帧查询操作系统。
    // Returned strings and objects are owned by the architecture module and must
    // not be freed by callers. Implementations must support concurrent engine calls;
    // capability probing should be cached during construction rather than repeated
    // every frame.
    class IArchitecture
    {
    public:
        virtual ~IArchitecture() = default;

        // 获取规范化的架构种类及面向日志的人类可读信息。
        // Return the normalized architecture kind and human-readable diagnostic data.
        virtual Kind GetKind() const = 0;
        virtual const char* GetName() const = 0;
        virtual const char* GetVendor() const = 0;
        virtual const char* GetBrand() const = 0;

        // CoreCount 表示物理核心的最佳估计，ThreadCount 表示逻辑处理器数量。
        // CoreCount is the best physical-core estimate; ThreadCount is the logical
        // processor count. Implementations must return at least one when unknown.
        virtual uint32_t GetCoreCount() const = 0;
        virtual uint32_t GetThreadCount() const = 0;
        virtual uint32_t GetCacheLineSize() const = 0;

        // 异构核心信息主要用于 Apple Silicon 等 P/E 核平台。默认实现保持旧后端
        // 的行为；平台无法可靠区分核心类别时返回 0。
        // Heterogeneous-core information is primarily for P/E-core platforms such
        // as Apple Silicon. Older backends retain their behavior through defaults;
        // zero means that the platform cannot classify the cores reliably.
        virtual bool IsAppleSilicon() const { return false; }
        // Returns 1 for M1, 2 for M2, and so on; zero means non-M-series or
        // an unavailable/unknown model string.
        virtual uint32_t GetAppleMSeriesGeneration() const { return 0; }
        virtual uint32_t GetPerformanceCoreCount() const { return 0; }
        virtual uint32_t GetEfficiencyCoreCount() const { return 0; }

        // 仅当 CPU 与操作系统上下文保存均支持该能力时才应返回 true。
        // Return true only when both CPU support and OS context-state support exist.
        virtual bool HasSIMD(SIMDType type) const = 0;
        virtual bool IsLittleEndian() const = 0;

        // 跨线程可见性的全栅栏、短时自旋提示以及只读预取提示。
        // Full cross-thread visibility fence, short spin-wait hint, and read-only
        // prefetch hint. PrefetchRead must accept nullptr and must never dereference it.
        virtual void MemoryBarrier() const = 0;
        virtual void YieldProcessor() const = 0;
        virtual void PrefetchRead(const void* address) const = 0;
    };

    // 返回进程期有效的静态名称；未知枚举统一返回 "Unknown"。
    // Returns a process-lifetime static name; unrecognized values map to "Unknown".
    BLUE_ARCHITECTURE_API const char* SIMDTypeName(SIMDType type);
}
