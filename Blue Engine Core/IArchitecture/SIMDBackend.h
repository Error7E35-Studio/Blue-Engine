// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once

#include "IArchitecture.h"
#include "SIMD.h"

namespace Blue::Architecture::Detail
{
    // 中文：根据平台层已验证的 CPU/OS 状态选择默认实现：x64 使用
    // AVX-512/AVX2，AArch64 使用 NEON，RV64 使用 RVV，PPC64LE 使用 VSX。
    // C++ 只分派；数值内核和尾段都必须在汇编里。无可用 SIMD 时才回退标量。
    // 返回对象由模块静态持有，调用方只借用，绝不能 delete。
    // English: Select from CPU/OS capabilities already validated by the platform:
    // AVX-512/AVX2 on x64, NEON on AArch64, RVV on RV64, and VSX on PPC64LE.
    // C++ only dispatches; numerical kernels and tails must remain in assembly.
    // Scalar is used only when no SIMD backend is available. Assembly candidates
    // must pass a computation smoke test. The returned object is borrowed.
    const ISIMD* CreateDefaultSIMD(const IArchitecture& architecture);
}
