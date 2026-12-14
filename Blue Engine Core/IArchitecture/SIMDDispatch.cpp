// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#include "MathAPI.h"
#include "DoubleMathAPI.h"
#include <cmath>
#include "IArchitectureFactory.h"
#include <cstring>
#include "SIMDBackend.h"

#include <cstddef>
#include <cstdlib>
#include <cstring>

// C++ is intentionally limited to capability-gated dispatch and validation.
// Every selected SIMD numerical operation, including its remainder path, lives
// in the architecture assembly translation unit.

#if defined(_M_X64)
extern "C"
{
    void BlueSIMD_AVX2_AddFloat32(float* destination, const float* left,
        const float* right, size_t count);
    void BlueSIMD_AVX2_MultiplyFloat32(float* destination, const float* left,
        const float* right, size_t count);
    void BlueSIMD_AVX2_FusedMultiplyAddFloat32(float* destination, const float* left,
        const float* right, const float* addend, size_t count);

    // 这三个入口的函数体全部位于 SIMD_AVX512.asm；extern "C" 禁止 C++ 名字修饰。
    // These bodies live in SIMD_AVX512.asm; extern "C" suppresses C++ name mangling for the MASM ABI.
    void BlueSIMD_AVX512_AddFloat32(float* destination, const float* left,
        const float* right, size_t count);
    void BlueSIMD_AVX512_MultiplyFloat32(float* destination, const float* left,
        const float* right, size_t count);
    void BlueSIMD_AVX512_FusedMultiplyAddFloat32(float* destination, const float* left,
        const float* right, const float* addend, size_t count);
}
#endif

#if defined(BLUE_HAS_RVV_ASM) && defined(__riscv) && __riscv_xlen == 64
extern "C"
{
    size_t BlueSIMD_RVV_Float32LaneCount();
    void BlueSIMD_RVV_AddFloat32(float* destination, const float* left,
        const float* right, size_t count);
    void BlueSIMD_RVV_MultiplyFloat32(float* destination, const float* left,
        const float* right, size_t count);
    void BlueSIMD_RVV_FusedMultiplyAddFloat32(float* destination, const float* left,
        const float* right, const float* addend, size_t count);
}
#endif

#if defined(BLUE_HAS_VSX_ASM) && defined(__powerpc64__) && \
    defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
extern "C"
{
    void BlueSIMD_VSX_AddFloat32(float* destination, const float* left,
        const float* right, size_t count);
    void BlueSIMD_VSX_MultiplyFloat32(float* destination, const float* left,
        const float* right, size_t count);
    void BlueSIMD_VSX_FusedMultiplyAddFloat32(float* destination, const float* left,
        const float* right, const float* addend, size_t count);
}
#endif

#if defined(BLUE_HAS_NEON_ASM) && defined(__aarch64__)
extern "C"
{
    void BlueSIMD_NEON_AddFloat32(float* destination, const float* left,
        const float* right, size_t count);
    void BlueSIMD_NEON_MultiplyFloat32(float* destination, const float* left,
        const float* right, size_t count);
    void BlueSIMD_NEON_FusedMultiplyAddFloat32(float* destination, const float* left,
        const float* right, const float* addend, size_t count);
}
#endif

namespace
{
    enum class SIMDOverride
    {
        Automatic,
        Scalar,
        AVX2,
        AVX512,
        NEON,
        RVV,
        VSX
    };

