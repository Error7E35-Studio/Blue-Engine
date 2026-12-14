// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#include "OS.h"
#include "IArchitectureFactory.h"

// Windows HAL 实现：把计时、进程信息、文件系统和 CPU 架构服务统一为平台无关接口。
// Windows HAL implementation: adapts timing, process information, filesystem, and CPU architecture services to a platform-neutral API.

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#ifdef YieldProcessor
#undef YieldProcessor
#endif
#ifdef MemoryBarrier
#undef MemoryBarrier
#endif

#include <atomic>
#include <algorithm>
#include <filesystem>
#include <sstream>

namespace
{
    // g_frequency 在 Initialize 发布 initialized=true 前写入；acquire 读取保证其他线程看到完整值。
    // g_frequency is written before Initialize publishes initialized=true; acquire reads make the complete value visible to other threads.
    std::atomic<bool> g_initialized{ false };
    LARGE_INTEGER g_frequency{};

    std::string WideToUtf8(const wchar_t* text)
    {
        // Win32 路径原生为 UTF-16；统一转为 UTF-8，避免中文路径经过系统 ANSI 代码页而损坏。
        // Win32 paths are native UTF-16; normalize them to UTF-8 so Chinese paths never pass through a lossy ANSI code page.
        if (!text || !text[0])
            return {};

        // 第一次调用包含结尾 NUL 的容量，第二次执行转换，随后从 std::string 移除 NUL。
        // The first call measures capacity including the trailing NUL; the second converts and the NUL is then removed from std::string.
        const int required = WideCharToMultiByte(
            CP_UTF8, 0, text, -1, nullptr, 0, nullptr, nullptr);
        if (required <= 1)
            return {};

        std::string result(static_cast<size_t>(required), '\0');
        WideCharToMultiByte(
            CP_UTF8, 0, text, -1, result.data(), required, nullptr, nullptr);
        result.pop_back();
        return result;
    }

    std::string DetectWindowsVersion()
    {
        // 动态解析 RtlGetVersion，避免旧 Version Helper API 受应用 manifest 兼容性伪装影响。
        // Resolve RtlGetVersion dynamically to avoid manifest-based compatibility lies from legacy Version Helper APIs.
        using RtlGetVersionFn = LONG(WINAPI*)(OSVERSIONINFOW*);
        HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
        auto rtlGetVersion = ntdll
            ? reinterpret_cast<RtlGetVersionFn>(GetProcAddress(ntdll, "RtlGetVersion"))
            : nullptr;

        OSVERSIONINFOW version{};
        version.dwOSVersionInfoSize = sizeof(version);
        if (!rtlGetVersion || rtlGetVersion(&version) != 0)
            return "Windows";

        std::ostringstream stream;
        stream << "Windows " << version.dwMajorVersion << '.'
            << version.dwMinorVersion << " build " << version.dwBuildNumber;
        return stream.str();
    }
}

bool Blue::HAL::Initialize()
{
    // 先确认高精度计时器可用，再初始化 CPU 层；任一步失败都不发布半初始化状态。
    // Validate the high-resolution timer before the CPU layer; no partially initialized state is published on failure.
    LARGE_INTEGER frequency{};
    if (!QueryPerformanceFrequency(&frequency) || frequency.QuadPart <= 0)
        return false;

    if (!Architecture::Initialize())
        return false;

    g_frequency = frequency;
    g_initialized.store(true, std::memory_order_release);
    return true;
}

void Blue::HAL::Shutdown()
{
    // 先撤销 HAL 可见状态，再关闭架构层，防止新调用在关闭过程中使用后端。
    // Revoke visible HAL state before shutting down the architecture layer so new calls do not enter a closing backend.
    g_initialized.store(false, std::memory_order_release);
    g_frequency = {};
    Architecture::Shutdown();
}

bool Blue::HAL::IsInitialized()
{
    return g_initialized.load(std::memory_order_acquire);
}

uint64_t Blue::HAL::MonotonicTimeNanoseconds()
{
    // QPC 是单调时钟，适合持续时间与日志相对时间；它不代表 UTC 墙上时间。
    // QPC is monotonic and suitable for durations/log-relative time; it does not represent UTC wall time.
    if (!IsInitialized() && !Initialize())
        return 0;

    LARGE_INTEGER counter{};
    QueryPerformanceCounter(&counter);
    const long double seconds = static_cast<long double>(counter.QuadPart) /
        static_cast<long double>(g_frequency.QuadPart);
    return static_cast<uint64_t>(seconds * 1000000000.0L);
}

