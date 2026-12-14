// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#include "Log.h"
#include "OS.h"
#include "../BlueTier0API.h"
#include "../BlueCrashLog.h"

// tier0 日志实现：串行化控制台、调试器和滚动文件三个输出端，并提供无锁级别过滤。
// tier0 logger: serializes console, debugger, and rotating-file sinks while providing lock-free level filtering.

#include <atomic>
#include <array>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <mutex>
#include <string>
#include <cerrno>
#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

namespace {
constexpr size_t CrashRecords=32, CrashRecordBytes=4608;
std::atomic_flag crashLogLock=ATOMIC_FLAG_INIT;
char crashRecords[CrashRecords][CrashRecordBytes]{};
char frozenCrashLog[CrashRecords*CrashRecordBytes+128]{};
size_t crashNext=0,crashCount=0;
}
void BlueCrashLog::Record(const char* text) {
    // Losing a contested record is preferable to adding a blocking crash dependency.
    if(!text || crashLogLock.test_and_set(std::memory_order_acquire))return;
    strncpy_s(crashRecords[crashNext],text,_TRUNCATE);
    crashNext=(crashNext+1)%CrashRecords;
    if(crashCount<CrashRecords)++crashCount;
    crashLogLock.clear(std::memory_order_release);
}
void BlueCrashLog::Freeze() {
    if(crashLogLock.test_and_set(std::memory_order_acquire)){
        strcpy_s(frozenCrashLog,"(Recent log snapshot unavailable: a record was being written.)\n");return;
    }
    size_t at=0;
    const size_t first=(crashNext+CrashRecords-crashCount)%CrashRecords;
    for(size_t i=0;i<crashCount;++i){const char* row=crashRecords[(first+i)%CrashRecords];const size_t n=strnlen_s(row,CrashRecordBytes);memcpy(frozenCrashLog+at,row,n);at+=n;}
    if(!at){const char* empty="(No recent log records.)\n";strcpy_s(frozenCrashLog,empty);}else frozenCrashLog[at]=0;
    crashLogLock.clear(std::memory_order_release);
}
const char* BlueCrashLog::Frozen(){return frozenCrashLog;}

namespace
{
    constexpr size_t RecordCapacity = 4608;
    constexpr size_t RecentRecordCount = 128;
    struct LogSubscriber
    {
        uint64_t id = 0;
        BlueLogSink sink = nullptr;
        void* user = nullptr;
    };
    struct LoggerState
    {
        // mutex 保护文件句柄、配置和初始化状态；minimumLevel 可在热路径中原子读取。
        // The mutex protects the file handle, configuration, and lifecycle state; minimumLevel is atomically read on the hot path.
        std::mutex mutex;
        std::atomic<Blue::Log::Level> minimumLevel{ Blue::Log::Level::Trace };
        FILE* file = nullptr;
        std::string filePath;
        uint64_t startNanoseconds = 0;
        uint64_t maximumFileBytes = 0;
        bool writeToConsole = true;
        bool writeToDebugger = true;
        bool flushEveryMessage = false;
        bool initialized = false;
        // 保存少量启动日志，让晚于 Engine 初始化的游戏控制台也能读取。
        // Retain a small startup history for consoles created after Engine initialization.
        std::array<std::array<char, RecordCapacity>, RecentRecordCount> recent{};
        size_t recentNext = 0, recentCount = 0;
        std::array<LogSubscriber, 4> subscribers{};
        uint64_t nextSubscription = 1;
    };

    LoggerState g_logger;

    void Deliver(const LogSubscriber& subscriber, const char* record) noexcept
    {
        // 日志消费者的异常不能破坏原有文件和调试器输出。
        // A consumer exception must not disrupt file or debugger logging.
        try { subscriber.sink(subscriber.user, record); }
        catch (...) { }
    }

    uint64_t __cdecl Subscribe(BlueLogSink sink, void* user, uint32_t replayRecent)
    {
        if (!sink) return 0;
        std::lock_guard<std::mutex> lock(g_logger.mutex);
        for (auto& slot : g_logger.subscribers)
        {
            if (slot.id) continue;
            if (!g_logger.nextSubscription) return 0;
            slot = {g_logger.nextSubscription++, sink, user};
            if (replayRecent)
            {
                const size_t first = (g_logger.recentNext + RecentRecordCount -
                    g_logger.recentCount) % RecentRecordCount;
                for (size_t i = 0; i < g_logger.recentCount; ++i)
                    Deliver(slot, g_logger.recent[(first + i) % RecentRecordCount].data());
            }
            return slot.id;
        }
        return 0;
    }

    uint32_t __cdecl Unsubscribe(uint64_t subscription)
    {
        if (!subscription) return 0;
        // 与 WriteV 共用锁，保证返回后没有仍在执行的消费者回调。
        // Sharing WriteV's lock guarantees no callback remains active on return.
        std::lock_guard<std::mutex> lock(g_logger.mutex);
        for (auto& slot : g_logger.subscribers)
            if (slot.id == subscription) { slot = {}; return 1; }
        return 0;
    }

