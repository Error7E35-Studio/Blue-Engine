// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#include "BlueConsoleAPI.h"
#include "include/Platform.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <Windows.h>

#include <algorithm>
#include <cstring>
#include <limits>
#include <mutex>
#include <string>

namespace
{
    std::mutex& ConsoleMutex()
    {
        static std::mutex mutex;
        return mutex;
    }

    // Windows 传统控制台使用 16 色调色板。
    // The classic Windows console uses a 16-color palette.
    WORD NearestColor(
        const CONSOLE_SCREEN_BUFFER_INFOEX& information,
        uint8_t red,
        uint8_t green,
        uint8_t blue)
    {
        unsigned bestDistance =
            (std::numeric_limits<unsigned>::max)();

        WORD bestIndex = 0;

        for (WORD index = 0; index < 16; ++index)
        {
            const COLORREF entry = information.ColorTable[index];

            const int dr = static_cast<int>(red) -
                static_cast<int>(GetRValue(entry));

            const int dg = static_cast<int>(green) -
                static_cast<int>(GetGValue(entry));

            const int db = static_cast<int>(blue) -
                static_cast<int>(GetBValue(entry));

            const unsigned distance =
                static_cast<unsigned>(
                    dr * dr + dg * dg + db * db);

            if (distance < bestDistance)
            {
                bestDistance = distance;
                bestIndex = index;
            }
        }

        return bestIndex;
    }

    bool WriteRedirected(HANDLE output, const char* text, size_t length)
    {
        while (length != 0)
        {
            const DWORD requested = static_cast<DWORD>(
                (std::min)(length, size_t{ 16384 }));

            DWORD written = 0;

            if (!WriteFile(
                output, text, requested, &written, nullptr) ||
                written == 0)
            {
                return false;
            }

            text += written;
            length -= written;
        }

        return true;
    }

    bool WriteConsoleText(HANDLE output, const std::wstring& text)
    {
        size_t offset = 0;

        while (offset < text.size())
        {
            const DWORD requested = static_cast<DWORD>(
                (std::min)(text.size() - offset, size_t{ 16384 }));

            DWORD written = 0;

            if (!WriteConsoleW(
                output,
                text.data() + offset,
                requested,
                &written,
                nullptr) ||
                written == 0)
            {
                return false;
            }

            offset += written;
        }

        return true;
    }

    uint32_t __cdecl WriteColor(
        uint8_t red,
        uint8_t green,
        uint8_t blue,
        const char* text)
    {
        if (!text)
            return 0;

        try
        {
            const size_t length = std::strlen(text);

            if (length == 0)
                return 1;

            if (length >
                static_cast<size_t>((std::numeric_limits<int>::max)()))
            {
                return 0;
            }

            std::lock_guard<std::mutex> lock(ConsoleMutex());

            HANDLE output = GetStdHandle(STD_OUTPUT_HANDLE);

            if (!output || output == INVALID_HANDLE_VALUE)
            {
                OutputDebugStringA(text);
                return 0;
            }

            DWORD mode = 0;

            if (!GetConsoleMode(output, &mode))
            {
                // 重定向到文件或管道时输出原始 UTF-8，不混入颜色码。
                // Preserve UTF-8 without color codes when redirected.
                return WriteRedirected(output, text, length) ? 1u : 0u;
            }

            const int required = MultiByteToWideChar(
                CP_UTF8,
                MB_ERR_INVALID_CHARS,
                text,
                static_cast<int>(length),
                nullptr,
                0);

            if (required <= 0)
                return 0;

            std::wstring wide(static_cast<size_t>(required), L'\0');

            if (!MultiByteToWideChar(
                CP_UTF8,
                MB_ERR_INVALID_CHARS,
                text,
                static_cast<int>(length),
                wide.data(),
                required))
            {
                return 0;
            }

            CONSOLE_SCREEN_BUFFER_INFOEX information{};
            information.cbSize = sizeof(information);

            const bool hasAttributes =
                GetConsoleScreenBufferInfoEx(
                    output, &information) != FALSE;

            bool changedColor = false;

            if (hasAttributes)
            {
                const WORD foreground =
                    NearestColor(information, red, green, blue);

                const WORD attributes = static_cast<WORD>(
                    (information.wAttributes & 0xfff0u) |
                    foreground);

                changedColor =
                    SetConsoleTextAttribute(output, attributes) != FALSE;
            }

            const bool written = WriteConsoleText(output, wide);

            bool restored = true;

            if (changedColor)
            {
                restored = SetConsoleTextAttribute(
                    output, information.wAttributes) != FALSE;
            }

            return written && restored ? 1u : 0u;
        }
        catch (...)
        {
            // 不让异常穿过函数表边界。
            // Do not propagate exceptions across the API boundary.
            OutputDebugStringA("[BlueConsole] Colored output failed.\n");
            return 0;
        }
    }

    const BlueConsoleAPI g_api
    {
        static_cast<uint32_t>(sizeof(BlueConsoleAPI)),
        1u,
        &WriteColor
    };
}

#if defined(_M_IX86) && !defined(BLUE_TIER0_STATIC)
#pragma comment(linker, "/EXPORT:BlueConsole_GetAPI=_BlueConsole_GetAPI")
#endif

extern "C" BLUE_TIER0_API
const BlueConsoleAPI* __cdecl BlueConsole_GetAPI(
    uint32_t version,
    uint32_t size)
{
    if (version != 1u || size != sizeof(BlueConsoleAPI))
        return nullptr;

    return &g_api;
}