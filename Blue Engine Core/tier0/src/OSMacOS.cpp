// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#include "OS.h"
#include "IArchitectureFactory.h"

#if defined(__APPLE__) && defined(__MACH__)

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <mach-o/dyld.h>
#include <mach/mach.h>
#include <pthread.h>
#include <pwd.h>
#include <string>
#include <sys/proc.h>
#include <sys/sysctl.h>
#include <sys/types.h>
#include <thread>
#include <unistd.h>

namespace
{
    std::atomic<bool> g_initialized{ false };

    template <typename T>
    T ReadSysctl(const char* name, T fallback = {})
    {
        T value = fallback;
        size_t size = sizeof(value);
        return sysctlbyname(name, &value, &size, nullptr, 0) == 0 &&
            size == sizeof(value) ? value : fallback;
    }

    std::string ReadSysctlString(const char* name)
    {
        size_t size = 0;
        if (sysctlbyname(name, nullptr, &size, nullptr, 0) != 0 || size <= 1)
            return {};
        std::string value(size, '\0');
        if (sysctlbyname(name, value.data(), &size, nullptr, 0) != 0)
            return {};
        while (!value.empty() && value.back() == '\0') value.pop_back();
        return value;
    }

    void AppendSIMDFeatures(Blue::HAL::SystemInfo& result,
        const Blue::Architecture::IArchitecture& cpu)
    {
        for (uint8_t index = 0;
            index < static_cast<uint8_t>(Blue::Architecture::SIMDType::Count); ++index)
        {
            const auto feature = static_cast<Blue::Architecture::SIMDType>(index);
            if (!cpu.HasSIMD(feature)) continue;
            if (!result.simdFeatures.empty()) result.simdFeatures += ',';
            result.simdFeatures += Blue::Architecture::SIMDTypeName(feature);
        }
    }

    uint64_t AvailableMemoryBytes()
    {
        vm_statistics64_data_t statistics{};
        mach_msg_type_number_t count = HOST_VM_INFO64_COUNT;
        if (host_statistics64(mach_host_self(), HOST_VM_INFO64,
            reinterpret_cast<host_info64_t>(&statistics), &count) != KERN_SUCCESS)
        {
            return 0;
        }
        const uint64_t pages = static_cast<uint64_t>(statistics.free_count) +
            static_cast<uint64_t>(statistics.inactive_count);
        return pages * static_cast<uint64_t>(getpagesize());
    }
}

bool Blue::HAL::Initialize()
{
    if (!Architecture::Initialize()) return false;
    g_initialized.store(true, std::memory_order_release);
    return true;
}

void Blue::HAL::Shutdown()
{
    g_initialized.store(false, std::memory_order_release);
    Architecture::Shutdown();
}

bool Blue::HAL::IsInitialized()
{
    return g_initialized.load(std::memory_order_acquire);
}

uint64_t Blue::HAL::MonotonicTimeNanoseconds()
{
    return static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count());
}

uint64_t Blue::HAL::UnixTimeMilliseconds()
{
    return static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::system_clock::now().time_since_epoch()).count());
}

uint32_t Blue::HAL::ProcessId() { return static_cast<uint32_t>(getpid()); }

uint32_t Blue::HAL::ThreadId()
{
    uint64_t identifier = 0;
    pthread_threadid_np(nullptr, &identifier);
    return static_cast<uint32_t>(identifier);
}

void Blue::HAL::SleepMilliseconds(uint32_t milliseconds)
{
    std::this_thread::sleep_for(std::chrono::milliseconds(milliseconds));
}

bool Blue::HAL::IsDebuggerAttached()
{
    int query[4]{ CTL_KERN, KERN_PROC, KERN_PROC_PID, getpid() };
    struct kinfo_proc process{};
    size_t size = sizeof(process);
    return sysctl(query, 4, &process, &size, nullptr, 0) == 0 &&
        (process.kp_proc.p_flag & P_TRACED) != 0;
}

void Blue::HAL::DebugBreak()
{
    if (IsDebuggerAttached()) __builtin_debugtrap();
}

void Blue::HAL::DebugOutput(const char* text)
{
    if (text) std::fputs(text, stderr);
}

std::string Blue::HAL::ExecutablePath()
{
    uint32_t size = 0;
    _NSGetExecutablePath(nullptr, &size);
    if (size == 0) return {};
    std::string buffer(size, '\0');
    if (_NSGetExecutablePath(buffer.data(), &size) != 0) return {};
    std::error_code error;
    const auto canonical = std::filesystem::weakly_canonical(buffer.c_str(), error);
    return error ? std::string(buffer.c_str()) : canonical.u8string();
}

std::string Blue::HAL::ExecutableDirectory()
{
    const std::string path = ExecutablePath();
    return path.empty() ? std::string{} :
        std::filesystem::u8path(path).parent_path().u8string();
}

std::string Blue::HAL::CurrentWorkingDirectory()
{
    return std::filesystem::current_path().u8string();
}

bool Blue::HAL::CreateDirectories(const char* path)
{
    if (!path || !path[0]) return false;
    std::error_code error;
    const auto directory = std::filesystem::u8path(path);
    return std::filesystem::exists(directory, error) ||
        std::filesystem::create_directories(directory, error);
}

