// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

#include "BridgeExport.h"
#include "BlueTier0Binding.h"
#include "BlueWaitAPI.h"

#include <atomic>

namespace
{
    using ThreadedLoadLibraryFn = int(__cdecl*)();

    std::atomic<ThreadedLoadLibraryFn> g_loadLibraryCallback
    {
        nullptr
    };

    const BlueWaitAPI& WaitAPI()
    {
        static const BlueWaitAPI* api = []() -> const BlueWaitAPI*
            {
                HMODULE module = nullptr;

                if (!GetModuleHandleExW(0, L"tier0.dll", &module))
                {
                    BlueTier0Binding::Fail(
                        "Blue tier0.dll is not loaded for wait services.");
                }

                const auto query = reinterpret_cast<BlueWaitGetAPIFn>(
                    GetProcAddress(module, "BlueWait_GetAPI"));

                if (!query)
                {
                    BlueTier0Binding::Fail(
                        "Loaded tier0.dll does not export BlueWait_GetAPI.");
                }

                const BlueWaitAPI* result = query(
                    1u,
                    static_cast<uint32_t>(sizeof(BlueWaitAPI)));

                if (!result ||
                    result->version != 1u ||
                    result->size != sizeof(BlueWaitAPI) ||
                    !result->Wait)
                {
                    BlueTier0Binding::Fail(
                        "Blue wait API is incompatible.");
                }

                // 保留模块引用，防止缓存的函数表失效。
                // Retain the module reference to keep the cached table valid.
                return result;
            }();

        return *api;
    }
}

// SDK 使用 Windows 句柄；桥接将其作为借用的通用句柄传给 Blue。
// The SDK uses Windows handles; pass them to Blue as borrowed opaque handles.
extern "C" BLUE_BRIDGE_API int __cdecl
ThreadWaitForObjects(
    int count,
    const HANDLE* handles,
    bool waitAll,
    unsigned timeout)
{
    if (count <= 0 || count > MAXIMUM_WAIT_OBJECTS || !handles)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return -1;
    }

    void* blueHandles[MAXIMUM_WAIT_OBJECTS]{};

    for (int i = 0; i < count; ++i)
        blueHandles[i] = handles[i];

    uint32_t index = 0;

    const BlueWaitStatus status = WaitAPI().Wait(
        static_cast<uint32_t>(count),
        blueHandles,
        waitAll ? 1u : 0u,
        timeout,
        &index);

    // 转回 SDK 调用方预期的等待结果。
    // Translate into the wait results expected by SDK callers.
    switch (status)
    {
    case BlueWaitStatus::Signaled:
        return static_cast<int>(WAIT_OBJECT_0 + index);

    case BlueWaitStatus::Abandoned:
        return static_cast<int>(WAIT_ABANDONED_0 + index);

    case BlueWaitStatus::Timeout:
        return static_cast<int>(WAIT_TIMEOUT);

    default:
        return -1;
    }
}

// 这是 Source 兼容层的回调注册状态，不放入 Blue 核心。
// This callback registration belongs to Source compatibility, not Blue core.
extern "C" BLUE_BRIDGE_API void __cdecl
SetThreadedLoadLibraryFunc(ThreadedLoadLibraryFn callback)
{
    g_loadLibraryCallback.store(callback, std::memory_order_release);
}

extern "C" BLUE_BRIDGE_API ThreadedLoadLibraryFn __cdecl
GetThreadedLoadLibraryFunc()
{
    return g_loadLibraryCallback.load(std::memory_order_acquire);
}