    SIMDOverride ReadSIMDOverride()
    {
#if defined(_MSC_VER)
        char* value = nullptr;
        size_t length = 0;
        if (_dupenv_s(&value, &length, "BLUE_SIMD_FORCE") != 0 || !value)
            return SIMDOverride::Automatic;
        SIMDOverride result = SIMDOverride::Automatic;
        if (std::strcmp(value, "Scalar") == 0) result = SIMDOverride::Scalar;
        else if (std::strcmp(value, "AVX2") == 0) result = SIMDOverride::AVX2;
        else if (std::strcmp(value, "AVX512") == 0) result = SIMDOverride::AVX512;
        else if (std::strcmp(value, "NEON") == 0) result = SIMDOverride::NEON;
        else if (std::strcmp(value, "RVV") == 0) result = SIMDOverride::RVV;
        else if (std::strcmp(value, "VSX") == 0) result = SIMDOverride::VSX;
        std::free(value);
        return result;
#else
        const char* value = std::getenv("BLUE_SIMD_FORCE");
        if (!value) return SIMDOverride::Automatic;
        if (std::strcmp(value, "Scalar") == 0) return SIMDOverride::Scalar;
        if (std::strcmp(value, "AVX2") == 0) return SIMDOverride::AVX2;
        if (std::strcmp(value, "AVX512") == 0) return SIMDOverride::AVX512;
        if (std::strcmp(value, "NEON") == 0) return SIMDOverride::NEON;
        if (std::strcmp(value, "RVV") == 0) return SIMDOverride::RVV;
        if (std::strcmp(value, "VSX") == 0) return SIMDOverride::VSX;
        return SIMDOverride::Automatic;
#endif
    }

#if defined(BLUE_HAS_RVV_ASM) && defined(__riscv) && __riscv_xlen == 64
    class RVVSIMD final : public Blue::Architecture::ISIMD
    {
    public:
        Blue::Architecture::SIMDBackend GetBackend() const override
        {
            return Blue::Architecture::SIMDBackend::RVV;
        }
        const char* GetName() const override { return "RISC-V Vector Assembly"; }
        uint32_t GetFloat32LaneCount() const override
        {
            const size_t lanes = BlueSIMD_RVV_Float32LaneCount();
            return static_cast<uint32_t>(lanes > 0 ? lanes : 1);
        }
        void AddFloat32(float* destination, const float* left,
            const float* right, size_t count) const override
        {
            if (destination && left && right)
                BlueSIMD_RVV_AddFloat32(destination, left, right, count);
        }
        void MultiplyFloat32(float* destination, const float* left,
            const float* right, size_t count) const override
        {
            if (destination && left && right)
                BlueSIMD_RVV_MultiplyFloat32(destination, left, right, count);
        }
        void FusedMultiplyAddFloat32(float* destination, const float* left,
            const float* right, const float* addend, size_t count) const override
        {
            if (destination && left && right && addend)
                BlueSIMD_RVV_FusedMultiplyAddFloat32(
                    destination, left, right, addend, count);
        }
    };
#endif

#if defined(BLUE_HAS_VSX_ASM) && defined(__powerpc64__) && \
    defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
    class VSXSIMD final : public Blue::Architecture::ISIMD
    {
    public:
        Blue::Architecture::SIMDBackend GetBackend() const override
        {
            return Blue::Architecture::SIMDBackend::VSX;
        }
        const char* GetName() const override { return "PPC64LE VSX Assembly"; }
        uint32_t GetFloat32LaneCount() const override { return 4; }
        void AddFloat32(float* destination, const float* left,
            const float* right, size_t count) const override
        {
            if (destination && left && right)
                BlueSIMD_VSX_AddFloat32(destination, left, right, count);
        }
        void MultiplyFloat32(float* destination, const float* left,
            const float* right, size_t count) const override
        {
            if (destination && left && right)
                BlueSIMD_VSX_MultiplyFloat32(destination, left, right, count);
        }
        void FusedMultiplyAddFloat32(float* destination, const float* left,
            const float* right, const float* addend, size_t count) const override
        {
            if (destination && left && right && addend)
                BlueSIMD_VSX_FusedMultiplyAddFloat32(
                    destination, left, right, addend, count);
        }
    };
#endif

    // 标量 C++ 仅是 CPU/OS 没有可用 SIMD 后端时的安全回退；它绝不是
    // 任何 SIMD 后端的尾段实现。
    // Scalar C++ is only the safe fallback when the CPU/OS has no usable SIMD
    // backend. It is never used as the tail of an assembly SIMD backend.
    class ScalarSIMD final : public Blue::Architecture::ISIMD
    {
    public:
        Blue::Architecture::SIMDBackend GetBackend() const override
        {
            return Blue::Architecture::SIMDBackend::Scalar;
        }
        const char* GetName() const override { return "Scalar"; }
        uint32_t GetFloat32LaneCount() const override { return 1; }

        void AddFloat32(float* destination, const float* left,
            const float* right, size_t count) const override
        {
            // 公共接口将空指针视为空操作，和汇编包装层保持一致。
            // The public contract treats null pointers as a no-op, matching the assembly wrapper layer.
            if (!destination || !left || !right) return;
            for (size_t index = 0; index < count; ++index)
                destination[index] = left[index] + right[index];
        }

        void MultiplyFloat32(float* destination, const float* left,
            const float* right, size_t count) const override
        {
            if (!destination || !left || !right) return;
            for (size_t index = 0; index < count; ++index)
                destination[index] = left[index] * right[index];
        }

