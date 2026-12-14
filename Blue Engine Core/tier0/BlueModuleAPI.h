// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once
// Blue 的动态模块服务，只接受本地绝对路径，不包含游戏 SDK 类型。
// Blue dynamic-module service: local absolute paths, no game SDK types.
#include <cstdint>

struct BlueModuleAPI
{
    uint32_t size, version;
    // 返回 Windows 错误码；成功为 0。每次 Load 获得一个独立引用。
    // Return a Windows error code (zero on success); each Load owns one reference.
    uint32_t(__cdecl* Load)(const wchar_t* absolutePath, void** module);
    uint32_t(__cdecl* Release)(void* module);
    void*(__cdecl* Symbol)(void* module, const char* name);
};
using BlueModuleGetAPIFn = const BlueModuleAPI*(__cdecl*)(uint32_t, uint32_t);