uint64_t Blue::HAL::UnixTimeMilliseconds()
{
    // FILETIME 单位为自 1601-01-01 起的 100 ns；减去 epoch 差后换算为 Unix 毫秒。
    // FILETIME counts 100-ns intervals since 1601-01-01; subtract the epoch delta and convert to Unix milliseconds.
    using GetSystemTimePreciseAsFileTimeFn = VOID(WINAPI*)(LPFILETIME);
    static const auto preciseTime = reinterpret_cast<GetSystemTimePreciseAsFileTimeFn>(
        GetProcAddress(GetModuleHandleW(L"kernel32.dll"),
            "GetSystemTimePreciseAsFileTime"));
    FILETIME fileTime{};
    if (preciseTime) preciseTime(&fileTime);
    else GetSystemTimeAsFileTime(&fileTime);
    ULARGE_INTEGER value{};
    value.LowPart = fileTime.dwLowDateTime;
    value.HighPart = fileTime.dwHighDateTime;
    constexpr uint64_t kWindowsToUnixEpoch100ns = 116444736000000000ULL;
    return (value.QuadPart - kWindowsToUnixEpoch100ns) / 10000ULL;
}

uint32_t Blue::HAL::ProcessId() { return static_cast<uint32_t>(GetCurrentProcessId()); }
uint32_t Blue::HAL::ThreadId() { return static_cast<uint32_t>(GetCurrentThreadId()); }
void Blue::HAL::SleepMilliseconds(uint32_t milliseconds) { Sleep(milliseconds); }
bool Blue::HAL::IsDebuggerAttached() { return IsDebuggerPresent() != FALSE; }

void Blue::HAL::DebugBreak()
{
    // HAL 层再次检查调试器，令直接调用此 API 也不会无条件制造 breakpoint 异常。
    // The HAL checks again so direct callers also avoid an unconditional breakpoint exception.
    if (IsDebuggerAttached())
        __debugbreak();
}

void Blue::HAL::DebugOutput(const char* text)
{
    if (text)
        OutputDebugStringA(text);
}

std::string Blue::HAL::ExecutablePath()
{
    // Windows 扩展路径上限使用 32768 个 wchar_t；宽字符 API 保留所有 Unicode 文件名。
    // Use the 32768-wchar extended Windows path limit; the wide API preserves every Unicode filename.
    std::wstring buffer(32768, L'\0');
    const DWORD length = GetModuleFileNameW(
        nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));
    if (length == 0 || length >= buffer.size())
        return {};
    buffer.resize(length);
    return WideToUtf8(buffer.c_str());
}

std::string Blue::HAL::ExecutableDirectory()
{
    const std::string executable = ExecutablePath();
    return executable.empty()
        ? std::string{}
        : std::filesystem::u8path(executable).parent_path().u8string();
}

std::string Blue::HAL::CurrentWorkingDirectory()
{
    return std::filesystem::current_path().u8string();
}

bool Blue::HAL::CreateDirectories(const char* path)
{
    // 输入契约为 UTF-8；u8path 转为 Windows 原生路径，并以 error_code 方式无异常返回。
    // The input contract is UTF-8; u8path converts to a native Windows path and error_code keeps the API non-throwing.
    if (!path || !path[0])
        return false;
    std::error_code error;
    const auto directory = std::filesystem::u8path(path);
    return std::filesystem::exists(directory, error) ||
        std::filesystem::create_directories(directory, error);
}

