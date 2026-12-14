// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once
#include <cstdint>
#include <cstring>
#include <string>
#include <stdexcept>
#include <vector>

namespace BlueSource::SoundFile
{
    struct Name { std::string key; bool omni=false, spatialStereo=false; uint32_t stereoLayers=0; };
    inline Name ParseName(const char* input)
    {
        if (!input) throw std::runtime_error("Ambient sound has no file name.");
        size_t length=0; while(length<=1023 && input[length]) ++length;
        if(!length || length>1023) throw std::runtime_error("Ambient sound file name is empty or too long.");
        Name result;
        size_t first=0;
        while(first<length)
        {
            const char c=input[first];
            if(c=='*' || c=='#' || c=='}') { ++first; continue; }
            if(c=='@') { result.omni=true; ++first; continue; }
            if(c==')') { result.spatialStereo=true; ++first; continue; }
            if(c=='^'||c=='<'||c=='>'){result.stereoLayers=c=='^'?1u:c=='<'?2u:3u;++first;continue;}
            if(c=='!' || c=='?')
                throw std::runtime_error("This ambient sound needs a sentence/voice/encoded-spatial decoder which is not connected.");
            break;
        }
        for(size_t n=first;n<length;++n)
        {
            unsigned char c=static_cast<unsigned char>(input[n]);
            if(c<32 || c==':' || c=='"') throw std::runtime_error("Invalid ambient sound path.");
            if(c=='\\') c='/';
            if(c>='A' && c<='Z') c=c-'A'+'a';
            result.key.push_back(char(c));
        }
        if(result.key.empty() || result.key.front()=='/') throw std::runtime_error("Ambient sound path must be relative.");
        size_t begin=0;
        while(begin<=result.key.size())
        {
            const auto end=result.key.find('/',begin);
            const auto part=result.key.substr(begin,end==std::string::npos?end:end-begin);
            if(part.empty() || part=="." || part=="..") throw std::runtime_error("Unsafe ambient sound path component.");
            if(end==std::string::npos) break;
            begin=end+1;
        }
        return result;
    }
    struct Loop { bool enabled=false; uint64_t begin=0,end=UINT64_MAX; };
    inline uint32_t U32(const uint8_t* p)
    { return uint32_t(p[0]) | uint32_t(p[1])<<8 | uint32_t(p[2])<<16 | uint32_t(p[3])<<24; }
    // Source WAV cue points denote a loop to the end of the decoded clip.
    // Standard smpl forward loops take precedence, and its inclusive end becomes exclusive.
    inline Loop ReadLoop(const std::vector<uint8_t>& data)
    {
        Loop cue,smpl;
        if(data.size()<4 || std::memcmp(data.data(),"RIFF",4)) return {};
        if(data.size()<12 || std::memcmp(data.data()+8,"WAVE",4)) throw std::runtime_error("Invalid RIFF/WAVE sound.");
        const uint64_t declared=uint64_t(U32(data.data()+4))+8;
        // Valve 的部分 WAV 省略了最后一个奇数字节块的对齐填充；音频本体仍完整。
        // Some Valve WAVs omit the final odd-chunk pad byte while retaining complete audio data.
        const bool missingFinalPad=declared==data.size()+1 && (data.size()&1);
        if(declared<12 || (declared>data.size() && !missingFinalPad)) throw std::runtime_error("Truncated RIFF/WAVE sound.");
        const uint64_t limit=missingFinalPad?data.size():declared;
        for(uint64_t offset=12;offset<limit;)
        {
            if(limit-offset<8) throw std::runtime_error("Truncated WAV chunk header.");
            const auto* h=data.data()+offset; const uint64_t size=U32(h+4),begin=offset+8;
            if(size>limit-begin) throw std::runtime_error("Truncated WAV chunk body.");
            const auto* p=data.data()+begin;
            if(!std::memcmp(h,"smpl",4))
            {
                if(size<36) throw std::runtime_error("Truncated WAV smpl header.");
                const uint32_t count=U32(p+28);
                if(uint64_t(count)*24>size-36) throw std::runtime_error("Truncated WAV smpl loops.");
                if(count)
                {
                    if(count!=1 || U32(p+40)!=0) throw std::runtime_error("Only one forward WAV loop is supported.");
                    smpl={true,U32(p+44),uint64_t(U32(p+48))+1};
                    if(smpl.begin>=smpl.end) throw std::runtime_error("Invalid WAV loop interval.");
                }
            }
            else if(!std::memcmp(h,"cue ",4))
            {
                if(size<4 || uint64_t(U32(p))*24>size-4) throw std::runtime_error("Truncated WAV cue points.");
                if(U32(p)) cue={true,U32(p+24),UINT64_MAX};
            }
            const auto next=begin+size+(size&1);
            if(next>limit)
            {
                if((size&1) && begin+size==limit)break;
                throw std::runtime_error("Truncated WAV chunk padding.");
            }
            offset=next;
        }
        return smpl.enabled?smpl:cue;
    }
}
