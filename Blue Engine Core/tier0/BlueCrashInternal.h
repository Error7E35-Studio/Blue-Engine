// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once
#include "BlueCrashAPI.h"
namespace BlueTier0Crash
{
    void Install();
    void Shutdown();
    void SetMainWindowHandle(void*);
    void SetRendererShutdownCallback(BlueCrashShutdownCallback);
    void Fatal(const char*,const char*,const char*,int);
    void ReportExternal(const char*,const char*);
    void WaitIfCrashing();
}
