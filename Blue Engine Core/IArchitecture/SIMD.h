// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once

#include <cstddef>
#include <cstdint>

namespace Blue::Architecture
{
    // SIMD ABI and ownership contract / SIMD ABI 与所有权契约
    //
    // 中文：实现对象由架构模块以静态生命周期持有，tier0/Engine 只能借用
    // const 指针。批处理允许 destination 与某一个输入完全重合，以支持原地
    // 运算；不保证部分区间重叠。count 以 float 元素计，零长度是合法空操作。
    // English: Implementations are module-owned static objects borrowed through
    // const pointers. Exact destination/input aliasing is supported, arbitrary
    // partial overlap is not. count is measured in float elements; zero is valid.

    // Engine 实际使用的 SIMD 后端类型。
    enum class SIMDBackend : uint8_t
    {
        Scalar = 0,
        AVX512,
        AVX2,
        NEON,
        RVV,
        VSX
    };

    // 统一 SIMD 运算接口。调用方不接触具体指令集，由架构层负责运行时分派。
    class ISIMD
    {
    public:
        virtual ~ISIMD() = default;

        // lane count 是主向量宽度，不要求 count 是整数倍；尾循环处理余数。
        // Lane count is the main width; assembly tail loops process any remainder.
        virtual SIMDBackend GetBackend() const = 0;
        virtual const char* GetName() const = 0;
        virtual uint32_t GetFloat32LaneCount() const = 0;

        // FMA 后端只有在 CPU/OS 均支持对应状态保存时才会发布。
        // FMA backends are published only after CPU and OS-state validation.
        virtual void AddFloat32(float* destination, const float* left,
            const float* right, size_t count) const = 0;
        virtual void MultiplyFloat32(float* destination, const float* left,
            const float* right, size_t count) const = 0;
        virtual void FusedMultiplyAddFloat32(float* destination, const float* left,
            const float* right, const float* addend, size_t count) const = 0;
    };
}