        void FusedMultiplyAddFloat32(float* destination, const float* left,
            const float* right, const float* addend, size_t count) const override
        {
            if (!destination || !left || !right || !addend) return;
            for (size_t index = 0; index < count; ++index)
                destination[index] = left[index] * right[index] + addend[index];
        }
    };

#if defined(_M_X64)
    // AVX2 是不具备 ZMM 状态或 AVX-512F 的 x64 机器的首选备用后端。
    // AVX2 is the preferred fallback on x64 machines without usable AVX-512.
    class AVX2SIMD final : public Blue::Architecture::ISIMD
    {
    public:
        Blue::Architecture::SIMDBackend GetBackend() const override
        {
            return Blue::Architecture::SIMDBackend::AVX2;
        }
        const char* GetName() const override { return "AVX2 Assembly"; }
        uint32_t GetFloat32LaneCount() const override { return 8; }

        void AddFloat32(float* destination, const float* left,
            const float* right, size_t count) const override
        {
            if (destination && left && right)
                BlueSIMD_AVX2_AddFloat32(destination, left, right, count);
        }

        void MultiplyFloat32(float* destination, const float* left,
            const float* right, size_t count) const override
        {
            if (destination && left && right)
                BlueSIMD_AVX2_MultiplyFloat32(destination, left, right, count);
        }

        void FusedMultiplyAddFloat32(float* destination, const float* left,
            const float* right, const float* addend, size_t count) const override
        {
            if (destination && left && right && addend)
                BlueSIMD_AVX2_FusedMultiplyAddFloat32(
                    destination, left, right, addend, count);
        }
    };

    // MASM 文件采用 Microsoft x64 调用约定；因此仅在 _M_X64 构建中暴露该后端。
    // The MASM file follows the Microsoft x64 calling convention, so this backend is exposed only for _M_X64 builds.
    class AVX512SIMD final : public Blue::Architecture::ISIMD
    {
    public:
        Blue::Architecture::SIMDBackend GetBackend() const override
        {
            return Blue::Architecture::SIMDBackend::AVX512;
        }
        const char* GetName() const override { return "AVX-512 Assembly"; }
        uint32_t GetFloat32LaneCount() const override { return 16; }

        void AddFloat32(float* destination, const float* left,
            const float* right, size_t count) const override
        {
            if (destination && left && right)
                BlueSIMD_AVX512_AddFloat32(destination, left, right, count);
        }

        void MultiplyFloat32(float* destination, const float* left,
            const float* right, size_t count) const override
        {
            if (destination && left && right)
                BlueSIMD_AVX512_MultiplyFloat32(destination, left, right, count);
        }

        void FusedMultiplyAddFloat32(float* destination, const float* left,
            const float* right, const float* addend, size_t count) const override
        {
            if (destination && left && right && addend)
                BlueSIMD_AVX512_FusedMultiplyAddFloat32(
                    destination, left, right, addend, count);
        }
    };

#endif

#if defined(BLUE_HAS_NEON_ASM) && defined(__aarch64__)
    class NEONSIMD final : public Blue::Architecture::ISIMD
    {
    public:
        Blue::Architecture::SIMDBackend GetBackend() const override
        {
            return Blue::Architecture::SIMDBackend::NEON;
        }
        const char* GetName() const override { return "NEON AArch64 Assembly"; }
        uint32_t GetFloat32LaneCount() const override { return 4; }

        void AddFloat32(float* destination, const float* left,
            const float* right, size_t count) const override
        {
            if (destination && left && right)
                BlueSIMD_NEON_AddFloat32(destination, left, right, count);
        }
        void MultiplyFloat32(float* destination, const float* left,
            const float* right, size_t count) const override
        {
            if (destination && left && right)
                BlueSIMD_NEON_MultiplyFloat32(destination, left, right, count);
        }
        void FusedMultiplyAddFloat32(float* destination, const float* left,
            const float* right, const float* addend, size_t count) const override
        {
            if (destination && left && right && addend)
                BlueSIMD_NEON_FusedMultiplyAddFloat32(
                    destination, left, right, addend, count);
        }
    };
#endif

