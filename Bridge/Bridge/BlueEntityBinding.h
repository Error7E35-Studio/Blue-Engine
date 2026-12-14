// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once

#include "BlueTier0Binding.h"
#include "../../Blue Engine Core/Engine/BlueEntityAPI.h"

namespace BlueEntityBinding
{
    inline const BlueEntityAPI& Get()
    {
        static const BlueEntityAPI* api = []()
            -> const BlueEntityAPI*
            {
                HMODULE module = nullptr;

                if (!GetModuleHandleExW(0, L"Engine.dll", &module))
                    BlueTier0Binding::Fail(
                        "Entity service: Engine.dll is not loaded.");

                const auto query = reinterpret_cast<BlueEntityGetAPIFn>(
                    GetProcAddress(module, "BlueEngine_GetEntityAPI"));

                if (!query)
                {
                    FreeLibrary(module);
                    BlueTier0Binding::Fail(
                        "BlueEngine_GetEntityAPI is missing.");
                }

                const BlueEntityAPI* result = query(
                    1u,
                    static_cast<uint32_t>(sizeof(BlueEntityAPI)));

                if (!result ||
                    result->version != 1u ||
                    result->size != sizeof(BlueEntityAPI) ||
                    !result->Create ||
                    !result->Destroy ||
                    !result->IsAlive)
                {
                    FreeLibrary(module);
                    BlueTier0Binding::Fail(
                        "Incompatible Blue entity API.");
                }

                // 保留模块引用，避免函数表所属 DLL 被提前卸载。
                // Retain the module while its function table is in use.
                return result;
            }();

        return *api;
    }
}