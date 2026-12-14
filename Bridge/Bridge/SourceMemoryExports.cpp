// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

// 仅本文件提供 Source 内存接口导出。
// Only this translation unit exports the Source memory interface.
// 将真实编译器信息转换为 Source SDK 使用的配置宏。
// Translate compiler-provided macros into Source SDK configuration.
#if !defined(_MSC_VER) || !defined(_M_X64)
#error This Source adapter requires an MSVC-compatible Windows x64 compiler.
#endif

#ifndef COMPILER_MSVC
#define COMPILER_MSVC 1
#endif

#ifndef COMPILER_MSVC64
#define COMPILER_MSVC64 1
#endif

#ifndef PLATFORM_64BITS
#define PLATFORM_64BITS 1
#endif

#include "BridgeExport.h"
#include "BlueTier0Binding.h"
#include "SourceCrtSupport.h"

#include "BlueMemoryAPI.h"
#include "BlueDiagnosticsAPI.h"

#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <crtdbg.h>
#include <malloc.h>
#include <type_traits>

// 先读取基础声明，不把平台类作为 Bridge 的导出类。
// Read platform declarations without exporting platform classes.
#include "tier0/platform.h"
#include "tier0/basetypes.h"

// 仅在读取内存接口时启用 Source 内存导出声明。
// Enable Source memory exports only while reading the memory interface.
#define TIER0_DLL_EXPORT
#include "tier0/memalloc.h"
#undef TIER0_DLL_EXPORT

#if !defined(_M_X64) || defined(_DEBUG) || defined(_MEMTEST)
#error This allocator adapter requires Release x64 without _MEMTEST.
#endif

namespace
{
    template<class API>
    const API& QueryAPI(const char* exportName)
    {
        static const API* api = [exportName]() -> const API*
            {
                HMODULE module = nullptr;

                if (!GetModuleHandleExW(0, L"tier0.dll", &module))
                {
                    BlueTier0Binding::Fail(
                        "Blue tier0.dll is not loaded.");
                }

                using QueryFn =
                    const API* (__cdecl*)(uint32_t, uint32_t);

                const auto query = reinterpret_cast<QueryFn>(
                    GetProcAddress(module, exportName));

                if (!query)
                    BlueTier0Binding::Fail(exportName);

                const API* result = query(
                    1u,
                    static_cast<uint32_t>(sizeof(API)));

                if (!result ||
                    result->version != 1u ||
                    result->size != sizeof(API))
                {
                    BlueTier0Binding::Fail(
                        "Incompatible Blue memory service.");
                }

                // 保留模块引用，保证函数表使用期间模块有效。
                // Retain the module while its function table is in use.
                return result;
            }();

        return *api;
    }

    const BlueMemoryAPI& Memory()
    {
        const auto& api =
            QueryAPI<BlueMemoryAPI>("BlueMemory_GetAPI");

        if (!api.Allocate ||
            !api.Reallocate ||
            !api.Release ||
            !api.GetSize ||
            !api.Owns ||
            !api.GetStats ||
            !api.ValidateHeap ||
            !api.Compact)
        {
            BlueTier0Binding::Fail(
                "Incomplete Blue memory API.");
        }

        return api;
    }

    const BlueDiagnosticsAPI& Diagnostics()
    {
        const auto& api =
            QueryAPI<BlueDiagnosticsAPI>(
                "BlueDiagnostics_GetAPI");

        if (!api.QueryMemory)
        {
            BlueTier0Binding::Fail(
                "Blue QueryMemory is missing.");
        }

        return api;
    }

    void Require(bool condition, const char* message)
    {
        if (!condition)
            BlueTier0Binding::Fail(message);
    }

    BlueMemoryStats Statistics()
    {
        BlueMemoryStats stats{};

        Require(
            Memory().GetStats(&stats) != 0,
            "Unable to query Blue allocation statistics.");

        return stats;
    }

    void WriteMessage(const char* text)
    {
        BlueTier0Binding::Get().WriteText(
            BlueTier0LogLevel::Info,
            "SourceMemory",
            text);
    }

