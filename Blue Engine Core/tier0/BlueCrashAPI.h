// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once
#include <cstdint>
#include "include/Platform.h"

// Process-wide Blue crash service. No Engine, renderer, or SDK types cross this ABI.
struct BlueCrashInfo
{
    const char* reason = nullptr;
    const char* file = nullptr;
    const char* function = nullptr;
    int line = 0;

    uint32_t exceptionCode = 0;
    void* exceptionAddress = nullptr;
};

using BlueCrashShutdownCallback = void (*)();

struct BlueCrashAPI
{
    uint32_t size, version;
    void (__cdecl *Install)();
    void (__cdecl *Shutdown)();
    void (__cdecl *SetMainWindowHandle)(void*);
    void (__cdecl *SetRendererShutdownCallback)(BlueCrashShutdownCallback);
    void (__cdecl *Fatal)(const char*, const char*, const char*, int);
    void (__cdecl *ReportExternal)(const char*, const char*);
    void (__cdecl *WaitIfCrashing)();
};
using BlueCrashGetAPIFn = const BlueCrashAPI* (__cdecl *)(uint32_t, uint32_t);
extern "C" BLUE_TIER0_API const BlueCrashAPI* __cdecl BlueCrash_GetAPI(uint32_t version, uint32_t size);
