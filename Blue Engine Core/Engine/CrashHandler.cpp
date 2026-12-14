// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#include "CrashHandler.h"
#include "../tier0/DebugPolicy.h"
#include <exception>
#include <cstdlib>
namespace {
const BlueCrashAPI& Crash() { return *BlueCrash_GetAPI(1,sizeof(BlueCrashAPI)); }
std::terminate_handler previousTerminate=nullptr;
[[noreturn]] void OnTerminate() {
    Crash().ReportExternal("std::terminate called in Engine", "Engine CRT");
    TerminateProcess(GetCurrentProcess(),1);
    std::abort();
}
}
void BlueCrashHandler::Install() {
    Crash().Install();
    if(!previousTerminate && !Blue::Debug::NoCoreDebug())previousTerminate=std::set_terminate(OnTerminate);
}
void BlueCrashHandler::Shutdown() {
    Crash().WaitIfCrashing();
    Crash().SetRendererShutdownCallback(nullptr);
    Crash().SetMainWindowHandle(nullptr);
    if(previousTerminate){std::set_terminate(previousTerminate);previousTerminate=nullptr;}
}
void BlueCrashHandler::SetMainWindowHandle(void* window){Crash().SetMainWindowHandle(window);}
void BlueCrashHandler::SetRendererShutdownCallback(BlueCrashShutdownCallback callback){Crash().SetRendererShutdownCallback(callback);}
void BlueCrashHandler::WaitIfCrashing(){Crash().WaitIfCrashing();}
void BlueCrashHandler::Fatal(const char* reason,const char* file,const char* function,int line){Crash().Fatal(reason,file,function,line);}
void BlueCrashHandler::ReportExternal(const char* reason,const char* operation){Crash().ReportExternal(reason,operation);}
// Retained Engine exports for existing module compatibility; all handling is in tier0.
extern "C" __declspec(dllexport) void __cdecl BlueEngine_ReportBridgeTerminate(const char* reason,const char* operation){Crash().ReportExternal(reason,operation);}
extern "C" __declspec(dllexport) void __cdecl BlueEngine_ReportFatal(const char* reason,const char* operation){Crash().ReportExternal(reason,operation);}
