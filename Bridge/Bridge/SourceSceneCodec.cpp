// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

#include "SourceSceneCodec.h"
#include <cstdlib>
#include <cstring>
#include <stdexcept>

// Igor Pavlov's bundled LZMA decoder is public domain. Keep all original notices.
// 使用 SDK 随附的公有领域解码器，独立前缀避免与 tier1.lib 中的符号重名。
// Private symbol prefixes avoid collisions with the SDK tier1 archive.
#define LzmaProps_Decode BlueScene_LzmaProps_Decode
#define LzmaDec_Init BlueScene_LzmaDec_Init
#define LzmaDec_InitDicAndState BlueScene_LzmaDec_InitDicAndState
#define LzmaDec_DecodeToDic BlueScene_LzmaDec_DecodeToDic
#define LzmaDec_DecodeToBuf BlueScene_LzmaDec_DecodeToBuf
#define LzmaDec_AllocateProbs BlueScene_LzmaDec_AllocateProbs
#define LzmaDec_FreeProbs BlueScene_LzmaDec_FreeProbs
#define LzmaDec_Allocate BlueScene_LzmaDec_Allocate
#define LzmaDec_Free BlueScene_LzmaDec_Free
#define LzmaDecode BlueScene_LzmaDecode
#include "../../source-sdk-2013-master/src/utils/lzma/C/LzmaDec.c"
#undef LzmaProps_Decode
#undef LzmaDec_Init
#undef LzmaDec_InitDicAndState
#undef LzmaDec_DecodeToDic
#undef LzmaDec_DecodeToBuf
#undef LzmaDec_AllocateProbs
#undef LzmaDec_FreeProbs
#undef LzmaDec_Allocate
#undef LzmaDec_Free
#undef LzmaDecode

namespace
{
    uint32_t Read32(const uint8_t* p){uint32_t n;std::memcpy(&n,p,4);return n;}
    void Need(bool ok,const char* reason){if(!ok)throw std::runtime_error(reason);}
    void* Allocate(void*,size_t bytes){return std::malloc(bytes);}
    void Release(void*,void* p){std::free(p);}
}
namespace BlueSource
{
    bool SceneIsCompressed(const uint8_t* bytes,uint32_t count)
    {return bytes && count>=4 && std::memcmp(bytes,"LZMA",4)==0;}
    uint32_t SceneDecodedSize(const uint8_t* bytes,uint32_t count)
    {
        Need(bytes && count && count<=64u*1024*1024,"Invalid scene payload size.");
        if(!SceneIsCompressed(bytes,count))return count;
        Need(count>=17,"Truncated Source LZMA header.");
        const auto output=Read32(bytes+4),packed=Read32(bytes+8);
        Need(output && output<=64u*1024*1024 && packed && packed<=count-17,"Invalid Source LZMA lengths.");
        return output;
    }
    std::vector<uint8_t> DecodeSceneBytes(const std::vector<uint8_t>& input)
    {
        Need(input.size()<=UINT32_MAX,"Scene payload too large.");
        const auto size=SceneDecodedSize(input.data(),uint32_t(input.size()));
        if(!SceneIsCompressed(input.data(),uint32_t(input.size())))return input;
        std::vector<uint8_t> output(size);
        SizeT decoded=size,encoded=Read32(input.data()+8);
        ELzmaStatus status=LZMA_STATUS_NOT_SPECIFIED;ISzAlloc allocator{&Allocate,&Release};
        const auto result=BlueScene_LzmaDecode(output.data(),&decoded,input.data()+17,&encoded,
            input.data()+12,5,LZMA_FINISH_END,&status,&allocator);
        Need(result==SZ_OK && decoded==size &&
            (status==LZMA_STATUS_FINISHED_WITH_MARK || status==LZMA_STATUS_MAYBE_FINISHED_WITHOUT_MARK),
            "Invalid or truncated LZMA scene stream.");
        return output;
    }
}
