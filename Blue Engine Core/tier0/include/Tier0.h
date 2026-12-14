// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once

#include "Platform.h"
#include "Types.h"
#include "BlueAssert.h"
#include "OS.h"
#include "Log.h"

namespace Blue::Tier0
{
    // Tier0 process lifecycle / Tier0 进程生命周期
    // 中文：Initialize 必须先于日志、HAL 和 SIMD 服务使用；重复调用安全且不
    // 重建状态。Shutdown 冲刷日志并撤销架构发布，也允许重复调用。系统信息
    // 按值返回，不向调用方泄漏内部字符串、缓存或平台句柄。
    // English: Initialize precedes logging, HAL, and SIMD use and is idempotent.
    // Shutdown flushes diagnostics and tears down architecture publication and is
    // also idempotent. System information is returned by value with no handles.
    // tier0 启动策略。logging 会原样转交日志子系统。
    // tier0 startup policy. The logging member is forwarded unchanged to Log.
    struct Config
    {
        Log::Config logging{};
        bool logSystemInformation = true;
    };

    // 引用计数式生命周期：每次成功 Initialize 必须匹配一次 Shutdown。
    // Reference-counted lifetime: every successful Initialize must be paired with
    // one Shutdown. Repeated initialization does not recreate HAL or logging state.
    BLUE_TIER0_API bool Initialize(const Config& config = {});
    BLUE_TIER0_API void Shutdown();
    BLUE_TIER0_API bool IsInitialized();
}