Blue::HAL::SystemInfo Blue::HAL::QuerySystemInfo()
{
    // 架构信息由独立 CPU 层提供，HAL 只负责聚合操作系统与硬件数据。
    // Architecture data comes from the independent CPU layer; HAL only aggregates OS and hardware information.
    SystemInfo result{};
    result.operatingSystem = DetectWindowsVersion();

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

        // SIMDType 是稠密枚举；按 Count 遍历可让新增能力自动出现在诊断字符串中。
        // SIMDType is a dense enum; iterating to Count lets newly added capabilities appear in diagnostics automatically.
        for (uint8_t index = 0;
            index < static_cast<uint8_t>(Architecture::SIMDType::Count); ++index)
        {
            const auto feature = static_cast<Architecture::SIMDType>(index);
            if (!cpu->HasSIMD(feature))
                continue;
            if (!result.simdFeatures.empty())
                result.simdFeatures += ',';
            result.simdFeatures += Architecture::SIMDTypeName(feature);
        }
    }

    const Architecture::ISIMD* simd = Architecture::GetDefaultSIMD();
    if (simd)
    {
        result.defaultSIMDBackend = simd->GetName();
        result.simdFloat32LaneCount = simd->GetFloat32LaneCount();
    }

    // NativeSystemInfo 反映实际主机架构；在 WOW64 下比 GetSystemInfo 更可靠。
    // NativeSystemInfo reflects the real host architecture and is more reliable than GetSystemInfo under WOW64.
    SYSTEM_INFO nativeInfo{};
    GetNativeSystemInfo(&nativeInfo);
    if (result.logicalProcessorCount == 0)
        result.logicalProcessorCount = nativeInfo.dwNumberOfProcessors;
    if (result.physicalCoreCount == 0)
        result.physicalCoreCount = result.logicalProcessorCount;
    if (result.cacheLineSize == 0)
        result.cacheLineSize = 64;
    result.pageSize = nativeInfo.dwPageSize;

    MEMORYSTATUSEX memory{};
    memory.dwLength = sizeof(memory);
    if (GlobalMemoryStatusEx(&memory))
        result.physicalMemoryBytes = memory.ullTotalPhys;

    char computer[MAX_COMPUTERNAME_LENGTH + 1]{};
    DWORD computerLength = static_cast<DWORD>(sizeof(computer));
    if (GetComputerNameA(computer, &computerLength))
        result.computerName.assign(computer, computerLength);

    char user[256]{};
    DWORD userLength = static_cast<DWORD>(sizeof(user));
    if (GetUserNameA(user, &userLength) && userLength > 0)
        result.userName.assign(user, userLength - 1);

    return result;
}

Blue::HAL::NumaTopology Blue::HAL::QueryNumaTopology()
{
    NumaTopology result{};
    result.nodes.clear();
    result.processorGroupCount = 1;
    result.logicalProcessorCount = 0;

    HMODULE kernel = GetModuleHandleW(L"kernel32.dll");
    using GetNumaHighestNodeNumberFn = BOOL(WINAPI*)(PULONG);
    using GetNumaNodeProcessorMaskExFn = BOOL(WINAPI*)(USHORT, PGROUP_AFFINITY);
    using GetNumaAvailableMemoryNodeExFn = BOOL(WINAPI*)(USHORT, PULONGLONG);
    using GetActiveProcessorGroupCountFn = WORD(WINAPI*)();
    using GetActiveProcessorCountFn = DWORD(WINAPI*)(WORD);

    const auto getHighestNode = kernel ? reinterpret_cast<GetNumaHighestNodeNumberFn>(
        GetProcAddress(kernel, "GetNumaHighestNodeNumber")) : nullptr;
    const auto getNodeMask = kernel ? reinterpret_cast<GetNumaNodeProcessorMaskExFn>(
        GetProcAddress(kernel, "GetNumaNodeProcessorMaskEx")) : nullptr;
    const auto getNodeMemory = kernel ? reinterpret_cast<GetNumaAvailableMemoryNodeExFn>(
        GetProcAddress(kernel, "GetNumaAvailableMemoryNodeEx")) : nullptr;
    const auto getGroupCount = kernel ? reinterpret_cast<GetActiveProcessorGroupCountFn>(
        GetProcAddress(kernel, "GetActiveProcessorGroupCount")) : nullptr;
    const auto getProcessorCount = kernel ? reinterpret_cast<GetActiveProcessorCountFn>(
        GetProcAddress(kernel, "GetActiveProcessorCount")) : nullptr;

    if (getGroupCount)
        result.processorGroupCount = std::max<uint32_t>(1, getGroupCount());

    ULONG highestNode = 0;
    if (getHighestNode && getNodeMask && getHighestNode(&highestNode))
    {
        for (ULONG nodeId = 0; nodeId <= highestNode; ++nodeId)
        {
            GROUP_AFFINITY affinity{};
            if (!getNodeMask(static_cast<USHORT>(nodeId), &affinity) || affinity.Mask == 0)
                continue;

            NumaNodeInfo node{};
            node.id = nodeId;
            ULONGLONG memory = 0;
            if (getNodeMemory && getNodeMemory(static_cast<USHORT>(nodeId), &memory))
                node.availableMemoryBytes = memory;

            constexpr uint32_t affinityBits = static_cast<uint32_t>(sizeof(KAFFINITY) * 8);
            for (uint32_t bit = 0; bit < affinityBits; ++bit)
            {
                if ((affinity.Mask & (static_cast<KAFFINITY>(1) << bit)) == 0) continue;
                node.processors.push_back({ affinity.Group, static_cast<uint8_t>(bit), nodeId });
            }
            result.logicalProcessorCount += static_cast<uint32_t>(node.processors.size());
            result.nodes.push_back(std::move(node));
        }
    }

    // Conservative fallback for old systems or firmware without NUMA tables.
    if (result.nodes.empty())
    {
        NumaNodeInfo node{};
        node.id = 0;
        if (getProcessorCount && getGroupCount)
        {
            const WORD groups = getGroupCount();
            result.processorGroupCount = std::max<uint32_t>(1, groups);
            for (WORD group = 0; group < groups; ++group)
            {
                const DWORD count = getProcessorCount(group);
                for (DWORD number = 0; number < count; ++number)
                    node.processors.push_back({ group, static_cast<uint8_t>(number), 0 });
            }
        }
        else
        {
            SYSTEM_INFO info{};
            GetNativeSystemInfo(&info);
            const DWORD count = std::max<DWORD>(1, info.dwNumberOfProcessors);
            for (DWORD number = 0; number < count; ++number)
                node.processors.push_back({ 0, static_cast<uint8_t>(number), 0 });
        }
        result.logicalProcessorCount = static_cast<uint32_t>(node.processors.size());
        result.nodes.push_back(std::move(node));
    }

    result.logicalProcessorCount = std::max<uint32_t>(1, result.logicalProcessorCount);
    result.numaAvailable = result.nodes.size() > 1;
    return result;
}

