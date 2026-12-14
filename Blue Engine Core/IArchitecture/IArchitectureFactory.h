// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once

#include "IArchitecture.h"
#include "SIMD.h"

extern "C"
{
    // C ABI 是架构 DLL 与独立 Engine 之间的桥；禁止跨边界传递 STL 所有权。
    // The C ABI is the bridge between the architecture DLL and the standalone
    // engine; STL ownership must not cross this boundary.
    BLUE_ARCHITECTURE_API uint32_t BlueArchitecture_GetInterfaceVersion();
    BLUE_ARCHITECTURE_API bool BlueArchitecture_Initialize();
    BLUE_ARCHITECTURE_API void BlueArchitecture_Shutdown();
    BLUE_ARCHITECTURE_API bool BlueArchitecture_IsInitialized();
    BLUE_ARCHITECTURE_API const Blue::Architecture::IArchitecture* BlueArchitecture_Get();
    BLUE_ARCHITECTURE_API const Blue::Architecture::ISIMD* BlueArchitecture_GetDefaultSIMD();
}

namespace Blue::Architecture
{
    // 破坏 ABI/语义兼容性时递增，加载方可在调用其他入口前拒绝错误版本。
    // Increment for ABI/semantic breaks so loaders can reject an incompatible
    // module before calling any other entry point.
    constexpr uint32_t InterfaceVersion = 4;

    // C++ 便利包装保持调用点类型安全，同时仍落到上面的 C ABI。
    // Type-safe C++ convenience wrappers that still resolve through the C ABI above.
    inline bool Initialize() { return BlueArchitecture_Initialize(); }
    inline void Shutdown() { BlueArchitecture_Shutdown(); }
    inline bool IsInitialized() { return BlueArchitecture_IsInitialized(); }
    inline const IArchitecture* Get() { return BlueArchitecture_Get(); }
    inline const ISIMD* GetDefaultSIMD() { return BlueArchitecture_GetDefaultSIMD(); }
}
