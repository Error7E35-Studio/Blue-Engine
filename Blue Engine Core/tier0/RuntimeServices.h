// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once

#include "Platform.h"

#include <cstdint>

namespace Blue::Runtime
{
    // 返回运行时模块启动后的单调时间。
    // Returns monotonic time elapsed since runtime module startup.
    BLUE_TIER0_API double ElapsedSeconds();
    BLUE_TIER0_API uint32_t ElapsedMilliseconds();

    // 刷新日志后立即终止进程，不执行游戏对象的析构。
    // Flushes logs and terminates without destroying game objects.
    [[noreturn]] BLUE_TIER0_API void TerminateProcess(int exitCode);
}