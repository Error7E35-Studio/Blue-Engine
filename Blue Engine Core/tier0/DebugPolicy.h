// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <Windows.h>
#include <shellapi.h>
#include <cwchar>

#pragma comment(lib, "Shell32.lib")

namespace Blue::Debug
{
    // 只读取当前进程命令行，不依赖 Engine 或 Source 初始化。
    // Read the process command line independently of Engine/Source startup.
    inline bool NoCoreDebug()
    {
        static const bool enabled = []() -> bool
            {
                int argc = 0;
                wchar_t** argv = CommandLineToArgvW(
                    GetCommandLineW(), &argc);

                if (!argv)
                    return false;

                bool result = false;
                bool valid = true;

                for (int i = 1; i < argc; ++i)
                {
                    if (_wcsicmp(argv[i], L"-nocoredebug") != 0)
                        continue;

                    if (i + 1 >= argc)
                    {
                        valid = false;
                        break;
                    }

                    const wchar_t* value = argv[++i];

                    if (std::wcscmp(value, L"1") == 0)
                        result = true;
                    else if (std::wcscmp(value, L"0") == 0)
                        result = false;
                    else
                    {
                        valid = false;
                        break;
                    }
                }

                LocalFree(argv);

                if (!valid)
                {
                    OutputDebugStringA(
                        "[Blue] Invalid -nocoredebug argument; "
                        "expected 0 or 1. Override disabled.\n");

                    return false;
                }

                return result;
            }();

        return enabled;
    }
}