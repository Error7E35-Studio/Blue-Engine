// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once
#include "../IArchitecture/DoubleMathAPI.h"
#include <stdexcept>

namespace Blue::Math::Double
{
inline const BlueDoubleMathAPI &API()
{
    static const auto *api=BlueArchitecture_GetDoubleMathAPI(1,sizeof(BlueDoubleMathAPI));
    if(!api)throw std::runtime_error("Blue Float64 math API is unavailable");
    return *api;
}
inline void Add(double*out,const double*a,const double*b,size_t n){API().Add(out,a,b,n);}
inline void Multiply(double*out,const double*a,const double*b,size_t n){API().Multiply(out,a,b,n);}
inline void FusedMultiplyAdd(double*out,const double*a,const double*b,const double*c,size_t n){API().FusedMultiplyAdd(out,a,b,c,n);}
inline void ComposeAffine(double*out,const double*a,const double*b,size_t n=1){API().ComposeAffine3x4(out,a,b,n);}
inline void TransformPoints(double*out,uint32_t outStride,const double*m,const double*points,uint32_t inStride,uint32_t n){API().TransformPoints3x4(out,outStride,m,points,inStride,n);}
}