    const char* BaseName(const char* path)
    {
        // 同时接受 Windows 与 POSIX 分隔符，方便记录来自跨平台构建工具的 __FILE__。
        // Accept both Windows and POSIX separators so __FILE__ emitted by cross-platform build tools is handled correctly.
        if (!path) return "?";
        const char* slash = std::strrchr(path, '/');
        const char* backslash = std::strrchr(path, '\\');
        const char* separator = slash;
        if (!separator || (backslash && backslash > separator)) separator = backslash;
        return separator ? separator + 1 : path;
    }

    void RotateIfNeeded(const std::string& path, uint64_t maximumBytes)
    {
        // 只保留一个 .1 备份；filesystem 的 error_code 重载避免日志初始化抛异常。
        // Keep one .1 backup; filesystem error_code overloads prevent logger initialization from throwing.
        if (path.empty() || maximumBytes == 0) return;
        std::error_code error;
        const auto filePath = std::filesystem::u8path(path);
        if (!std::filesystem::exists(filePath, error) ||
            std::filesystem::file_size(filePath, error) < maximumBytes) return;
        auto backupPath = filePath;
        backupPath += L".1";
        std::filesystem::remove(backupPath, error);
        error.clear();
        std::filesystem::rename(filePath, backupPath, error);
    }

    std::string DefaultLogPath()
    {
        // 默认日志随可执行文件部署，而不是依赖进程可能变化的当前工作目录。
        // The default log follows the executable deployment instead of depending on the process working directory.
        const auto directory = std::filesystem::u8path(Blue::HAL::ExecutableDirectory()) / "logs";
        return (directory / "blue_engine.log").u8string();
    }
}

bool Blue::Log::Initialize(const Config& config)
{
    // 初始化和关闭共享同一互斥锁，使重复调用幂等且不会并发替换 FILE*。
    // Initialization and shutdown share one mutex, making repeated calls idempotent and preventing concurrent FILE* replacement.
    std::lock_guard<std::mutex> lock(g_logger.mutex);
    if (g_logger.initialized) return true;

    g_logger.minimumLevel.store(config.minimumLevel, std::memory_order_release);
    g_logger.maximumFileBytes = config.maximumFileBytes;
    g_logger.writeToConsole = config.writeToConsole;
    g_logger.writeToDebugger = config.writeToDebugger;
    g_logger.flushEveryMessage = config.flushEveryMessage;
    g_logger.startNanoseconds = HAL::MonotonicTimeNanoseconds();
    g_logger.filePath = config.filePath && config.filePath[0] ? config.filePath : DefaultLogPath();

    const auto parent = std::filesystem::u8path(g_logger.filePath).parent_path();
    if (!parent.empty()) HAL::CreateDirectories(parent.u8string().c_str());
    RotateIfNeeded(g_logger.filePath, g_logger.maximumFileBytes);
    // 追加二进制模式不会改写既有日志，也避免 Windows 文本模式的隐式换行转换。
    // Binary append preserves existing logs and avoids implicit Windows text-mode newline translation.
#if defined(_MSC_VER)
    fopen_s(&g_logger.file, g_logger.filePath.c_str(), "ab");
#else
    g_logger.file = std::fopen(g_logger.filePath.c_str(), "ab");
#endif
    const bool hasOutput = g_logger.file != nullptr ||
        g_logger.writeToConsole || g_logger.writeToDebugger;
    if (!hasOutput)
    {
        g_logger.filePath.clear();
        g_logger.startNanoseconds = 0;
        return false;
    }

    g_logger.initialized = true;
    return true;
}

void Blue::Log::Shutdown()
{
    // 在持锁期间 flush/close，保证没有 WriteV 正在使用即将失效的文件句柄。
    // Flush and close while holding the lock so no WriteV can use a handle that is being invalidated.
    std::lock_guard<std::mutex> lock(g_logger.mutex);
    if (g_logger.file)
    {
        std::fflush(g_logger.file);
        std::fclose(g_logger.file);
        g_logger.file = nullptr;
    }
    g_logger.filePath.clear();
    g_logger.subscribers = {};
    g_logger.recentNext = g_logger.recentCount = 0;
    g_logger.initialized = false;
}

bool Blue::Log::IsInitialized()
{
    std::lock_guard<std::mutex> lock(g_logger.mutex);
    return g_logger.initialized;
}

void Blue::Log::SetMinimumLevel(Level level) { g_logger.minimumLevel.store(level, std::memory_order_release); }
Blue::Log::Level Blue::Log::GetMinimumLevel() { return g_logger.minimumLevel.load(std::memory_order_acquire); }

const char* Blue::Log::LevelName(Level level)
{
    switch (level)
    {
    case Level::Trace: return "TRACE";
    case Level::Debug: return "DEBUG";
    case Level::Info: return "INFO ";
    case Level::Warning: return "WARN ";
    case Level::Error: return "ERROR";
    case Level::Fatal: return "FATAL";
    case Level::Off: return "OFF  ";
    default: return "?????";
    }
}

