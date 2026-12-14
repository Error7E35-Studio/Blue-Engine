// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once

// Bridge 崩溃捕获入口。
// Bridge crash capture entry points.
//
// Bridge 使用静态 CRT（/MT），Engine.dll 安装的进程级 std::terminate 处理器
// 不会对这里抛出的异常生效；因此 Bridge 必须自己安装 terminate 处理器，
// 否则未捕获异常会直接走到 CRT abort，什么记录都不留。
// Bridge links the static CRT, so the terminate handler installed by Engine.dll
// never runs for exceptions thrown here. Bridge installs its own handler,
// otherwise an uncaught exception reaches the CRT abort with no record.
namespace BlueSource::Crash
{
    // 幂等安装：进程内只替换一次 std::terminate。
    // Idempotent: replaces std::terminate once per process.
    void Install();

    // 记录当前线程正在执行的 Bridge 操作，崩溃报告会带上它。
    // Record the Bridge operation running on this thread; the crash report
    // includes it. Only literal or short-lived text, copied immediately.
    void SetOperation(const char* operation) noexcept;

    // 致命错误（Source 的 Error / AssertFatal）统一走 Engine 崩溃界面，
    // 不再由 Bridge 静默 TerminateProcess。
    // Fatal errors (Source Error / AssertFatal) go through Engine's crash
    // screen instead of a silent TerminateProcess from Bridge.
    [[noreturn]] void Fatal(const char* message) noexcept;
}
