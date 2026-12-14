// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once
#include "IArchitecture.h"
#include "SIMD.h"
#include <cstddef>

// Blue-owned, row-major float32 affine math. No SDK or ISA vector types cross
// this boundary. Strides are bytes, >=12 and multiples of sizeof(float).
// Buffers need float alignment only. Exact output/input aliasing is supported;
// partial overlap and output/matrix overlap in TransformPoints are unsupported.
// Zero count is a no-op, including null buffers. Matrices have 12 floats each.
struct BlueMathAPI
{
    uint32_t version, size;
    Blue::Architecture::SIMDBackend backend;
    void (*ComposeAffine3x4)(float *out,const float *left,const float *right,size_t count);
    void (*TransformPoints3x4)(float *out,uint32_t outputStride,const float *matrix,
                              const float *points,uint32_t inputStride,uint32_t count);
};
extern "C" BLUE_ARCHITECTURE_API const BlueMathAPI *BlueArchitecture_GetMathAPI(uint32_t version,uint32_t size);
