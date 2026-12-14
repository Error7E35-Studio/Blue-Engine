// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#include "BlueAssert.h"
#include "OS.h"
#include "Log.h"
#include "../RuntimeServices.h"
#include "../DebugPolicy.h"
#include "../BlueCrashInternal.h"

#include <cstdio>

// 断言始终记录；调试开关决定是否主动中断或终止。
// Always record assertions; the override controls breaks and termination.
void Blue::Debug::ReportAssertion(
    const char* expression,
    const char* message,
    const char* file,
    int line,
    const char* function,
    bool fatal)
{
    Log::Write(
        fatal ? Log::Level::Fatal : Log::Level::Error,
        "Assert",
        file,
        line,
        function,
        "Assertion failed: %s%s%s",
        expression ? expression : "(null)",
        message ? " - " : "",
        message ? message : "");

    Log::Flush();

    if (NoCoreDebug())
    {
        OutputDebugStringA(
            "[Blue] -nocoredebug 1: assertion break/abort suppressed.\n");

        // 包括 fatal 断言，均返回调用方继续执行。
        // Return to the caller even for fatal assertions.
        return;
    }

    if (HAL::IsDebuggerAttached())
        HAL::DebugBreak();

    if (fatal)
    {
        BlueTier0Crash::Fatal(message ? message : expression,file,function,line);
        Blue::Runtime::TerminateProcess(3);
    }
}