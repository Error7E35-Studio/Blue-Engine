// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once

#include <cstdint>

// Blue 自有线程局部存储服务。
// Blue-owned thread-local storage services.
struct BlueTlsAPI
{
    uint32_t size;
    uint32_t version;

    // 返回成功状态；索引通过输出参数返回。
    // Return success status; write the allocated index to the output.
    uint32_t(__cdecl* Allocate)(uint32_t* index);
    uint32_t(__cdecl* Release)(uint32_t index);
    uint32_t(__cdecl* Read)(uint32_t index, void** value);
    uint32_t(__cdecl* Write)(uint32_t index, void* value);
};

using BlueTlsGetAPIFn = const BlueTlsAPI* (__cdecl*)(
    uint32_t version,
    uint32_t size);