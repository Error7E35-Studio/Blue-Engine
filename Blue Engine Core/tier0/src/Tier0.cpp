// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#include "Tier0.h"
#include "../BlueCrashInternal.h"

#include <mutex>

namespace
{
    // 生命周期锁同时保护引用计数以及 HAL/Log 的启动、回滚和关闭顺序。
    // The lifecycle mutex protects both the reference count and the ordered startup,
    // rollback, and shutdown of HAL and Log.
    std::mutex g_lifecycleMutex;
    uint32_t g_referenceCount = 0;
}

bool Blue::Tier0::Initialize(const Config& config)
{
    std::lock_guard<std::mutex> lock(g_lifecycleMutex);
    // 已初始化时仅取得一个新引用，首位调用者的配置保持生效。
    // Once initialized, only acquire another reference; the first caller's config remains active.
    if (g_referenceCount++ > 0) return true;

    BlueTier0Crash::Install();

    // HAL 必须先于日志启动：日志可能需要进程、线程及调试器服务。
    // HAL must precede logging because the logger may need process, thread, and debugger services.
    if (!HAL::Initialize())
    {
        g_referenceCount = 0;
        BlueTier0Crash::Shutdown();
        return false;
    }

    if (!Log::Initialize(config.logging))
    {
        // 保证失败具有事务性，不留下半初始化的 HAL。
        // Keep failure transactional: do not leave HAL partially initialized.
        HAL::Shutdown();
        g_referenceCount = 0;
        BlueTier0Crash::Shutdown();
        return false;
    }

    BLUE_LOG_INFO("Tier0", "Blue Engine Tier0 initialized");

    if (config.logSystemInformation)
    {
        // 只采集一次快照，确保同组诊断字段彼此一致并减少系统调用。
        // Capture one snapshot so related diagnostic fields agree and OS calls are minimized.
        const HAL::SystemInfo info = HAL::QuerySystemInfo();
        BLUE_LOG_INFO("HAL", "OS=%s Architecture=%s PageSize=%u Memory=%llu MiB",
            info.operatingSystem.c_str(), info.architecture.c_str(), info.pageSize,
            static_cast<unsigned long long>(info.physicalMemoryBytes / (1024ULL * 1024ULL)));
        BLUE_LOG_INFO("CPU", "Vendor=%s Brand=%s Cores=%u Threads=%u CacheLine=%u",
            info.cpuVendor.c_str(), info.cpuBrand.c_str(), info.physicalCoreCount,
            info.logicalProcessorCount, info.cacheLineSize);
        if (info.appleSilicon)
            BLUE_LOG_INFO("CPU", "AppleSilicon=yes MSeriesGeneration=%u PerformanceCores=%u EfficiencyCores=%u",
                info.appleMSeriesGeneration, info.performanceCoreCount,
                info.efficiencyCoreCount);
        BLUE_LOG_INFO("CPU", "SIMD=%s",
            info.simdFeatures.empty() ? "None" : info.simdFeatures.c_str());
        BLUE_LOG_INFO("CPU", "Default SIMD backend=%s Float32Lanes=%u",
            info.defaultSIMDBackend.empty() ? "Unavailable" : info.defaultSIMDBackend.c_str(),
            info.simdFloat32LaneCount);
        BLUE_LOG_INFO("HAL", "Process=%u Computer=%s User=%s Executable=%s",
            HAL::ProcessId(), info.computerName.c_str(), info.userName.c_str(),
            HAL::ExecutablePath().c_str());
    }

    return true;
}

void Blue::Tier0::Shutdown()
{
    std::lock_guard<std::mutex> lock(g_lifecycleMutex);
    // 只有释放最后一个引用的调用者负责销毁共享子系统。
    // Only the caller releasing the final reference tears down shared subsystems.
    if (g_referenceCount == 0 || --g_referenceCount > 0) return;

    BLUE_LOG_INFO("Tier0", "Blue Engine Tier0 shutting down");
    // 日志依赖 HAL，因此关闭顺序与启动顺序相反。
    // Logging depends on HAL, so teardown is the reverse of startup.
    BlueTier0Crash::Shutdown();
    Log::Shutdown();
    HAL::Shutdown();
}

bool Blue::Tier0::IsInitialized()
{
    std::lock_guard<std::mutex> lock(g_lifecycleMutex);
    return g_referenceCount > 0;
}
