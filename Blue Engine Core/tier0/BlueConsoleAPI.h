// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once

#include <cstdint>

// Blue 控制台接口，不包含 Source 类型。
// Blue console interface without Source types.
struct BlueConsoleAPI
{
    uint32_t size;
    uint32_t version;

    // text 为 UTF-8。成功返回 1，失败返回 0。
    // text is UTF-8. Return one on success, zero on failure.
    uint32_t(__cdecl* WriteColor)(
        uint8_t red,
        uint8_t green,
        uint8_t blue,
        const char* text);
};

using BlueConsoleGetAPIFn =
const BlueConsoleAPI* (__cdecl*)(uint32_t, uint32_t);