    // 固定大小、无外部指针的上下文，用于协程保存和恢复。
    // Fixed-size context without external pointers for coroutine storage.
    struct DebugFrame
    {
        char file[256];
        int line;
    };

    struct DebugContext
    {
        uint32_t depth;
        DebugFrame frames[32];
    };

    DebugContext& Context()
    {
        static thread_local DebugContext context{};
        return context;
    }

    void SetFrame(
        DebugFrame& frame,
        const char* file,
        int line)
    {
        frame = {};
        frame.line = line;

        if (file)
            strncpy_s(frame.file, file, _TRUNCATE);
    }

    void PushContext(const char* file, int line)
    {
        auto& context = Context();

        Require(
            context.depth < 32,
            "Allocation debug context stack overflow.");

        SetFrame(
            context.frames[context.depth],
            file,
            line);

        ++context.depth;
    }

    void PopContext()
    {
        auto& context = Context();

        Require(
            context.depth != 0,
            "Allocation debug context stack underflow.");

        --context.depth;
        context.frames[context.depth] = {};
    }

    // 即使分配期间发生 C++ 异常，也恢复调试上下文。
    // Restore debug context during C++ exception unwinding.
    class ScopedDebugContext
    {
    public:
        ScopedDebugContext(const char* file, int line)
        {
            PushContext(file, line);
        }

        ~ScopedDebugContext()
        {
            PopContext();
        }

        ScopedDebugContext(const ScopedDebugContext&) = delete;
        ScopedDebugContext& operator=(
            const ScopedDebugContext&) = delete;
    };

    std::atomic<MemAllocFailHandler_t> g_failureHandler{ nullptr };
    std::atomic<int64_t> g_externalLogicalBytes{ 0 };
    std::atomic<int64_t> g_externalActualBytes{ 0 };

    bool InvokeFailureHandler(size_t bytes)
    {
        static thread_local bool insideHandler = false;

        const auto handler =
            g_failureHandler.load(std::memory_order_acquire);

        if (!handler || insideHandler)
            return false;

        // 防止失败回调中的分配再次递归调用失败回调。
        // Prevent recursive allocation-failure callbacks.
        struct Guard
        {
            bool& active;

            explicit Guard(bool& value)
                : active(value)
            {
                active = true;
            }

            ~Guard()
            {
                active = false;
            }
        } guard(insideHandler);

        try
        {
            return handler(bytes) != 0;
        }
        catch (...)
        {
            BlueTier0Binding::Fail(
                "The allocation failure handler threw an exception.");
        }
    }

    class SourceMemoryAllocator final : public IMemAlloc
    {
    public:
        // 不增加虚析构函数，保持 SDK 虚函数表。
        // Do not add a virtual destructor.

        void* Alloc(size_t bytes) override
        {
            const auto& api = Memory();

            BlueSourceCRT::HeapOperation operation(
                api.ValidateHeap);

            // 分配请求计数一次，内部重试不重复计数。
            // Count requests once, excluding internal retries.
            BlueSourceCRT::BeforeAllocation();

            void* result = api.Allocate(bytes);

            if (!result && InvokeFailureHandler(bytes))
                result = api.Allocate(bytes);

            return result;
        }

        void* Realloc(void* memory, size_t bytes) override
        {
            if (!memory)
                return Alloc(bytes);

            const auto& api = Memory();

            BlueSourceCRT::HeapOperation operation(
                api.ValidateHeap);

            Require(
                api.Owns(memory) != 0,
                "Realloc received a foreign or already freed pointer.");

            if (bytes == 0)
            {
                Free(memory);
                return nullptr;
            }

            BlueSourceCRT::BeforeAllocation();

            void* result = api.Reallocate(memory, bytes);

            // 失败时底层保留原始块。
            // The underlying service preserves the old block on failure.
            if (!result && InvokeFailureHandler(bytes))
                result = api.Reallocate(memory, bytes);

            return result;
        }

