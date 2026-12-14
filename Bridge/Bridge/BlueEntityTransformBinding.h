// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once

#include "BlueTier0Binding.h"
#include "../../Blue Engine Core/Engine/BlueEntityTransformAPI.h"

namespace BlueEntityTransformBinding
{
    inline const BlueEntityTransformAPI& Get()
    {
        static const BlueEntityTransformAPI* api = []()
            -> const BlueEntityTransformAPI*
            {
                HMODULE module = nullptr;

                if (!GetModuleHandleExW(0, L"Engine.dll", &module))
                {
                    BlueTier0Binding::Fail(
                        "Transform service: Engine.dll is not loaded.");
                }

                const auto query =
                    reinterpret_cast<BlueEntityTransformGetAPIFn>(
                        GetProcAddress(
                            module,
                            "BlueEngine_GetEntityTransformAPI"));

                if (!query)
                {
                    FreeLibrary(module);
                    BlueTier0Binding::Fail(
                        "BlueEngine_GetEntityTransformAPI is missing.");
                }

                const BlueEntityTransformAPI* result = query(
                    1u,
                    static_cast<uint32_t>(
                        sizeof(BlueEntityTransformAPI)));

                if (!result ||
                    result->version != 1u ||
                    result->size != sizeof(BlueEntityTransformAPI) ||
                    !result->Set ||
                    !result->Get)
                {
                    FreeLibrary(module);
                    BlueTier0Binding::Fail(
                        "Incompatible Blue entity transform API.");
                }

                // 保留模块引用，保证函数表生命期。
                // Retain the module while the API table is in use.
                return result;
            }();

        return *api;
    }
}