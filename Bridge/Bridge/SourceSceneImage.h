// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once
#include "BlueWorldServiceBinding.h"
#include "../../Blue Engine Core/Engine/BlueSequenceAssetAPI.h"
#include "SourceSceneCodec.h"
#include "tier0/dbg.h"
#include "scenefilecache/SceneImageFile.h"
#include <algorithm>
#include <cstring>
#include <stdexcept>
#include <string>
#include <vector>

namespace BlueSource
{
    constexpr uint32_t SceneTagCompressed=1u,SceneTagSummary=2u;
    inline bool SceneAPICompatible(const BlueSequenceAssetAPI* a)
    {
        return a && a->version==1 && a->size==sizeof(*a) && a->Create && a->Destroy &&
            a->Find && a->GetInfo && a->ReadPayload && a->ReadDependencies && a->ReadString && a->Add;
    }
    inline const BlueSequenceAssetAPI& SceneAPI()
    {
        const auto& a=BlueWorldServiceBinding::Acquire<BlueSequenceAssetAPI>("BlueEngine_GetSequenceAssetAPI",1);
        if(!SceneAPICompatible(&a))
            BlueTier0Binding::Fail("Incomplete Engine sequence asset API.");
        return a;
    }
    inline void SceneCheck(BlueEntityResult status,const char* operation)
    {
        if(status!=BlueEntityResult::Ok)throw std::runtime_error(std::string(operation)+" Core status="+std::to_string(uint32_t(status)));
    }
    inline std::string ScenePath(const char* input)
    {
        if(!input)throw std::runtime_error("Missing scene path.");
        size_t count=0;while(count<=1023 && input[count])++count;
        if(!count || count>1023)throw std::runtime_error("Invalid scene path length.");
        std::string s(input,count);
        for(auto& c:s)
        {
            if(c=='\\')c='/';if(c>='A' && c<='Z')c=char(c-'A'+'a');
            if(static_cast<unsigned char>(c)<32 || c==':' || c=='*' || c=='?' || c=='"' || c=='<' || c=='>' || c=='|')
                throw std::runtime_error("Invalid scene path character.");
        }
        size_t begin=0;while(begin<=s.size())
        {
            const auto end=s.find('/',begin);const auto part=s.substr(begin,end==std::string::npos?s.size()-begin:end-begin);
            if(part.empty() || part=="." || part=="..")throw std::runtime_error("Invalid scene path component.");
            if(end==std::string::npos)break;begin=end+1;
        }
        if(s.compare(0,7,"scenes/")!=0)s="scenes/"+s;
        if(s.size()<5 || s.compare(s.size()-4,4,".vcd"))throw std::runtime_error("Expected a .vcd scene path.");
        return s;
    }
    inline uint32_t SceneKey(const std::string& normalized)
    {
        // Windows sceneimage.cpp lowercases and normalizes to backslashes before CRC32.
        uint32_t crc=0xFFFFFFFFu;
        for(unsigned char c:normalized)
        {
            if(c=='/')c='\\';crc^=c;
            for(int i=0;i<8;++i)crc=(crc>>1)^(0xEDB88320u&(0u-(crc&1u)));
        }
        return crc^0xFFFFFFFFu;
    }
    class SceneImageImport final
    {
        const std::vector<uint8_t>& m_bytes;
        void Range(int64_t at,uint64_t count,size_t stride=1)const
        {
            if(at<0 || uint64_t(at)>m_bytes.size() || count>(m_bytes.size()-size_t(at))/stride)
                throw std::runtime_error("Scene image range exceeds file.");
        }
        int32_t Int(size_t at)const{Range(at,1,4);int32_t n;std::memcpy(&n,m_bytes.data()+at,4);return n;}
        uint32_t UInt(size_t at)const{Range(at,1,4);uint32_t n;std::memcpy(&n,m_bytes.data()+at,4);return n;}
        static void Need(bool condition,const char* reason){if(!condition)throw std::runtime_error(reason);}
    public:
        explicit SceneImageImport(const std::vector<uint8_t>& bytes):m_bytes(bytes){}
        BlueSequenceCatalog Create(uint32_t& sceneCount,uint32_t& stringCount)const
        {
            static_assert(sizeof(SceneImageHeader_t)==20 && sizeof(SceneImageEntry_t)==16,"Unexpected SDK scene layout.");
            Range(0,1,sizeof(SceneImageHeader_t));
            Need(UInt(0)==SCENE_IMAGE_ID && Int(4)==SCENE_IMAGE_VERSION,"Unsupported scene image signature/version.");
            const int count=Int(8),strings=Int(12),directory=Int(16);
            Need(count>=0 && count<=1000000 && strings>=0 && strings<=32768,"Invalid scene/string count.");
            const uint64_t tableEnd=20+uint64_t(strings)*4;
            Need(directory>=0 && uint64_t(directory)>=tableEnd,"Scene directory overlaps string table.");
            Range(20,uint64_t(strings),4);Range(directory,uint64_t(count),16);
            const uint64_t directoryEnd=uint64_t(directory)+uint64_t(count)*16;
            std::vector<std::string> names;names.reserve(strings);
            for(int i=0;i<strings;++i)
            {
                const auto at=UInt(20+i*4);Need(at>=tableEnd && at<uint32_t(directory),"Invalid scene string offset.");
                size_t n=0;while(uint64_t(at)+n<uint64_t(directory) && n<=16384 && m_bytes[at+n])++n;
                Need(n<=16384 && uint64_t(at)+n<uint64_t(directory),"Unterminated scene string.");
                names.emplace_back(reinterpret_cast<const char*>(m_bytes.data()+at),n);
            }
            uint64_t dataBegin=m_bytes.size();
            for(int i=0;i<count;++i)
            {const int at=Int(size_t(directory)+i*16+4);Need(at>=0,"Negative scene data offset.");dataBegin=(std::min)(dataBegin,uint64_t(at));}
            Need(dataBegin>=directoryEnd,"Scene data overlaps directory.");
            std::vector<std::vector<uint32_t>> dependencies;dependencies.reserve(count);
            std::vector<BlueSequenceRecord> records;records.reserve(count);
            uint32_t previous=0;
            for(int i=0;i<count;++i)
            {
                const auto entry=size_t(directory)+i*16;const auto key=UInt(entry);
                Need(!i || key>previous,"Scene keys must be unique and sorted.");previous=key;
                const int offset=Int(entry+4),length=Int(entry+8),summary=Int(entry+12);
                Need(length>0 && length<=64*1024*1024,"Invalid scene payload length.");Range(offset,uint64_t(length));
                Need(summary>=0 && uint64_t(summary)>=directoryEnd,"Scene summary overlaps directory.");Range(summary,8);
                const auto duration=UInt(summary);const int sounds=Int(summary+4);
                Need(sounds>=0 && sounds<=65536,"Invalid scene sound count.");Range(int64_t(summary)+8,uint64_t(sounds),4);
                Need(uint64_t(summary)+8+uint64_t(sounds)*4<=dataBegin,"Scene summary overlaps payload.");
                dependencies.emplace_back();auto& deps=dependencies.back();deps.reserve(sounds);
                for(int j=0;j<sounds;++j)
                {const int id=Int(size_t(summary)+8+j*4);Need(id>=0 && id<strings,"Invalid scene sound string ID.");deps.push_back(uint32_t(id));}
                const auto* payload=m_bytes.data()+offset;const auto decoded=SceneDecodedSize(payload,uint32_t(length));
                records.push_back({sizeof(BlueSequenceRecord),key,duration,
                    SceneTagSummary|(SceneIsCompressed(payload,uint32_t(length))?SceneTagCompressed:0u),decoded,
                    payload,uint32_t(length),deps.data(),uint32_t(deps.size())});
            }
            std::vector<const char*> text;for(const auto& s:names)text.push_back(s.c_str());
            BlueSequenceDefinition definition{sizeof(definition),text.data(),uint32_t(text.size()),records.data(),uint32_t(records.size())};
            BlueSequenceCatalog handle=0;SceneCheck(SceneAPI().Create(&definition,&handle),"Import scene image");
            sceneCount=uint32_t(count);stringCount=uint32_t(strings);return handle;
        }
    };
}
