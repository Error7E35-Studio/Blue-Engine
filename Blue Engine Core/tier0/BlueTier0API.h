// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once

#include <cstdint>

// Blue 自有协议，不导入实现符号，不包含 Source 类型。
// Blue-owned protocol: no imported implementation symbols or Source types.
enum class BlueTier0LogLevel : uint32_t { Debug, Info, Warning, Error, Fatal };

// V1 布局固定；不兼容变更必须增加版本。
// Keep the V1 layout fixed; incompatible changes require a new version.
struct BlueTier0API
{
    uint32_t size;
    uint32_t version;
    void (__cdecl* WriteText)(BlueTier0LogLevel, const char* entry, const char* text);
    uint32_t (__cdecl* ThreadId)();
    void (__cdecl* SleepMilliseconds)(uint32_t);
    uint32_t (__cdecl* IsDebuggerAttached)();
    double (__cdecl* ElapsedSeconds)();
    uint32_t (__cdecl* ElapsedMilliseconds)();
    void (__cdecl* TerminateProcess)(int);
};

using BlueTier0GetAPIFn = const BlueTier0API* (__cdecl*)(uint32_t version, uint32_t size);

// 独立日志协议，不改变既有 Tier0 V1 布局，也不包含 UI/Source 类型。
// Separate log protocol: preserve Tier0 V1 layout and keep UI/Source types out.
using BlueLogSink = void (__cdecl*)(void* user, const char* utf8Record);
struct BlueLogAPI
{
    uint32_t size;
    uint32_t version;

    // 回调只借用文本，可在任意记录线程执行；只允许排队，不可重入日志服务。
    // Callbacks borrow text on logging threads; enqueue only, never reenter logging.
    uint64_t (__cdecl* Subscribe)(BlueLogSink, void* user, uint32_t replayRecent);

    // 返回前等待当前回调结束，之后调用方可以安全卸载其模块。
    // Wait for active delivery before returning so the consumer can unload safely.
    uint32_t (__cdecl* Unsubscribe)(uint64_t subscription);
};
using BlueLogGetAPIFn = const BlueLogAPI* (__cdecl*)(uint32_t version, uint32_t size);
