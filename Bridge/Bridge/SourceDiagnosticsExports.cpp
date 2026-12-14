// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

#include "BridgeExport.h"
#include "BlueTier0Binding.h"
#include "../../Blue Engine Core/tier0/BlueDiagnosticsAPI.h"

#include <cstdint>
#include <cstdio>
#include <limits>

// 只在 Bridge 中定义 Source 的兼容数据布局。
// Keep the Source-compatible layout inside Bridge.
struct MemoryInformation
{
    int32_t m_nStructVersion;

    uint32_t m_nPhysicalRamMbTotal;
    uint32_t m_nPhysicalRamMbAvailable;

    uint32_t m_nVirtualRamMbTotal;
    uint32_t m_nVirtualRamMbAvailable;
};

static_assert(sizeof(MemoryInformation) == 20);
static_assert(alignof(MemoryInformation) == 4);

namespace
{
    const BlueDiagnosticsAPI& Diagnostics()
    {
        static const BlueDiagnosticsAPI* api =
            []() -> const BlueDiagnosticsAPI*
            {
                HMODULE module = nullptr;

                // 保留模块引用，确保函数表使用期间 DLL 不会卸载。
                // Retain a module reference while the API is in use.
                if (!GetModuleHandleExW(0, L"tier0.dll", &module))
                {
                    BlueTier0Binding::Fail(
                        "Blue tier0.dll is not loaded for diagnostics.");
                }

                const auto query =
                    reinterpret_cast<BlueDiagnosticsGetAPIFn>(
                        GetProcAddress(module, "BlueDiagnostics_GetAPI"));

                if (!query)
                {
                    BlueTier0Binding::Fail(
                        "BlueDiagnostics_GetAPI is missing.");
                }

                const BlueDiagnosticsAPI* result = query(
                    1u,
                    static_cast<uint32_t>(sizeof(BlueDiagnosticsAPI)));

                if (!result ||
                    result->version != 1u ||
                    result->size != sizeof(BlueDiagnosticsAPI) ||
                    !result->QueryMemory ||
                    !result->WriteDump)
                {
                    BlueTier0Binding::Fail(
                        "Blue diagnostics API is incompatible.");
                }

                return result;
            }();

        return *api;
    }

    uint32_t ToMegabytes(uint64_t bytes)
    {
        const uint64_t megabytes = bytes / (1024ull * 1024ull);

        const uint64_t maximum =
            (std::numeric_limits<uint32_t>::max)();

        return static_cast<uint32_t>(
            megabytes > maximum ? maximum : megabytes);
    }
}

#if defined(_M_IX86) && !defined(BLUE_BRIDGE_STATIC)
#pragma comment(linker, "/EXPORT:GetMemoryInformation=_GetMemoryInformation")
#pragma comment(linker, "/EXPORT:WriteMiniDump=_WriteMiniDump")
#endif

extern "C" BLUE_BRIDGE_API bool __cdecl GetMemoryInformation(
    MemoryInformation* output)
{
    // 当前本地 SDK 使用版本 0。
    // The local SDK uses structure version zero.
    if (!output || output->m_nStructVersion != 0)
        return false;

    BlueMemorySnapshot snapshot{};

    if (!Diagnostics().QueryMemory(&snapshot))
        return false;

    MemoryInformation converted{};
    converted.m_nStructVersion = 0;

    converted.m_nPhysicalRamMbTotal =
        ToMegabytes(snapshot.physicalTotal);

    converted.m_nPhysicalRamMbAvailable =
        ToMegabytes(snapshot.physicalAvailable);

    converted.m_nVirtualRamMbTotal =
        ToMegabytes(snapshot.virtualTotal);

    converted.m_nVirtualRamMbAvailable =
        ToMegabytes(snapshot.virtualAvailable);

    *output = converted;
    return true;
}

extern "C" BLUE_BRIDGE_API void __cdecl WriteMiniDump(
    const char* suffix)
{
    uint32_t error = 0;

    if (Diagnostics().WriteDump(suffix, &error))
    {
        BlueTier0Binding::Get().WriteText(
            BlueTier0LogLevel::Info,
            "WriteMiniDump",
            "Process snapshot written to the executable's crashdumps directory.");

        return;
    }

    char message[192]{};

    sprintf_s(
        message,
        "Unable to write process snapshot; Windows error=%lu.",
        static_cast<unsigned long>(error));

    BlueTier0Binding::Get().WriteText(
        BlueTier0LogLevel::Error,
        "WriteMiniDump",
        message);
}