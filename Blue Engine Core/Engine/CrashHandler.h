// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once
#include "../tier0/BlueCrashAPI.h"
// Engine detects errors and supplies host hooks; tier0 owns crash handling.
namespace BlueCrashHandler {
void Install();
void Shutdown();
void SetMainWindowHandle(void*);
void SetRendererShutdownCallback(BlueCrashShutdownCallback);
void Fatal(const char*,const char*,const char*,int);
void ReportExternal(const char*,const char*);
void WaitIfCrashing();
}
#define BLUE_FATAL(reason) BlueCrashHandler::Fatal(reason,__FILE__,__FUNCTION__,__LINE__)