Blue::HAL::SystemInfo Blue::HAL::QuerySystemInfo()
{
    SystemInfo result{};
    const std::string version = ReadSysctlString("kern.osproductversion");
    result.operatingSystem = version.empty() ? "macOS" : "macOS " + version;

    const Architecture::IArchitecture* cpu = Architecture::Get();
    if (cpu)
    {
        result.architecture = cpu->GetName();
        result.cpuVendor = cpu->GetVendor();
        result.cpuBrand = cpu->GetBrand();
        result.physicalCoreCount = cpu->GetCoreCount();
        result.logicalProcessorCount = cpu->GetThreadCount();
        result.performanceCoreCount = cpu->GetPerformanceCoreCount();
        result.efficiencyCoreCount = cpu->GetEfficiencyCoreCount();
        result.appleMSeriesGeneration = cpu->GetAppleMSeriesGeneration();
        result.cacheLineSize = cpu->GetCacheLineSize();
        result.appleSilicon = cpu->IsAppleSilicon();
        AppendSIMDFeatures(result, *cpu);
    }

    const Architecture::ISIMD* simd = Architecture::GetDefaultSIMD();
    if (simd)
    {
        result.defaultSIMDBackend = simd->GetName();
        result.simdFloat32LaneCount = simd->GetFloat32LaneCount();
    }

    result.pageSize = static_cast<uint32_t>(getpagesize());
    result.physicalMemoryBytes = ReadSysctl<uint64_t>("hw.memsize");
    char hostname[256]{};
    if (gethostname(hostname, sizeof(hostname)) == 0) result.computerName = hostname;
    if (const passwd* user = getpwuid(getuid())) result.userName = user->pw_name;
    return result;
}

Blue::HAL::NumaTopology Blue::HAL::QueryNumaTopology()
{
    // Apple Silicon is a unified-memory system. We expose one NUMA node while
    // retaining P/E classification for future scheduler policy work.
    NumaTopology result{};
    NumaNodeInfo node{};
    node.id = 0;
    node.availableMemoryBytes = AvailableMemoryBytes();

    const Architecture::IArchitecture* cpu = Architecture::Get();
    const uint32_t logical = cpu ? std::max<uint32_t>(1, cpu->GetThreadCount()) : 1;
    const uint32_t performance = cpu ? cpu->GetPerformanceCoreCount() : 0;
    const uint32_t efficiency = cpu ? cpu->GetEfficiencyCoreCount() : 0;
    for (uint32_t index = 0; index < logical; ++index)
    {
        ProcessorClass coreClass = ProcessorClass::Unknown;
        if (index < performance) coreClass = ProcessorClass::Performance;
        else if (index < performance + efficiency) coreClass = ProcessorClass::Efficiency;
        node.processors.push_back({ 0, static_cast<uint8_t>(index), 0, coreClass });
    }
    result.nodes.push_back(std::move(node));
    result.processorGroupCount = 1;
    result.logicalProcessorCount = logical;
    result.numaAvailable = false;
    return result;
}

bool Blue::HAL::BindCurrentThreadToProcessor(const ProcessorLocation&)
{
    // macOS intentionally has no public exact-core pinning API. Mach affinity
    // tags are cache-sharing hints, not processor bindings, so do not misreport
    // them as a successful bind.
    return false;
}

const Blue::Architecture::IArchitecture* Blue::HAL::CPUArchitecture()
{
    return Architecture::Get();
}

bool Blue::HAL::HasSIMD(Architecture::SIMDType type)
{
    const Architecture::IArchitecture* cpu = CPUArchitecture();
    return cpu && cpu->HasSIMD(type);
}

void Blue::HAL::MemoryBarrier()
{
    if (const auto* cpu = CPUArchitecture()) cpu->MemoryBarrier();
}

void Blue::HAL::YieldProcessor()
{
    if (const auto* cpu = CPUArchitecture()) cpu->YieldProcessor();
}

void Blue::HAL::PrefetchRead(const void* address)
{
    if (const auto* cpu = CPUArchitecture()) cpu->PrefetchRead(address);
}

const char* Blue::HAL::DefaultSIMDName()
{
    const Architecture::ISIMD* simd = Architecture::GetDefaultSIMD();
    return simd ? simd->GetName() : "Unavailable";
}

uint32_t Blue::HAL::DefaultSIMDFloat32LaneCount()
{
    const Architecture::ISIMD* simd = Architecture::GetDefaultSIMD();
    return simd ? simd->GetFloat32LaneCount() : 0;
}

void Blue::HAL::SIMDAddFloat32(float* destination, const float* left,
    const float* right, size_t count)
{
    if (const auto* simd = Architecture::GetDefaultSIMD())
        simd->AddFloat32(destination, left, right, count);
}

void Blue::HAL::SIMDMultiplyFloat32(float* destination, const float* left,
    const float* right, size_t count)
{
    if (const auto* simd = Architecture::GetDefaultSIMD())
        simd->MultiplyFloat32(destination, left, right, count);
}

void Blue::HAL::SIMDFusedMultiplyAddFloat32(float* destination, const float* left,
    const float* right, const float* addend, size_t count)
{
    if (const auto* simd = Architecture::GetDefaultSIMD())
        simd->FusedMultiplyAddFloat32(destination, left, right, addend, count);
}

#endif
