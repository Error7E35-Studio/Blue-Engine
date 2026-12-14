// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once
#include "BlueWorldServiceBinding.h"
#include "../../Blue Engine Core/Engine/BlueFileIOAPI.h"
#include <stdexcept>
#include <string>

namespace BlueSource
{
    inline const BlueFileIOAPI& FileIO()
    {
        const auto& api=BlueWorldServiceBinding::Acquire<BlueFileIOAPI>("BlueEngine_GetFileIOAPI",1);
        if(!api.QueryFile || !api.WriteAtomic)BlueTier0Binding::Fail("Incomplete Engine file I/O API.");
        return api;
    }
    inline std::string ServerFilePath(const char* input)
    {
        if(!input)throw std::runtime_error("Missing logical file path.");
        size_t n=0;while(n<=1023 && input[n])++n;
        if(!n || n>1023)throw std::runtime_error("Invalid logical file path length.");
        std::string output(input,n);
        for(auto& c:output)
        {
            if(c=='\\')c='/';
            if(static_cast<unsigned char>(c)<32 || c==':' || c=='*' || c=='?' || c=='"' || c=='<' || c=='>' || c=='|')
                throw std::runtime_error("Invalid logical file path character.");
        }
        size_t start=0;while(start<=output.size())
        {
            const auto slash=output.find('/',start);const auto part=output.substr(start,slash==std::string::npos?output.size()-start:slash-start);
            if(part.empty() || part=="." || part=="..")throw std::runtime_error("Invalid logical file path component.");
            if(slash==std::string::npos)break;start=slash+1;
        }
        return output;
    }
}
