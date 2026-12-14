// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once

// Stable bootstrap boundary between the executable and launcher.dll.
// EXE 与 launcher.dll 之间的稳定引导边界。
using BlueLauncherMainFn = int(__cdecl*)(int argc, wchar_t* argv[]);

#ifdef BLUE_LAUNCHER_EXPORTS
#define BLUE_LAUNCHER_API extern "C" __declspec(dllexport)
#else
#define BLUE_LAUNCHER_API extern "C"
#endif

BLUE_LAUNCHER_API int __cdecl LauncherMain(int argc, wchar_t* argv[]);