void Blue::Log::Write(Level level, const char* category, const char* file, int line,
    const char* function, const char* format, ...)
{
    va_list arguments;
    va_start(arguments, format);
    WriteV(level, category, file, line, function, format, arguments);
    va_end(arguments);
}

void Blue::Log::WriteV(Level level, const char* category, const char* file, int line,
    const char* function, const char* format, va_list arguments)
{
    // 文件、调试器与订阅回调不能覆盖被记录操作的系统错误码。
    // File/debugger/subscriber sinks must preserve the caller's diagnostic error state.
    struct PreserveError
    {
#if defined(_WIN32)
        DWORD native = GetLastError();
#endif
        int runtime = errno;
        ~PreserveError()
        {
            errno = runtime;
#if defined(_WIN32)
            SetLastError(native);
#endif
        }
    } preserveError;
    // 级别过滤使用原子读取，绝大多数被过滤消息无需争用日志互斥锁。
    // Level filtering uses an atomic read, so most rejected messages never contend on the logger mutex.
    if (level < GetMinimumLevel() || level == Level::Off || !format) return;
    if (!IsInitialized()) Initialize({});

    // 固定栈缓冲区与 _TRUNCATE 保证日志路径不分配内存，并始终以 NUL 结尾。
    // Fixed stack buffers plus _TRUNCATE keep the log path allocation-free and always NUL-terminated.
    char message[4096]{};
#if defined(_MSC_VER)
    _vsnprintf_s(message, sizeof(message), _TRUNCATE, format, arguments);
#else
    std::vsnprintf(message, sizeof(message), format, arguments);
#endif
    const uint64_t elapsedNs = HAL::MonotonicTimeNanoseconds() - g_logger.startNanoseconds;

    char record[4608]{};
#if defined(_MSC_VER)
    _snprintf_s(record, sizeof(record), _TRUNCATE,
        "[%10.3f] [%s] [P%u:T%u] [%s] %s (%s:%d %s)\n",
        static_cast<double>(elapsedNs) / 1000000000.0,
        LevelName(level), HAL::ProcessId(), HAL::ThreadId(),
        category ? category : "General", message, BaseName(file), line,
        function ? function : "?");
#else
    std::snprintf(record, sizeof(record),
        "[%10.3f] [%s] [P%u:T%u] [%s] %s (%s:%d %s)\n",
        static_cast<double>(elapsedNs) / 1000000000.0,
        LevelName(level), HAL::ProcessId(), HAL::ThreadId(),
        category ? category : "General", message, BaseName(file), line,
        function ? function : "?");
#endif

    BlueCrashLog::Record(record);
    // 一条完整记录在同一个临界区写入所有 sink，防止多线程输出相互穿插。
    // One complete record is emitted to every sink in a single critical section, preventing cross-thread interleaving.
    std::lock_guard<std::mutex> lock(g_logger.mutex);
    if (g_logger.writeToConsole) std::fputs(record, level >= Level::Warning ? stderr : stdout);
    if (g_logger.writeToDebugger) HAL::DebugOutput(record);
    if (g_logger.file)
    {
        std::fputs(record, g_logger.file);
        // 警告及以上立即落盘；低级别消息可批量刷新以降低 I/O 成本。
        // Warning-and-higher records flush immediately; lower levels may batch flushing to reduce I/O cost.
        if (g_logger.flushEveryMessage || level >= Level::Warning) std::fflush(g_logger.file);
    }
    std::memcpy(g_logger.recent[g_logger.recentNext].data(), record, sizeof(record));
    g_logger.recentNext = (g_logger.recentNext + 1) % RecentRecordCount;
    if (g_logger.recentCount < RecentRecordCount) ++g_logger.recentCount;
    for (const auto& subscriber : g_logger.subscribers)
        if (subscriber.id) Deliver(subscriber, record);
}

void Blue::Log::Flush()
{
    // 与 WriteV 共用互斥锁，确保刷新边界对应完整记录，而非半条并发输出。
    // Sharing the WriteV mutex makes the flush boundary correspond to complete records, never half a concurrent record.
    std::lock_guard<std::mutex> lock(g_logger.mutex);
    std::fflush(stdout);
    std::fflush(stderr);
    if (g_logger.file) std::fflush(g_logger.file);
}

#if defined(_M_IX86) && !defined(BLUE_TIER0_STATIC)
#pragma comment(linker, "/EXPORT:BlueLog_GetAPI=_BlueLog_GetAPI")
#endif

extern "C" BLUE_TIER0_API const BlueLogAPI* __cdecl BlueLog_GetAPI(uint32_t version, uint32_t size)
{
    static const BlueLogAPI api{sizeof(BlueLogAPI), 1u, Subscribe, Unsubscribe};
    return version == api.version && size == api.size ? &api : nullptr;
}
