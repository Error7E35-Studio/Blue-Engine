// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

// Included once by SIMDDispatch.cpp. Only the scalar fallback computes in C++;
// every selected hardware backend, including its tails, is implemented in ASM.
namespace
{
void ScalarDoubleAdd(double*out,const double*a,const double*b,size_t n){for(size_t i=0;i<n;++i)out[i]=a[i]+b[i];}
void ScalarDoubleMultiply(double*out,const double*a,const double*b,size_t n){for(size_t i=0;i<n;++i)out[i]=a[i]*b[i];}
void ScalarDoubleFMA(double*out,const double*a,const double*b,const double*c,size_t n){for(size_t i=0;i<n;++i)out[i]=std::fma(a[i],b[i],c[i]);}
void ScalarDoubleCompose(double*out,const double*a,const double*b,size_t n)
{
    for(size_t i=0;i<n;++i,out+=12,a+=12,b+=12){double result[12];for(int r=0;r<3;++r)for(int c=0;c<4;++c){double sum=c==3?a[r*4+3]:0.;for(int k=0;k<3;++k)sum+=a[r*4+k]*b[k*4+c];result[r*4+c]=sum;}std::memcpy(out,result,sizeof(result));}
}
void ScalarDoublePoints(double*out,uint32_t os,const double*m,const double*in,uint32_t is,uint32_t n)
{
    for(uint32_t i=0;i<n;++i){double result[3];for(int r=0;r<3;++r)result[r]=((m[r*4]*in[0]+m[r*4+1]*in[1])+m[r*4+2]*in[2])+m[r*4+3];std::memcpy(out,result,sizeof(result));out=reinterpret_cast<double*>(reinterpret_cast<char*>(out)+os);in=reinterpret_cast<const double*>(reinterpret_cast<const char*>(in)+is);}
}
}
#define BLUE_DECLARE_DOUBLE(backend) \
extern "C" { \
 void BlueSIMD_##backend##_AddFloat64(double*,const double*,const double*,size_t); \
 void BlueSIMD_##backend##_MultiplyFloat64(double*,const double*,const double*,size_t); \
 void BlueSIMD_##backend##_FusedMultiplyAddFloat64(double*,const double*,const double*,const double*,size_t); \
 void BlueSIMD_##backend##_ComposeAffine3x4Float64(double*,const double*,const double*,size_t); \
 void BlueSIMD_##backend##_TransformPoints3x4Float64(double*,uint32_t,const double*,const double*,uint32_t,uint32_t); }
#if defined(_M_X64)
BLUE_DECLARE_DOUBLE(AVX512)
BLUE_DECLARE_DOUBLE(AVX2)
#elif defined(BLUE_HAS_NEON_ASM) && defined(__aarch64__)
BLUE_DECLARE_DOUBLE(NEON)
#elif defined(BLUE_HAS_RVV_ASM) && defined(__riscv) && __riscv_xlen == 64
BLUE_DECLARE_DOUBLE(RVV)
extern "C" size_t BlueSIMD_RVV_Float64LaneCount();
#elif defined(BLUE_HAS_VSX_ASM) && defined(__powerpc64__) && defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
BLUE_DECLARE_DOUBLE(VSX)
#endif
#undef BLUE_DECLARE_DOUBLE
#define BLUE_DOUBLE_TABLE(name,backend,count) \
 static const BlueDoubleMathAPI name{1,sizeof(BlueDoubleMathAPI),Blue::Architecture::SIMDBackend::backend,count, \
 BlueSIMD_##backend##_AddFloat64,BlueSIMD_##backend##_MultiplyFloat64,BlueSIMD_##backend##_FusedMultiplyAddFloat64, \
 BlueSIMD_##backend##_ComposeAffine3x4Float64,BlueSIMD_##backend##_TransformPoints3x4Float64}
extern "C" BLUE_ARCHITECTURE_API const BlueDoubleMathAPI *BlueArchitecture_GetDoubleMathAPI(uint32_t version,uint32_t size)
{
    if(version!=1||size!=sizeof(BlueDoubleMathAPI))return nullptr;
    const auto*simd=BlueArchitecture_GetDefaultSIMD();if(!simd)return nullptr;
    using Blue::Architecture::SIMDBackend;
#if defined(_M_X64)
    if(simd->GetBackend()==SIMDBackend::AVX512){BLUE_DOUBLE_TABLE(api,AVX512,8);return &api;}
    if(simd->GetBackend()==SIMDBackend::AVX2){BLUE_DOUBLE_TABLE(api,AVX2,4);return &api;}
#elif defined(BLUE_HAS_NEON_ASM) && defined(__aarch64__)
    if(simd->GetBackend()==SIMDBackend::NEON){BLUE_DOUBLE_TABLE(api,NEON,2);return &api;}
#elif defined(BLUE_HAS_RVV_ASM) && defined(__riscv) && __riscv_xlen == 64
    if(simd->GetBackend()==SIMDBackend::RVV){BLUE_DOUBLE_TABLE(api,RVV,uint32_t(BlueSIMD_RVV_Float64LaneCount()));return &api;}
#elif defined(BLUE_HAS_VSX_ASM) && defined(__powerpc64__) && defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
    if(simd->GetBackend()==SIMDBackend::VSX){BLUE_DOUBLE_TABLE(api,VSX,2);return &api;}
#endif
    static const BlueDoubleMathAPI scalar{1,sizeof(BlueDoubleMathAPI),SIMDBackend::Scalar,1,
        ScalarDoubleAdd,ScalarDoubleMultiply,ScalarDoubleFMA,ScalarDoubleCompose,ScalarDoublePoints};return &scalar;
}
#undef BLUE_DOUBLE_TABLE
