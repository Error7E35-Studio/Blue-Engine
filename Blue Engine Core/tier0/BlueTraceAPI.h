// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once

#include <cstdint>

// Blue 自己的跟踪接口，不包含 Source 类型。
// Blue-owned tracing interface without Source types.
struct BlueTraceAPI
{
    uint32_t size;
    uint32_t version;

    int64_t(__cdecl* Begin)(const char* name);
    int64_t(__cdecl* End)(const char* name, int64_t start);
};

using BlueTraceGetAPIFn =
const BlueTraceAPI* (__cdecl*)(uint32_t version, uint32_t size);