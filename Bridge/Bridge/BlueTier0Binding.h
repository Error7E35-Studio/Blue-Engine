// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once

#include "BlueTier0API.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <Windows.h>
#include <cstdio>
#include <cstdlib>

#include "BridgeCrashCapture.h"

namespace BlueTier0Binding
{
    // 无法连接时不能返回假成功或继续调用空指针。
    // Fail explicitly instead of returning fake success or calling null pointers.
    [[noreturn]] inline void Fail(const char* message)
    {
        OutputDebugStringA("[BlueBridge] ");
        OutputDebugStringA(message);
        OutputDebugStringA("\n");

        // abort 会绕过所有处理器和 Engine 崩溃界面；所有 Fail 统一走 Blue 的
        // 崩溃报告路径，保证“崩溃必定可见”。
        // abort bypasses every handler and Engine's crash screen; every Fail goes
        // through Blue's crash report so a crash is always visible.
        BlueSource::Crash::Fatal(message ? message : "Bridge fatal error");
    }

    inline const BlueTier0API& Get()
    {
        // C++ 保证局部静态初始化线程安全。
        // Function-local static initialization is thread-safe.
        static const BlueTier0API* api = []() -> const BlueTier0API*
            {
                HMODULE module = nullptr;

                // 获取并增加已加载模块的引用计数。
                // Acquire a reference to the already-loaded module.
                if (!GetModuleHandleExW(0, L"tier0.dll", &module))
                {
                    Fail("Blue tier0.dll must be loaded before using the bridge.");
                }

                const auto query = reinterpret_cast<BlueTier0GetAPIFn>(
                    GetProcAddress(module, "BlueTier0_GetAPI"));

                if (!query)
                {
                    Fail("Loaded tier0.dll does not export BlueTier0_GetAPI.");
                }

                const BlueTier0API* result = query(
                    1u,
                    static_cast<uint32_t>(sizeof(BlueTier0API)));

                if (!result ||
                    result->version != 1u ||
                    result->size != sizeof(BlueTier0API) ||
                    !result->WriteText ||
                    !result->ThreadId ||
                    !result->SleepMilliseconds ||
                    !result->IsDebuggerAttached ||
                    !result->ElapsedSeconds ||
                    !result->ElapsedMilliseconds ||
                    !result->TerminateProcess)
                {
                    Fail("Blue tier0 API version, size, or function table is invalid.");
                }

                // 有意保留模块引用直到进程退出，保证函数表始终有效。
                // Retain the module reference until process exit to keep the table valid.
                return result;
            }();

        return *api;
    }

    [[noreturn]] inline void Exit(int exitCode)
    {
        // 记录退出请求：即使随后快速失败，也能知道是谁要求的。
        // Record the exit request before it can fastfail.
        BlueSource::Crash::SetOperation("Exit requested");
        Get().TerminateProcess(exitCode);

        // 函数指针类型本身不能保证 noreturn，防御异常实现。
        // Defend against an implementation that unexpectedly returns.
        Fail("Blue tier0 TerminateProcess unexpectedly returned.");
    }
}