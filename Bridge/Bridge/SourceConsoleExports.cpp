// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

#include "BridgeExport.h"
#include "BlueTier0Binding.h"

#include "../../Blue Engine Core/tier0/BlueConsoleAPI.h"

// 使用 SDK 的实际 Color 声明。
// Use the SDK's actual Color declaration.
#include "../../source-sdk-2013-master/src/public/Color.h"

#include <cstdarg>
#include <cstdio>
#include <vector>

static_assert(sizeof(Color) == 4);
static_assert(alignof(Color) == 1);

namespace
{
    const BlueConsoleAPI& Console()
    {
        static const BlueConsoleAPI* api =
            []() -> const BlueConsoleAPI*
            {
                HMODULE module = nullptr;

                if (!GetModuleHandleExW(0, L"tier0.dll", &module))
                {
                    BlueTier0Binding::Fail(
                        "Blue tier0.dll is not loaded for console output.");
                }

                const auto query =
                    reinterpret_cast<BlueConsoleGetAPIFn>(
                        GetProcAddress(module, "BlueConsole_GetAPI"));

                if (!query)
                {
                    BlueTier0Binding::Fail(
                        "BlueConsole_GetAPI is missing.");
                }

                const BlueConsoleAPI* result = query(
                    1u,
                    static_cast<uint32_t>(sizeof(BlueConsoleAPI)));

                if (!result ||
                    result->version != 1u ||
                    result->size != sizeof(BlueConsoleAPI) ||
                    !result->WriteColor)
                {
                    BlueTier0Binding::Fail(
                        "Blue console API is incompatible.");
                }

                // 保留模块引用，保证函数表有效。
                // Retain the module reference for the API lifetime.
                return result;
            }();

        return *api;
    }

    void ForwardColor(
        const Color& color,
        const char* format,
        va_list arguments)
    {
        if (!format)
            return;

        va_list sizing;
        va_copy(sizing, arguments);
        const int required = _vscprintf(format, sizing);
        va_end(sizing);

        if (required < 0)
        {
            OutputDebugStringA(
                "[Bridge] ConColorMsg formatting failed.\n");
            return;
        }

        try
        {
            std::vector<char> text(
                static_cast<size_t>(required) + 1);

            va_list rendering;
            va_copy(rendering, arguments);

            const int written = vsnprintf(
                text.data(),
                text.size(),
                format,
                rendering);

            va_end(rendering);

            if (written < 0 ||
                static_cast<size_t>(written) >= text.size())
            {
                OutputDebugStringA(
                    "[Bridge] ConColorMsg formatting failed.\n");
                return;
            }

            // 文本控制台没有透明度；使用 RGB，不把 alpha=0 当成隐藏。
            // Text consoles have no alpha; preserve RGB visibility.
            if (!Console().WriteColor(
                static_cast<uint8_t>(color.r()),
                static_cast<uint8_t>(color.g()),
                static_cast<uint8_t>(color.b()),
                text.data()))
            {
                BlueTier0Binding::Get().WriteText(
                    BlueTier0LogLevel::Error,
                    "ConColorMsg",
                    "Unable to complete colored console output.");
            }
        }
        catch (...)
        {
            OutputDebugStringA(
                "[Bridge] ConColorMsg buffer allocation failed.\n");
        }
    }
}

// 必须保留 C++ 链接，匹配 Client 的修饰符号。
// Preserve C++ linkage to match the client's decorated symbol.
BLUE_BRIDGE_API void __cdecl ConColorMsg(
    const Color& color,
    const char* format,
    ...)
{
    va_list arguments;
    va_start(arguments, format);

    ForwardColor(color, format, arguments);

    va_end(arguments);
}