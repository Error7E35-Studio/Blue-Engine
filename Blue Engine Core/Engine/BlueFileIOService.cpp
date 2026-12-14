// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#include "BlueFileIOAPI.h"
#include "BlueWorldServicesInternal.h"
#ifndef NOMINMAX
#define NOMINMAX
#endif
#define WIN32_LEAN_AND_MEAN
#include <Windows.h>
#include <atomic>
#include <algorithm>
#include <filesystem>
#include <limits>
#include <stdexcept>
#include <string>
#include <iostream>

namespace
{
    using R=BlueEntityResult;
    struct Invalid{};
    std::wstring Wide(const char* input)
    {
        if(!input)throw Invalid{};size_t n=0;while(n<=32767 && input[n])++n;
        if(!n || n>32767)throw Invalid{};
        const int count=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,input,int(n),nullptr,0);
        if(!count)throw Invalid{};std::wstring output(count,0);
        if(MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,input,int(n),output.data(),count)!=count)throw Invalid{};
        return output;
    }
    R Error(DWORD error,uint32_t* output)
    {
        if(output)*output=error;
        return error==ERROR_FILE_NOT_FOUND || error==ERROR_PATH_NOT_FOUND?R::NotReady:R::InternalError;
    }
    template<class F>R Call(uint32_t* error,F&& f)
    {
        if(error)*error=0;
        try{return f();}
        catch(const Invalid&){if(error)*error=ERROR_INVALID_PARAMETER;return R::InvalidArgument;}
        catch(const std::bad_alloc&){if(error)*error=ERROR_NOT_ENOUGH_MEMORY;return R::AllocationFailed;}
        catch(const std::filesystem::filesystem_error& e){return Error(DWORD(e.code().value()),error);}
        catch(...){if(error)*error=ERROR_GEN_FAILURE;return R::InternalError;}
    }
    struct File
    {
        HANDLE value=INVALID_HANDLE_VALUE;
        explicit File(HANDLE h):value(h){}
        ~File(){if(value!=INVALID_HANDLE_VALUE)CloseHandle(value);}
        void Close(){if(value!=INVALID_HANDLE_VALUE){CloseHandle(value);value=INVALID_HANDLE_VALUE;}}
    };
    R __cdecl Query(const char* path,BlueFileInfo* output,uint32_t* error)
    {
        if(!output || output->size!=sizeof(*output)){if(error)*error=ERROR_INVALID_PARAMETER;return R::InvalidArgument;}
        return Call(error,[&]{const auto wide=Wide(path);File file(CreateFileW(wide.c_str(),FILE_READ_ATTRIBUTES,
            FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr));
            if(file.value==INVALID_HANDLE_VALUE)return Error(GetLastError(),error);
            BY_HANDLE_FILE_INFORMATION info{};if(!GetFileInformationByHandle(file.value,&info))return Error(GetLastError(),error);
            if(info.dwFileAttributes&FILE_ATTRIBUTE_DIRECTORY)return Error(ERROR_DIRECTORY,error);
            BlueFileInfo pending{};pending.size=sizeof(pending);
            pending.bytes=(uint64_t(info.nFileSizeHigh)<<32)|info.nFileSizeLow;
            pending.modifiedUtc100ns=(uint64_t(info.ftLastWriteTime.dwHighDateTime)<<32)|info.ftLastWriteTime.dwLowDateTime;
            *output=pending;return R::Ok;});
    }
    bool Within(const std::filesystem::path& root,const std::filesystem::path& target)
    {
        auto child=target.begin();for(const auto& component:root)
        {
            if(child==target.end())return false;
            const auto a=component.native(),b=child->native();
            if(CompareStringOrdinal(a.c_str(),int(a.size()),b.c_str(),int(b.size()),TRUE)!=CSTR_EQUAL)return false;
            ++child;
        }
        return true;
    }
    R __cdecl Write(const char* rootInput,const char* relativeInput,const uint8_t* bytes,uint64_t count,uint32_t* error)
    {
        if((count && !bytes) || count>256ull*1024*1024){if(error)*error=ERROR_INVALID_PARAMETER;return R::InvalidArgument;}
        const char* phase="validate path";
        const auto result=Call(error,[&]{
            const std::filesystem::path relative(Wide(relativeInput));
            if(relative.has_root_name() || relative.has_root_directory() || relative.is_absolute())throw Invalid{};
            for(const auto& part:relative)
            {
                const auto name=part.native();
                if(name.empty() || name==L"." || name==L".." || name.back()==L'.' || name.back()==L' ' ||
                    name.find_first_of(L":*?\"<>|")!=std::wstring::npos)throw Invalid{};
            }
            phase="resolve root";
            const auto root=std::filesystem::canonical(std::filesystem::path(Wide(rootInput)));
            if(!std::filesystem::is_directory(root))return Error(ERROR_DIRECTORY,error);
            const auto target=root/relative;
            phase="resolve destination directory";
            const auto parent=std::filesystem::canonical(target.parent_path());
            if(!Within(root,parent))throw Invalid{};
            // 文件名由调用方给出；临时文件只在已解析的父目录中创建。
            // Create the private temporary file in the resolved destination directory.
            const auto destination=parent/target.filename();
            std::filesystem::path temporary;HANDLE raw=INVALID_HANDLE_VALUE;
            static std::atomic<uint64_t> serial{1};
            phase="create temporary file";
            for(int attempt=0;attempt<64;++attempt)
            {
                temporary=parent/(L".blue-copy-"+std::to_wstring(GetCurrentProcessId())+L"-"+std::to_wstring(serial.fetch_add(1))+L".tmp");
                raw=CreateFileW(temporary.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_TEMPORARY|FILE_FLAG_WRITE_THROUGH,nullptr);
                if(raw!=INVALID_HANDLE_VALUE)break;
                const auto nativeError=GetLastError();
                if(nativeError!=ERROR_FILE_EXISTS)
                {
                    std::wcerr<<L"[FileIO] temporary path="<<temporary.native()<<L'\n';
                    return Error(nativeError,error);
                }
            }
            if(raw==INVALID_HANDLE_VALUE)return Error(ERROR_FILE_EXISTS,error);
            File file(raw);
            struct RemoveTemporary
            {
                const std::filesystem::path& path;bool committed=false;
                ~RemoveTemporary(){if(!committed)DeleteFileW(path.c_str());}
            } cleanup{temporary};
            // 失败清理前必须关闭句柄，避免共享模式阻止删除。
            // Close before cleanup on every failure path.
            uint64_t written=0;
            phase="write temporary file";
            while(written<count)
            {
                const auto chunk=DWORD((std::min)(count-written,uint64_t(1024*1024)));DWORD actual=0;
                if(!WriteFile(file.value,bytes+written,chunk,&actual,nullptr) || actual!=chunk)
                {const auto code=GetLastError();file.Close();return Error(code?code:ERROR_WRITE_FAULT,error);}
                written+=actual;
            }
            phase="flush temporary file";
            if(!FlushFileBuffers(file.value)){const auto code=GetLastError();file.Close();return Error(code,error);}
            file.Close();
            phase="replace destination";
            if(!MoveFileExW(temporary.c_str(),destination.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH))return Error(GetLastError(),error);
            cleanup.committed=true;return R::Ok;});
        // 记录失败阶段，不把原子提交失败简化成无法定位的“保存失败”。
        // Report the failed step so atomic-save failures remain actionable.
        if(result!=R::Ok)std::cerr<<"[FileIO] "<<phase<<" failed: Windows error="<<(error?*error:0)
            <<" path="<<(rootInput?rootInput:"")<<'/'<<(relativeInput?relativeInput:"")<<'\n';
        return result;
    }
    const BlueFileIOAPI api{sizeof(BlueFileIOAPI),1,&Query,&Write};
}
BLUE_WORLD_SERVICE_EXPORT const BlueFileIOAPI* __cdecl BlueEngine_GetFileIOAPI(uint32_t v,uint32_t s)
{return v==api.version && s==api.size?&api:nullptr;}