bool Blue::HAL::BindCurrentThreadToProcessor(const ProcessorLocation& processor)
{
    constexpr uint32_t affinityBits = static_cast<uint32_t>(sizeof(KAFFINITY) * 8);
    if (processor.number >= affinityBits) return false;

    HMODULE kernel = GetModuleHandleW(L"kernel32.dll");
    using SetThreadGroupAffinityFn = BOOL(WINAPI*)(HANDLE, const GROUP_AFFINITY*,
        PGROUP_AFFINITY);
    const auto setGroupAffinity = kernel ? reinterpret_cast<SetThreadGroupAffinityFn>(
        GetProcAddress(kernel, "SetThreadGroupAffinity")) : nullptr;
    const KAFFINITY mask = static_cast<KAFFINITY>(1) << processor.number;
    if (setGroupAffinity)
    {
        GROUP_AFFINITY affinity{};
        affinity.Group = processor.group;
        affinity.Mask = mask;
        return setGroupAffinity(GetCurrentThread(), &affinity, nullptr) != FALSE;
    }

    // Processor groups do not exist before Win7; the legacy affinity API is a
    // valid fallback only for group zero.
    return processor.group == 0 &&
        SetThreadAffinityMask(GetCurrentThread(), static_cast<DWORD_PTR>(mask)) != 0;
}

const Blue::Architecture::IArchitecture* Blue::HAL::CPUArchitecture()
{
    // HAL 不缓存指针，架构层负责延迟初始化和静态后端生命周期。
    // HAL does not cache the pointer; the architecture layer owns lazy initialization and static backend lifetime.
    return Architecture::Get();
}

bool Blue::HAL::HasSIMD(Architecture::SIMDType type)
{
    const Architecture::IArchitecture* cpu = CPUArchitecture();
    return cpu && cpu->HasSIMD(type);
}

void Blue::HAL::MemoryBarrier()
{
    const Architecture::IArchitecture* cpu = CPUArchitecture();
    if (cpu) cpu->MemoryBarrier();
}

void Blue::HAL::YieldProcessor()
{
    const Architecture::IArchitecture* cpu = CPUArchitecture();
    if (cpu) cpu->YieldProcessor();
}

void Blue::HAL::PrefetchRead(const void* address)
{
    const Architecture::IArchitecture* cpu = CPUArchitecture();
    if (cpu) cpu->PrefetchRead(address);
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
    // 所有数值入口通过同一分派对象，保证 CPU 探测结果和实际执行后端一致。
    // Every numeric entry uses the same dispatch object, keeping CPU detection and the executed backend consistent.
    const Architecture::ISIMD* simd = Architecture::GetDefaultSIMD();
    if (simd) simd->AddFloat32(destination, left, right, count);
}

void Blue::HAL::SIMDMultiplyFloat32(float* destination, const float* left,
    const float* right, size_t count)
{
    const Architecture::ISIMD* simd = Architecture::GetDefaultSIMD();
    if (simd) simd->MultiplyFloat32(destination, left, right, count);
}

void Blue::HAL::SIMDFusedMultiplyAddFloat32(float* destination, const float* left,
    const float* right, const float* addend, size_t count)
{
    const Architecture::ISIMD* simd = Architecture::GetDefaultSIMD();
    if (simd) simd->FusedMultiplyAddFloat32(destination, left, right, addend, count);
}