    // Run a non-vector-width-sized smoke test immediately after selection so
    // both the assembly vector loop and its assembly remainder path execute.
    bool VerifyVectorBackend(const Blue::Architecture::ISIMD& simd)
    {
        // 64 字节对齐对应一个完整 ZMM 寄存器；汇编虽使用非对齐访存，也保留自然测试布局。
        // 64-byte alignment matches one full ZMM register; the natural layout is retained even though assembly uses unaligned moves.
        constexpr size_t elementCount = 19;
        alignas(64) float left[elementCount]{};
        alignas(64) float right[elementCount]{};
        alignas(64) float addend[elementCount]{};
        alignas(64) float result[elementCount]{};
        for (size_t index = 0; index < elementCount; ++index)
        {
            left[index] = static_cast<float>(index + 1);
            right[index] = 2.0f;
            addend[index] = 1.0f;
        }

        simd.AddFloat32(result, left, right, elementCount);
        for (size_t index = 0; index < elementCount; ++index)
            if (result[index] != left[index] + right[index])
                return false;

        simd.MultiplyFloat32(result, left, right, elementCount);
        for (size_t index = 0; index < elementCount; ++index)
            if (result[index] != left[index] * right[index])
                return false;

        simd.FusedMultiplyAddFloat32(
            result, left, right, addend, elementCount);
        for (size_t index = 0; index < elementCount; ++index)
        {
            if (result[index] != left[index] * 2.0f + 1.0f)
                return false;
        }
        return true;
    }
}

const Blue::Architecture::ISIMD* Blue::Architecture::Detail::CreateDefaultSIMD(
    const IArchitecture& architecture)
{
    static const ScalarSIMD scalar;

#if defined(_M_X64)
    static const AVX512SIMD avx512;
    static const AVX2SIMD avx2;
    // 诊断覆盖只改变选择优先级，绝不绕过硬件与 OS 状态检查。它用于在拥有
    // AVX-512 的开发机上实际测试 AVX2 备用实现，也方便笔记本故障隔离。
    // The diagnostic override changes selection only, never capability checks.
    // It permits AVX2 fallback testing on an AVX-512 development machine.
    const SIMDOverride forcedBackend = ReadSIMDOverride();
    if (forcedBackend == SIMDOverride::Scalar)
        return &scalar;
    if (forcedBackend == SIMDOverride::AVX2)
    {
        if (architecture.HasSIMD(SIMDType::AVX2) &&
            architecture.HasSIMD(SIMDType::FMA) && VerifyVectorBackend(avx2))
            return &avx2;
        return &scalar;
    }
    if (forcedBackend == SIMDOverride::AVX512)
    {
        if (architecture.HasSIMD(SIMDType::AVX512F) &&
            architecture.HasSIMD(SIMDType::FMA) && VerifyVectorBackend(avx512))
            return &avx512;
        return &scalar;
    }
    // HasSIMD(AVX512F) 已同时验证 CPUID 和 XCR0 中的 ZMM/opmask 状态。
    // HasSIMD(AVX512F) has already validated both CPUID and the ZMM/opmask state in XCR0.
    if (architecture.HasSIMD(SIMDType::AVX512F) &&
        architecture.HasSIMD(SIMDType::FMA) && VerifyVectorBackend(avx512))
        return &avx512;

    // AVX2 汇编中的融合乘加还要求 FMA；两项都经过 CPUID 与 XGETBV 门控。
    // The AVX2 assembly FMA kernel requires both AVX2 and FMA, gated by CPUID/XGETBV.
    if (architecture.HasSIMD(SIMDType::AVX2) &&
        architecture.HasSIMD(SIMDType::FMA) && VerifyVectorBackend(avx2))
        return &avx2;
#elif defined(BLUE_HAS_NEON_ASM) && defined(__aarch64__)
    static const NEONSIMD neon;
    const SIMDOverride forcedBackend = ReadSIMDOverride();
    if (forcedBackend == SIMDOverride::Scalar)
        return &scalar;
    if ((forcedBackend == SIMDOverride::Automatic ||
        forcedBackend == SIMDOverride::NEON) &&
        architecture.HasSIMD(SIMDType::NEON) &&
        architecture.HasSIMD(SIMDType::FMA) && VerifyVectorBackend(neon))
    {
        return &neon;
    }
#elif defined(BLUE_HAS_RVV_ASM) && defined(__riscv) && __riscv_xlen == 64
    static const RVVSIMD rvv;
    const SIMDOverride forcedBackend = ReadSIMDOverride();
    if (forcedBackend == SIMDOverride::Scalar) return &scalar;
    if ((forcedBackend == SIMDOverride::Automatic ||
        forcedBackend == SIMDOverride::RVV) &&
        architecture.HasSIMD(SIMDType::RVV) && VerifyVectorBackend(rvv))
    {
        return &rvv;
    }
#elif defined(BLUE_HAS_VSX_ASM) && defined(__powerpc64__) && \
    defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
    static const VSXSIMD vsx;
    const SIMDOverride forcedBackend = ReadSIMDOverride();
    if (forcedBackend == SIMDOverride::Scalar) return &scalar;
    if ((forcedBackend == SIMDOverride::Automatic ||
        forcedBackend == SIMDOverride::VSX) &&
        architecture.HasSIMD(SIMDType::VSX) &&
        architecture.HasSIMD(SIMDType::FMA) && VerifyVectorBackend(vsx))
    {
        return &vsx;
    }
#else
    (void)architecture;
#endif

    // 静态后端对象没有析构顺序依赖；返回指针在整个进程生命周期内保持有效。
    // Static backend objects have no destruction-order dependency; returned pointers remain valid for the process lifetime.
    return &scalar;
}


