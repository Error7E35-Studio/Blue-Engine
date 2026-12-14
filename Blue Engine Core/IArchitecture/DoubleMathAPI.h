// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once
#include "IArchitecture.h"
#include "SIMD.h"
#include <cstddef>
#include <limits>
static_assert(sizeof(double)==8 && std::numeric_limits<double>::is_iec559,
              "Blue Float64 math requires IEEE-754 binary64 doubles.");

// Independent Float64 extension; existing ISIMD/BlueMathAPI ABIs are unchanged.
// Counts are elements/matrices; strides are bytes, >=24 and multiples of 8.
// Zero count permits null buffers. Buffers need double alignment only.
// Exact output/input aliasing is supported (matching strides for points).
// Partial overlap and points output/matrix overlap are unsupported.
// Affine matrices contain 12 row-major doubles. No float narrowing occurs.
struct BlueDoubleMathAPI
{
    uint32_t version, size;
    Blue::Architecture::SIMDBackend backend;
    uint32_t lanes;
    void (*Add)(double *, const double *, const double *, size_t);
    void (*Multiply)(double *, const double *, const double *, size_t);
    void (*FusedMultiplyAdd)(double *, const double *, const double *, const double *, size_t);
    void (*ComposeAffine3x4)(double *, const double *, const double *, size_t);
    void (*TransformPoints3x4)(double *, uint32_t, const double *, const double *, uint32_t, uint32_t);
};
extern "C" BLUE_ARCHITECTURE_API const BlueDoubleMathAPI *BlueArchitecture_GetDoubleMathAPI(uint32_t version,uint32_t size);
