// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once
// 原生 Windows 实时服务，不依赖 Source 的 VCR 表或 SDK 类型。
// Native Windows live services; no Source VCR table or SDK types are used.
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <windows.h>
#include <cstdint>

struct BlueWindowsLiveAPI
{
    uint32_t size, version;
    decltype(&::PeekMessageA) Peek;
    decltype(&::recvfrom) SocketReceiveFrom;
    decltype(&::recv) SocketReceive;
    decltype(&::send) SocketSend;
    decltype(&::GetCursorPos) CursorPosition;
    decltype(&::ScreenToClient) ClientPosition;
    decltype(&::GetCommandLineA) CommandLine;
    decltype(&::RegOpenKeyExA) RegistryOpen;
    decltype(&::RegSetValueExA) RegistrySet;
    decltype(&::RegQueryValueExA) RegistryQuery;
    decltype(&::RegCreateKeyExA) RegistryCreate;
    decltype(&::RegCloseKey) RegistryClose;
    decltype(&::GetNumberOfConsoleInputEvents) ConsoleCount;
    decltype(&::ReadConsoleInputA) ConsoleRead;
    decltype(&::GetKeyState) KeyState;
    decltype(&::CreateThread) ThreadCreate;
    decltype(&::WaitForSingleObject) WaitOne;
    decltype(&::WaitForMultipleObjects) WaitMany;
    decltype(&::EnterCriticalSection) EnterSection;
    decltype(&::SetLastError) SetError;
    int64_t(__cdecl* UnixSeconds)();
};
using BlueWindowsLiveGetAPIFn = const BlueWindowsLiveAPI*(__cdecl*)(uint32_t, uint32_t);