        void Free(void* memory) override
        {
            if (!memory)
                return;

            const auto& api = Memory();

            BlueSourceCRT::HeapOperation operation(
                api.ValidateHeap);

            Require(
                api.Release(memory) != 0,
                "Free received a foreign pointer, a double free, or a heap error.");
        }

        void* Expand_NoLongerSupported(
            void*, size_t) override
        {
            // SDK 已废弃此操作；失败且不改变原分配。
            // This obsolete operation fails without changing the allocation.
            return nullptr;
        }

        void* Alloc(
            size_t bytes,
            const char* file,
            int line) override
        {
            ScopedDebugContext context(file, line);
            return Alloc(bytes);
        }

        void* Realloc(
            void* memory,
            size_t bytes,
            const char* file,
            int line) override
        {
            ScopedDebugContext context(file, line);
            return Realloc(memory, bytes);
        }

        void Free(
            void* memory,
            const char* file,
            int line) override
        {
            ScopedDebugContext context(file, line);
            Free(memory);
        }

        void* Expand_NoLongerSupported(
            void*, size_t, const char*, int) override
        {
            return nullptr;
        }

        size_t GetSize(void* memory) override
        {
            if (!memory)
                return 0;

            uint64_t bytes = 0;

            Require(
                Memory().GetSize(memory, &bytes) != 0,
                "GetSize received a foreign or already freed pointer.");

            return static_cast<size_t>(bytes);
        }

        void PushAllocDbgInfo(
            const char* file,
            int line) override
        {
            PushContext(file, line);
        }

        void PopAllocDbgInfo() override
        {
            PopContext();
        }

        long CrtSetBreakAlloc(long number) override
        {
            return BlueSourceCRT::SetBreakAllocation(number);
        }

        int CrtSetReportMode(int type, int mode) override
        {
            return BlueSourceCRT::SetReportMode(type, mode);
        }

        int CrtIsValidHeapPointer(
            const void* memory) override
        {
            return Memory().Owns(memory) != 0 ? 1 : 0;
        }

        int CrtIsValidPointer(
            const void* memory,
            unsigned int bytes,
            int writable) override
        {
            if (!memory)
                return 0;

            const uintptr_t start =
                reinterpret_cast<uintptr_t>(memory);

            const uintptr_t end = start + bytes;

            if (end < start)
                return 0;

            uintptr_t cursor = start;

            do
            {
                MEMORY_BASIC_INFORMATION info{};

                if (!VirtualQuery(
                    reinterpret_cast<const void*>(cursor),
                    &info,
                    sizeof(info)))
                {
                    return 0;
                }

                if (info.State != MEM_COMMIT ||
                    (info.Protect &
                        (PAGE_GUARD | PAGE_NOACCESS)) != 0)
                {
                    return 0;
                }

                const DWORD protection =
                    info.Protect & 0xff;

                const bool readable =
                    protection == PAGE_READONLY ||
                    protection == PAGE_READWRITE ||
                    protection == PAGE_WRITECOPY ||
                    protection == PAGE_EXECUTE_READ ||
                    protection == PAGE_EXECUTE_READWRITE ||
                    protection == PAGE_EXECUTE_WRITECOPY;

                const bool canWrite =
                    protection == PAGE_READWRITE ||
                    protection == PAGE_WRITECOPY ||
                    protection == PAGE_EXECUTE_READWRITE ||
                    protection == PAGE_EXECUTE_WRITECOPY;

                if (!readable || (writable && !canWrite))
                    return 0;

                const uintptr_t next =
                    reinterpret_cast<uintptr_t>(
                        info.BaseAddress) +
                    info.RegionSize;

                if (next <= cursor)
                    return 0;

                cursor = next;
            } while (cursor < end);

            // 瞬时检查不保证其他线程之后不会释放该范围。
            // A snapshot check does not guarantee future lifetime.
            return 1;
        }

        int CrtCheckMemory() override
        {
            return Memory().ValidateHeap() != 0 ? 1 : 0;
        }

        int CrtSetDbgFlag(int flags) override
        {
            return BlueSourceCRT::SetDebugFlags(flags);
        }

