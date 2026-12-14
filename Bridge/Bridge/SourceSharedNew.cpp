// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

// Bridge 的 SDK/宿主共享分配边界。
// Shared allocation boundary for the SDK adapter and its host.
#if !defined(BLUE_BRIDGE_STATIC)
#include "../../Blue Engine Core/tier0/BlueSharedNew.inl"
#include <cerrno>
#include <cstring>

// 静态 CRT 和 SDK 预编译库也会调用 C 分配函数；只重定向 new/delete 并不足够。
// Static CRT/SDK libraries also call C allocators; overriding new/delete alone is insufficient.
// 只编译进 Bridge，tier0 的分配器元数据继续使用 tier0 自己的 CRT，避免递归。
// Compile in Bridge only: tier0 allocator metadata retains its independent CRT to avoid recursion.
namespace
{
void* CAllocate(size_t bytes) noexcept
{
    const auto* api=Memory();void* result=api?api->Allocate(bytes):nullptr;
    if(!result)errno=ENOMEM;return result;
}
void* CReallocate(void* memory,size_t bytes) noexcept
{
    const auto* api=Memory();if(!api){errno=ENOMEM;return nullptr;}
    if(!memory)return CAllocate(bytes);
    if(!bytes){Release(memory);return nullptr;}
    void* result=api->Reallocate(memory,bytes);if(!result)errno=ENOMEM;return result;
}
void* CCallocate(size_t count,size_t bytes) noexcept
{
    if(bytes && count>SIZE_MAX/bytes){errno=ENOMEM;return nullptr;}
    void* result=CAllocate(count*bytes);if(result)std::memset(result,0,count*bytes);return result;
}
size_t CSize(void* memory) noexcept
{
    uint64_t bytes=0;const auto* api=Memory();
    if(!api || !api->GetSize(memory,&bytes)){errno=EINVAL;return SIZE_MAX;}
    return size_t(bytes);
}
void* CRecallocate(void* memory,size_t count,size_t bytes) noexcept
{
    if(bytes && count>SIZE_MAX/bytes){errno=ENOMEM;return nullptr;}
    const auto before=memory?CSize(memory):0;if(before==SIZE_MAX)return nullptr;
    const auto total=count*bytes;void* result=CReallocate(memory,total);
    if(result && total>before)std::memset(static_cast<uint8_t*>(result)+before,0,total-before);
    return result;
}
}
extern "C"
{
void* __cdecl malloc(size_t bytes){return CAllocate(bytes);}
void* __cdecl _malloc_base(size_t bytes){return CAllocate(bytes);}
void __cdecl free(void* memory){Release(memory);}
void __cdecl _free_base(void* memory){Release(memory);}
void* __cdecl realloc(void* memory,size_t bytes){return CReallocate(memory,bytes);}
void* __cdecl _realloc_base(void* memory,size_t bytes){return CReallocate(memory,bytes);}
void* __cdecl calloc(size_t count,size_t bytes){return CCallocate(count,bytes);}
void* __cdecl _calloc_base(size_t count,size_t bytes){return CCallocate(count,bytes);}
void* __cdecl _recalloc(void* memory,size_t count,size_t bytes){return CRecallocate(memory,count,bytes);}
void* __cdecl _recalloc_base(void* memory,size_t count,size_t bytes){return CRecallocate(memory,count,bytes);}
size_t __cdecl _msize(void* memory){return CSize(memory);}
size_t __cdecl _msize_base(void* memory) noexcept{return CSize(memory);}
}
#endif
