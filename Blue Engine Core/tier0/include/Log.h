// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once


#include "Platform.h"

#include <cstdarg>
#include <cstdint>

namespace Blue::Log
{
    // 严重度从最详细到完全禁用排序，可直接用于 minimumLevel 过滤。
    // Severity is ordered from most verbose to disabled for direct minimumLevel filtering.
    enum class Level : uint8_t
    {
        Trace = 0, Debug, Info, Warning, Error, Fatal, Off
    };

    // 日志输出策略。filePath 为 nullptr 时不创建文件；路径字符串只需在
    // Initialize 调用期间有效，因为实现会复制所需状态。
    // Logging policy. A null filePath disables file output. The path only needs to
    // remain valid during Initialize because the implementation copies its state.
    struct Config
    {
        Level minimumLevel = Level::Trace;
        const char* filePath = nullptr;
        uint64_t maximumFileBytes = 8ULL * 1024ULL * 1024ULL;
        bool writeToConsole = true;
        bool writeToDebugger = true;
        bool flushEveryMessage = false;
    };

    // Initialize/Shutdown 管理全局线程安全记录器；业务代码优先使用下方宏，
    // 以自动捕获文件、行号和函数名。
    // Initialize/Shutdown manage the process-wide thread-safe logger. Application
    // code should prefer the macros below to capture file, line, and function data.
    BLUE_TIER0_API bool Initialize(const Config& config = {});
    BLUE_TIER0_API void Shutdown();
    BLUE_TIER0_API bool IsInitialized();
    BLUE_TIER0_API void SetMinimumLevel(Level level);
    BLUE_TIER0_API Level GetMinimumLevel();
    BLUE_TIER0_API const char* LevelName(Level level);

    // printf 风格格式化接口；format 及其参数必须严格匹配。
    // printf-style formatting interface; format specifiers must match arguments.
    BLUE_TIER0_API void Write(Level level, const char* category, const char* file, int line,
        const char* function, const char* format, ...);
    BLUE_TIER0_API void WriteV(Level level, const char* category, const char* file, int line,
        const char* function, const char* format, va_list arguments);
    BLUE_TIER0_API void Flush();
}

// 宏保留调用现场。category 应使用稳定的短 UTF-8 名称，便于筛选日志。
// Macros preserve the call site. category should be a stable short UTF-8 name for filtering.
#define BLUE_LOG_TRACE(category, ...) ::Blue::Log::Write(::Blue::Log::Level::Trace, category, __FILE__, __LINE__, __FUNCTION__, __VA_ARGS__)
#define BLUE_LOG_DEBUG(category, ...) ::Blue::Log::Write(::Blue::Log::Level::Debug, category, __FILE__, __LINE__, __FUNCTION__, __VA_ARGS__)
#define BLUE_LOG_INFO(category, ...) ::Blue::Log::Write(::Blue::Log::Level::Info, category, __FILE__, __LINE__, __FUNCTION__, __VA_ARGS__)
#define BLUE_LOG_WARNING(category, ...) ::Blue::Log::Write(::Blue::Log::Level::Warning, category, __FILE__, __LINE__, __FUNCTION__, __VA_ARGS__)
#define BLUE_LOG_ERROR(category, ...) ::Blue::Log::Write(::Blue::Log::Level::Error, category, __FILE__, __LINE__, __FUNCTION__, __VA_ARGS__)
#define BLUE_LOG_FATAL(category, ...) ::Blue::Log::Write(::Blue::Log::Level::Fatal, category, __FILE__, __LINE__, __FUNCTION__, __VA_ARGS__)