        void CrtMemCheckpoint(
            _CrtMemState* output) override
        {
            Require(
                output != nullptr,
                "Null memory checkpoint output.");

            const auto stats = Statistics();

            *output = {};

            output->lCounts[_NORMAL_BLOCK] =
                static_cast<size_t>(stats.liveBlocks);

            output->lSizes[_NORMAL_BLOCK] =
                static_cast<size_t>(stats.liveBytes);

            output->lHighWaterCount =
                static_cast<size_t>(stats.peakBytes);

            // 当前底层 API 未提供累计分配字节数。
            // Cumulative allocated bytes are not available in the API.
            output->lTotalCount = 0;
        }

        void DumpStats() override
        {
            char text[512]{};

            FormatStats(text, sizeof(text));
            WriteMessage(text);
        }

        void DumpStatsFileBase(const char* base) override
        {
            Require(
                base && *base,
                "Empty allocation statistics filename.");

            char filename[1024]{};

            const int count = snprintf(
                filename,
                sizeof(filename),
                "%s.txt",
                base);

            Require(
                count >= 0 &&
                static_cast<size_t>(count) < sizeof(filename),
                "Allocation statistics filename is too long.");

            FILE* file = nullptr;

            if (fopen_s(&file, filename, "wb") != 0 || !file)
            {
                BlueTier0Binding::Get().WriteText(
                    BlueTier0LogLevel::Error,
                    "SourceMemory",
                    "Unable to open allocation statistics file.");

                return;
            }

            char text[512]{};
            FormatStats(text, sizeof(text));

            const size_t length = std::strlen(text);

            const bool written =
                fwrite(text, 1, length, file) == length;

            const bool closed = fclose(file) == 0;

            if (!written || !closed)
            {
                BlueTier0Binding::Get().WriteText(
                    BlueTier0LogLevel::Error,
                    "SourceMemory",
                    "Unable to finish writing allocation statistics.");
            }
        }

        void* CrtSetReportFile(
            int type,
            void* file) override
        {
            return BlueSourceCRT::SetReportFile(type, file);
        }

        void* CrtSetReportHook(void* hook) override
        {
            return BlueSourceCRT::SetReportHook(hook);
        }

        int CrtDbgReport(
            int type,
            const char* file,
            int line,
            const char* module,
            const char* message) override
        {
            return BlueSourceCRT::Report(
                type,
                file,
                line,
                module,
                message);
        }

        int heapchk() override
        {
            return Memory().ValidateHeap()
                ? _HEAPOK
                : _HEAPBADNODE;
        }

        bool IsDebugHeap() override
        {
            // 尚未实现调试块头、越界哨兵和延迟释放。
            // Debug block headers, guards and delayed free are not implemented.
            return false;
        }

        void GetActualDbgInfo(
            const char*& file,
            int& line) override
        {
            const auto& context = Context();

            if (context.depth != 0)
            {
                const auto& frame =
                    context.frames[context.depth - 1];

                file = frame.file;
                line = frame.line;
            }

            // 没有覆盖上下文时保留调用者传入的信息。
            // Preserve caller information when no override is active.
        }

        void RegisterAllocation(
            const char*,
            int,
            int logical,
            int actual,
            unsigned) override
        {
            Require(
                logical >= 0 && actual >= 0,
                "Negative externally registered allocation size.");

            g_externalLogicalBytes.fetch_add(
                logical,
                std::memory_order_relaxed);

            g_externalActualBytes.fetch_add(
                actual,
                std::memory_order_relaxed);
        }

        void RegisterDeallocation(
            const char*,
            int,
            int logical,
            int actual,
            unsigned) override
        {
            Require(
                logical >= 0 && actual >= 0,
                "Negative externally registered deallocation size.");

            g_externalLogicalBytes.fetch_sub(
                logical,
                std::memory_order_relaxed);

            g_externalActualBytes.fetch_sub(
                actual,
                std::memory_order_relaxed);
        }

