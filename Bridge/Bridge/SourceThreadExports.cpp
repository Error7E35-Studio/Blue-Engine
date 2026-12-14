// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

#include "BridgeExport.h"
#include "BlueTier0Binding.h"
#include "BlueThreadAPI.h"

// 与 SDK 的 FORWARD_DECLARE_HANDLE(ThreadHandle_t) 保持一致。
// Match the SDK's opaque handle declaration exactly.
struct ThreadHandle_t__;
using ThreadHandle_t = ThreadHandle_t__*;
#if defined(_WIN64)
using ThreadId_t = uint64_t;
#else
using ThreadId_t = uint32_t;
#endif

using ThreadFunc_t = uintptr_t(__cdecl*)(void*);

namespace
{
    const BlueThreadAPI& Threads()
    {
        static const BlueThreadAPI* api = []() -> const BlueThreadAPI*
            {
                HMODULE module = nullptr;

                if (!GetModuleHandleExW(0, L"tier0.dll", &module))
                {
                    BlueTier0Binding::Fail(
                        "Blue tier0.dll is not loaded for thread services.");
                }

                const auto query = reinterpret_cast<BlueThreadGetAPIFn>(
                    GetProcAddress(module, "BlueThread_GetAPI"));

                if (!query)
                {
                    BlueTier0Binding::Fail(
                        "Loaded tier0.dll does not export BlueThread_GetAPI.");
                }

                const BlueThreadAPI* result = query(
                    1u,
                    static_cast<uint32_t>(sizeof(BlueThreadAPI)));

                if (!result ||
                    result->version != 1u ||
                    result->size != sizeof(BlueThreadAPI) ||
                    !result->Create ||
                    !result->Release)
                {
                    BlueTier0Binding::Fail(
                        "Blue thread API is incompatible.");
                }

                // 保留模块引用，保证线程服务函数指针有效。
                // Retain the module reference to keep service pointers valid.
                return result;
            }();

        return *api;
    }
}

// SDK 的三参数版本使用 C 导出。
// The SDK's three-argument version uses C linkage.
extern "C" BLUE_BRIDGE_API ThreadHandle_t __cdecl
CreateSimpleThread(
    ThreadFunc_t entry,
    void* context,
    unsigned stackSize)
{
    return reinterpret_cast<ThreadHandle_t>(
        Threads().Create(entry, context, stackSize, nullptr));
}

// SDK 的线程 ID 输出重载使用 C++ 导出。
// The thread-ID output overload uses C++ linkage.
BLUE_BRIDGE_API ThreadHandle_t __cdecl
CreateSimpleThread(
    ThreadFunc_t entry,
    void* context,
    ThreadId_t* threadId,
    unsigned stackSize)
{
    uint64_t blueId = 0;

    void* handle = Threads().Create(
        entry, context, stackSize, &blueId);

    if (threadId)
        *threadId = static_cast<ThreadId_t>(blueId);

    return reinterpret_cast<ThreadHandle_t>(handle);
}

extern "C" BLUE_BRIDGE_API bool __cdecl
ReleaseThreadHandle(ThreadHandle_t handle)
{
    return Threads().Release(
        reinterpret_cast<void*>(handle)) != 0;
}