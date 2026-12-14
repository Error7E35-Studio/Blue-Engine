// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

// 操作系统绑定由 Blue tier0 提供，SDK 兼容层只转换参数与返回值。
// Blue tier0 supplies OS bindings; compatibility adapters translate arguments/results.
#include "BlueWindowsLiveAPI.h"
#include "include/Platform.h"
#include <ctime>
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "advapi32.lib")
#pragma comment(lib, "ws2_32.lib")

#if defined(_M_IX86) && !defined(BLUE_TIER0_STATIC)
#pragma comment(linker, "/EXPORT:BlueWindowsLive_GetAPI=_BlueWindowsLive_GetAPI")
#endif

namespace
{
int64_t __cdecl UnixSeconds() { return int64_t(std::time(nullptr)); }
const BlueWindowsLiveAPI api{
    sizeof(BlueWindowsLiveAPI), 1,
    &PeekMessageA, &recvfrom, &recv, &send, &GetCursorPos, &ScreenToClient,
    &GetCommandLineA, &RegOpenKeyExA, &RegSetValueExA, &RegQueryValueExA,
    &RegCreateKeyExA, &RegCloseKey, &GetNumberOfConsoleInputEvents, &ReadConsoleInputA,
    &GetKeyState, &CreateThread, &WaitForSingleObject, &WaitForMultipleObjects,
    &EnterCriticalSection, &SetLastError, &UnixSeconds
};
}

extern "C" BLUE_TIER0_API const BlueWindowsLiveAPI* __cdecl
BlueWindowsLive_GetAPI(uint32_t version, uint32_t size)
{
    return version == api.version && size == api.size ? &api : nullptr;
}