        int GetVersion() override
        {
            return MEMALLOC_VERSION;
        }

        void CompactHeap() override
        {
            (void)Memory().Compact();
        }

        MemAllocFailHandler_t SetAllocFailHandler(
            MemAllocFailHandler_t handler) override
        {
            return g_failureHandler.exchange(
                handler,
                std::memory_order_acq_rel);
        }

        void DumpBlockStats(void* memory) override
        {
            uint64_t bytes = 0;

            const bool owned =
                Memory().GetSize(memory, &bytes) != 0;

            char text[256]{};

            snprintf(
                text,
                sizeof(text),
                "Block=%p owned=%u requestedBytes=%llu",
                memory,
                owned ? 1u : 0u,
                static_cast<unsigned long long>(bytes));

            WriteMessage(text);
        }

        size_t MemoryAllocFailed() override
        {
            return static_cast<size_t>(
                Statistics().lastFailedBytes);
        }

        uint32 GetDebugInfoSize() override
        {
            return static_cast<uint32>(
                sizeof(DebugContext));
        }

        void SaveDebugInfo(void* output) override
        {
            Require(
                output != nullptr,
                "Null debug-context output.");

            std::memcpy(
                output,
                &Context(),
                sizeof(DebugContext));
        }

        void RestoreDebugInfo(const void* input) override
        {
            Require(
                input != nullptr,
                "Null debug-context input.");

            DebugContext restored{};

            std::memcpy(
                &restored,
                input,
                sizeof(restored));

            Require(
                restored.depth <= 32,
                "Invalid restored debug-context depth.");

            for (uint32_t i = 0; i < restored.depth; ++i)
                restored.frames[i].file[255] = '\0';

            Context() = restored;
        }

        void InitDebugInfo(
            void* output,
            const char* file,
            int line) override
        {
            Require(
                output != nullptr,
                "Null debug-context output.");

            DebugContext context{};
            context.depth = 1;

            SetFrame(
                context.frames[0],
                file,
                line);

            std::memcpy(
                output,
                &context,
                sizeof(context));
        }

        void GlobalMemoryStatus(
            size_t* used,
            size_t* available) override
        {
            BlueMemorySnapshot snapshot{};

            Require(
                Diagnostics().QueryMemory(&snapshot) != 0,
                "Unable to query physical memory.");

            if (used)
            {
                *used = static_cast<size_t>(
                    snapshot.physicalTotal -
                    snapshot.physicalAvailable);
            }

            if (available)
            {
                *available = static_cast<size_t>(
                    snapshot.physicalAvailable);
            }
        }

    private:
        void FormatStats(char* output, size_t capacity)
        {
            const auto stats = Statistics();

            snprintf(
                output,
                capacity,
                "Blue memory: blocks=%llu bytes=%llu peak=%llu "
                "failures=%llu lastFailed=%llu "
                "externalLogical=%lld externalActual=%lld\n",
                static_cast<unsigned long long>(
                    stats.liveBlocks),
                static_cast<unsigned long long>(
                    stats.liveBytes),
                static_cast<unsigned long long>(
                    stats.peakBytes),
                static_cast<unsigned long long>(
                    stats.allocationFailures),
                static_cast<unsigned long long>(
                    stats.lastFailedBytes),
                static_cast<long long>(
                    g_externalLogicalBytes.load(
                        std::memory_order_relaxed)),
                static_cast<long long>(
                    g_externalActualBytes.load(
                        std::memory_order_relaxed)));
        }
    };

    // SDK 新增未覆盖的纯虚函数时，直接在编译阶段发现。
    // Detect unimplemented SDK virtual methods at compile time.
    static_assert(
        !std::is_abstract_v<SourceMemoryAllocator>,
        "The Source allocator virtual interface is incomplete.");

    SourceMemoryAllocator g_allocator;
}

// 与 SDK 的 MEM_INTERFACE 保持 C 链接。
// Match the SDK's C-linkage data export.
extern "C"
{
    BLUE_BRIDGE_API IMemAlloc* g_pMemAlloc = &g_allocator;
}