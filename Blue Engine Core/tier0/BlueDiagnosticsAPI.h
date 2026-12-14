// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once

#include <cstdint>

// Blue 自己的内存信息，不包含 Source 类型。
// Blue-owned memory information without Source types.
struct BlueMemorySnapshot
{
    uint64_t physicalTotal;
    uint64_t physicalAvailable;
    uint64_t virtualTotal;
    uint64_t virtualAvailable;
};

struct BlueDiagnosticsAPI
{
    uint32_t size;
    uint32_t version;

    // 成功返回 1，失败返回 0。
    // Return one on success, zero on failure.
    uint32_t(__cdecl* QueryMemory)(BlueMemorySnapshot* output);

    // suffix 为 UTF-8；error 接收 Windows 错误码。
    // suffix is UTF-8; error receives a Windows error code.
    uint32_t(__cdecl* WriteDump)(
        const char* suffix,
        uint32_t* error);
};

using BlueDiagnosticsGetAPIFn =
const BlueDiagnosticsAPI* (__cdecl*)(uint32_t, uint32_t);