// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once


#include "Platform.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace Blue::Architecture
{
    class IArchitecture;
    enum class SIMDType : uint8_t;
}

namespace Blue::HAL
{
    // 便于日志/故障报告使用的系统快照；字符串采用 UTF-8。
    // Snapshot intended for logs and crash reports; all strings are UTF-8.
    // 数值为初始化时的最佳估计，平台无法提供时允许为 0。
    // Numeric fields are best-effort values at initialization and may be zero when
    // the platform cannot provide them.
    struct SystemInfo
    {
        std::string operatingSystem;
        std::string architecture;
        std::string cpuVendor;
        std::string cpuBrand;
        std::string simdFeatures;
        std::string defaultSIMDBackend;
        std::string computerName;
        std::string userName;
        uint32_t physicalCoreCount = 0;
        uint32_t logicalProcessorCount = 0;
        uint32_t performanceCoreCount = 0;
        uint32_t efficiencyCoreCount = 0;
        uint32_t appleMSeriesGeneration = 0;
        uint32_t cacheLineSize = 0;
        uint32_t simdFloat32LaneCount = 0;
        uint32_t pageSize = 0;
        uint64_t physicalMemoryBytes = 0;
        bool appleSilicon = false;
    };

    enum class ProcessorClass : uint8_t
    {
        Unknown = 0,
        Performance,
        Efficiency
    };

    // On Windows a processor is identified by group plus bit number. macOS uses
    // group zero and treats the number as a scheduler placement hint.
    struct ProcessorLocation
    {
        uint16_t group = 0;
        uint8_t number = 0;
        uint32_t numaNode = 0;
        ProcessorClass coreClass = ProcessorClass::Unknown;
    };

    struct NumaNodeInfo
    {
        uint32_t id = 0;
        uint64_t availableMemoryBytes = 0;
        std::vector<ProcessorLocation> processors;
    };

    struct NumaTopology
    {
        std::vector<NumaNodeInfo> nodes;
        uint32_t processorGroupCount = 1;
        uint32_t logicalProcessorCount = 1;
        bool numaAvailable = false;
    };

    // HAL 负责操作系统资源，并与独立 CPU 架构层联动。调用方通常应通过
    // Tier0::Initialize 间接管理其生命周期。
    // HAL owns operating-system resources and coordinates with the separate CPU
    // architecture layer. Callers normally manage it indirectly via Tier0::Initialize.
    BLUE_TIER0_API bool Initialize();
    BLUE_TIER0_API void Shutdown();
    BLUE_TIER0_API bool IsInitialized();

    // 单调时间用于测量间隔；Unix 时间仅用于时间戳，可能被系统时钟校正。
    // Monotonic time measures intervals; Unix time is for timestamps and may jump
    // when the system clock is adjusted.
    BLUE_TIER0_API uint64_t MonotonicTimeNanoseconds();
    BLUE_TIER0_API uint64_t UnixTimeMilliseconds();
    BLUE_TIER0_API uint32_t ProcessId();
    BLUE_TIER0_API uint32_t ThreadId();
    BLUE_TIER0_API void SleepMilliseconds(uint32_t milliseconds);

    // 调试输出不得被视为持久日志；无调试器时 DebugBreak 的平台行为由实现定义。
    // Debug output is not persistent logging. DebugBreak behavior without an attached
    // debugger is platform-defined.
    BLUE_TIER0_API bool IsDebuggerAttached();
    BLUE_TIER0_API void DebugBreak();
    BLUE_TIER0_API void DebugOutput(const char* text);

    // 路径均为 UTF-8。ExecutableDirectory 不依赖当前工作目录。
    // Paths are UTF-8. ExecutableDirectory is independent of the working directory.
    BLUE_TIER0_API std::string ExecutablePath();
    BLUE_TIER0_API std::string ExecutableDirectory();
    BLUE_TIER0_API std::string CurrentWorkingDirectory();
    BLUE_TIER0_API bool CreateDirectories(const char* path);
    BLUE_TIER0_API SystemInfo QuerySystemInfo();

    // Cached by Engine at startup. APIs newer than the original Win7 surface
    // are resolved dynamically so topology probing never becomes a loader-time
    // dependency. BindCurrentThreadToProcessor enables workers to enter groups
    // other than the process default on machines with more than 64 CPUs.
    BLUE_TIER0_API NumaTopology QueryNumaTopology();
    BLUE_TIER0_API bool BindCurrentThreadToProcessor(const ProcessorLocation& processor);

    // 返回架构模块拥有的只读单例，并转发常用的 CPU 原语。
    // Returns an architecture-module-owned read-only singleton and forwards common
    // CPU primitives. The returned pointer must not be freed.
    BLUE_TIER0_API const Architecture::IArchitecture* CPUArchitecture();
    BLUE_TIER0_API bool HasSIMD(Architecture::SIMDType type);
    BLUE_TIER0_API void MemoryBarrier();
    BLUE_TIER0_API void YieldProcessor();
    BLUE_TIER0_API void PrefetchRead(const void* address);

    // Engine 的浮点批量运算统一走这里。C++ 只负责探测和分派；AVX、
    // NEON、RVV 与 VSX 的数值运算及尾段全部由架构汇编完成。
    // Engine bulk float operations enter here. C++ only detects and dispatches;
    // AVX, NEON, RVV, and VSX kernels and remainder paths are architecture assembly.
    // destination 可与任一输入相同；count 是 float 元素数而非字节数。
    // destination may alias an input; count is a float-element count, not bytes.
    BLUE_TIER0_API const char* DefaultSIMDName();
    BLUE_TIER0_API uint32_t DefaultSIMDFloat32LaneCount();
    BLUE_TIER0_API void SIMDAddFloat32(float* destination, const float* left,
        const float* right, size_t count);
    BLUE_TIER0_API void SIMDMultiplyFloat32(float* destination, const float* left,
        const float* right, size_t count);
    BLUE_TIER0_API void SIMDFusedMultiplyAddFloat32(float* destination, const float* left,
        const float* right, const float* addend, size_t count);
}
