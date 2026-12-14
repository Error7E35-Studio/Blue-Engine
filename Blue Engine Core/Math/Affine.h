// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once
#include "../IArchitecture/MathAPI.h"
#include <stdexcept>

namespace Blue::Math
{
inline const BlueMathAPI &AffineAPI()
{
    static const auto *api=BlueArchitecture_GetMathAPI(1,sizeof(BlueMathAPI));
    if(!api)throw std::runtime_error("Blue affine math API is unavailable");
    return *api;
}
inline void ComposeAffine(float *out,const float *left,const float *right,size_t count=1)
{
    AffineAPI().ComposeAffine3x4(out,left,right,count);
}
inline void TransformPoints(float *out,uint32_t outputStride,const float *matrix,
                            const float *points,uint32_t inputStride,uint32_t count)
{
    AffineAPI().TransformPoints3x4(out,outputStride,matrix,points,inputStride,count);
}
}
