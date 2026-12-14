// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once

// Native Win32 crash UI / Win32 原生崩溃界面
//
// 中文：崩溃路径不能依赖 GLFW、bgfx 或已受损的引擎堆状态，因此使用
// 最小 Win32 UI 显示诊断并终止进程。该入口不返回。
// English: The crash path cannot depend on GLFW, bgfx, or potentially damaged
// engine heap state, so a minimal native Win32 UI reports diagnostics and exits.
// The entry point is intentionally non-returning.

#include "BlueCrashAPI.h"

namespace BlueCrashScreenWin32
{
    // The frozen host thread may pump only the tier0 takeover procedure.
    void PumpHostMessages(void* hwnd);
    [[noreturn]]
    void ShowCrashWindowAndExit(const BlueCrashInfo& info, void* targetHwnd);
}
