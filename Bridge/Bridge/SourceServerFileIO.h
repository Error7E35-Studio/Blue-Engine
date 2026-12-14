// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once
#include "ContentSystem.h"
#include "SourceFileIOBinding.h"
#include <cstdio>

namespace BlueSource
{
    inline int CompareServerFileTimes(const ContentSystem& content,const char* first,const char* second,int* output)
    {
        if(!output)return 0;
        try
        {
            const auto a=ServerFilePath(first),b=ServerFilePath(second);uint64_t ta=0,tb=0;std::string error;
            if(!content.GetFileTimestamp(a,ta,error) || !content.GetFileTimestamp(b,tb,error))
            {BlueTier0Binding::Get().WriteText(BlueTier0LogLevel::Warning,"CompareFileTime",error.c_str());return 0;}
            *output=ta<tb?-1:(ta>tb?1:0);return 1;
        }
        catch(const std::exception& e){BlueTier0Binding::Get().WriteText(BlueTier0LogLevel::Warning,"CompareFileTime",e.what());}
        catch(...){BlueTier0Binding::Get().WriteText(BlueTier0LogLevel::Warning,"CompareFileTime","Unexpected file metadata error.");}
        return 0;
    }
    inline bool CopyServerFile(const ContentSystem& content,const std::string& root,const char* source,const char* destination)
    {
        try
        {
            const auto src=ServerFilePath(source),dst=ServerFilePath(destination);
            std::vector<uint8_t> bytes;std::string backing,error;
            if(!content.ReadFile(src,bytes,backing,error))
            {BlueTier0Binding::Get().WriteText(BlueTier0LogLevel::Warning,"CopyFile",error.c_str());return false;}
            uint32_t native=0;const auto result=FileIO().WriteAtomic(root.c_str(),dst.c_str(),bytes.data(),bytes.size(),&native);
            if(result!=BlueEntityResult::Ok)
            {
                char message[160]{};std::snprintf(message,sizeof(message),"Core file copy failed: status=%u Win32=%u",uint32_t(result),native);
                BlueTier0Binding::Get().WriteText(BlueTier0LogLevel::Warning,"CopyFile",message);return false;
            }
            return true;
        }
        catch(const std::exception& e){BlueTier0Binding::Get().WriteText(BlueTier0LogLevel::Warning,"CopyFile",e.what());}
        catch(...){BlueTier0Binding::Get().WriteText(BlueTier0LogLevel::Warning,"CopyFile","Unexpected file copy error.");}
        return false;
    }
}
