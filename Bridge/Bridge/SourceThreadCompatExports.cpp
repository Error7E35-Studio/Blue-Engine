// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

#include "BridgeExport.h"
#include "BlueThreadCompatBinding.h"

#include <cstdint>

#if !defined(_M_X64)
#error This adapter requires Windows x64.
#endif

struct ThreadHandle_t__;
using ThreadHandle_t = ThreadHandle_t__*;

extern "C" BLUE_BRIDGE_API bool __cdecl Is64BitOS()
{
    return BlueThreadCompatBinding::Get().Is64BitOS() != 0;
}

extern "C" BLUE_BRIDGE_API
ThreadHandle_t __cdecl ThreadGetCurrentHandle()
{
    return static_cast<ThreadHandle_t>(
        BlueThreadCompatBinding::Get().CurrentThreadHandle());
}

extern "C" BLUE_BRIDGE_API
int __cdecl ThreadGetPriority(ThreadHandle_t handle)
{
    return BlueThreadCompatBinding::Get().GetPriority(handle);
}

extern "C" BLUE_BRIDGE_API
bool __cdecl ThreadSetPriority(ThreadHandle_t handle, int priority)
{
    return BlueThreadCompatBinding::Get().SetPriority(
        handle, priority) != 0;
}

extern "C" BLUE_BRIDGE_API
void __cdecl ThreadSetAffinity(ThreadHandle_t handle, int mask)
{
    // SDK 参数是 32 位位掩码；不要把负 int 符号扩展到高 32 位。
    // Preserve the SDK's 32-bit bitmask without sign extension.
    const uint64_t bits =
        static_cast<uint64_t>(static_cast<uint32_t>(mask));

    if (!BlueThreadCompatBinding::Get().SetAffinity(handle, bits))
    {
        BlueTier0Binding::Get().WriteText(
            BlueTier0LogLevel::Warning,
            "ThreadSetAffinity",
            "Unable to set the requested thread affinity.");
    }
}

extern "C" BLUE_BRIDGE_API
void __cdecl CatchAndWriteMiniDumpForVoidPtrFn(
    void(__cdecl* callback)(void*),
    void* context,
    bool exitQuietly)
{
    BlueThreadCompatBinding::Get().RunGuarded(
        callback,
        context,
        exitQuietly ? 1u : 0u);
}