namespace
{
void ScalarComposeAffine(float *out,const float *left,const float *right,size_t count)
{
    for(size_t n=0;n<count;++n,out+=12,left+=12,right+=12)
    {
        float result[12];
        for(int row=0;row<3;++row)for(int col=0;col<4;++col)
        {
            float sum=col==3?left[row*4+3]:0.f;
            for(int k=0;k<3;++k)sum+=left[row*4+k]*right[k*4+col];
            result[row*4+col]=sum;
        }
        std::memcpy(out,result,sizeof(result));
    }
}
void ScalarTransformPoints(float *out,uint32_t outputStride,const float *m,
                           const float *points,uint32_t inputStride,uint32_t count)
{
    for(uint32_t n=0;n<count;++n)
    {
        float result[3];
        for(int row=0;row<3;++row)
            result[row]=m[row*4]*points[0]+m[row*4+1]*points[1]+m[row*4+2]*points[2]+m[row*4+3];
        std::memcpy(out,result,sizeof(result));
        out=reinterpret_cast<float *>(reinterpret_cast<char *>(out)+outputStride);
        points=reinterpret_cast<const float *>(reinterpret_cast<const char *>(points)+inputStride);
    }
}
}
#if defined(_M_X64)
extern "C" void BlueSIMD_AVX2_ComposeAffine3x4(float *,const float *,const float *,size_t);
extern "C" void BlueSIMD_AVX2_TransformPoints3x4(float *,uint32_t,const float *,const float *,uint32_t,uint32_t);
extern "C" void BlueSIMD_AVX512_ComposeAffine3x4(float *,const float *,const float *,size_t);
extern "C" void BlueSIMD_AVX512_TransformPoints3x4(float *,uint32_t,const float *,const float *,uint32_t,uint32_t);
#endif
extern "C" BLUE_ARCHITECTURE_API const BlueMathAPI *BlueArchitecture_GetMathAPI(uint32_t version,uint32_t size)
{
    if(version!=1 || size!=sizeof(BlueMathAPI))return nullptr;
    static const BlueMathAPI scalar{1,sizeof(BlueMathAPI),Blue::Architecture::SIMDBackend::Scalar,
        ScalarComposeAffine,ScalarTransformPoints};
    const auto *simd=BlueArchitecture_GetDefaultSIMD();
    if(!simd)return nullptr;
#if defined(_M_X64)
    // Reuse the CPU/OS-validated selection, including BLUE_SIMD_FORCE.
    // Existing ISIMD vtables and the architecture V4 ABI remain unchanged.
    if(simd->GetBackend()==Blue::Architecture::SIMDBackend::AVX512)
    {
        static const BlueMathAPI vector512{1,sizeof(BlueMathAPI),Blue::Architecture::SIMDBackend::AVX512,
            BlueSIMD_AVX512_ComposeAffine3x4,BlueSIMD_AVX512_TransformPoints3x4};
        return &vector512;
    }
    if(simd->GetBackend()==Blue::Architecture::SIMDBackend::AVX2)
    {
        static const BlueMathAPI vector{1,sizeof(BlueMathAPI),Blue::Architecture::SIMDBackend::AVX2,
            BlueSIMD_AVX2_ComposeAffine3x4,BlueSIMD_AVX2_TransformPoints3x4};
        return &vector;
    }
#endif
    return &scalar;
}

#include "DoubleMathDispatch.inl"
