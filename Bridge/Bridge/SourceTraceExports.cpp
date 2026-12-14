// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

#include "BridgeExport.h"
#include "BlueTier0Binding.h"
#include "../../Blue Engine Core/tier0/BlueTraceAPI.h"

#include <cstdint>

namespace
{
    const BlueTraceAPI& Trace()
    {
        static const BlueTraceAPI* api = []() -> const BlueTraceAPI*
            {
                HMODULE module = nullptr;

                // 保留模块引用，保证函数表在使用期间有效。
                // Retain the module while its function table is in use.
                if (!GetModuleHandleExW(0, L"tier0.dll", &module))
                {
                    BlueTier0Binding::Fail(
                        "Blue tier0.dll is not loaded for tracing.");
                }

                const auto query = reinterpret_cast<BlueTraceGetAPIFn>(
                    GetProcAddress(module, "BlueTrace_GetAPI"));

                if (!query)
                {
                    BlueTier0Binding::Fail(
                        "BlueTrace_GetAPI is missing.");
                }

                const BlueTraceAPI* result = query(
                    1u,
                    static_cast<uint32_t>(sizeof(BlueTraceAPI)));

                if (!result ||
                    result->version != 1u ||
                    result->size != sizeof(BlueTraceAPI) ||
                    !result->Begin ||
                    !result->End)
                {
                    BlueTier0Binding::Fail(
                        "Blue trace API is incompatible.");
                }

                return result;
            }();

        return *api;
    }
}

#if defined(_M_IX86) && !defined(BLUE_BRIDGE_STATIC)
#pragma comment(linker, "/EXPORT:ETWBegin=_ETWBegin")
#pragma comment(linker, "/EXPORT:ETWEnd=_ETWEnd")
#endif

// Source 入口只负责转发，事件由 Blue tier0 记录。
// Source entry points forward to Blue tier0's tracing service.
extern "C" BLUE_BRIDGE_API int64_t __cdecl ETWBegin(
    const char* message)
{
    return Trace().Begin(message);
}

extern "C" BLUE_BRIDGE_API int64_t __cdecl ETWEnd(
    const char* message,
    int64_t startTime)
{
    return Trace().End(message, startTime);
}