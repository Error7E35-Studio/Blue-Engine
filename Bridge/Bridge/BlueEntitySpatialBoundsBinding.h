// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once

#include "BlueTier0Binding.h"
#include "../../Blue Engine Core/Engine/BlueEntitySpatialBoundsAPI.h"

namespace BlueEntitySpatialBoundsBinding
{
    inline const BlueEntitySpatialBoundsAPI& Get()
    {
        static const BlueEntitySpatialBoundsAPI* api = []()
            -> const BlueEntitySpatialBoundsAPI*
            {
                HMODULE module = nullptr;

                if (!GetModuleHandleExW(0, L"Engine.dll", &module))
                    BlueTier0Binding::Fail("Engine.dll is not loaded.");

                const auto query =
                    reinterpret_cast<BlueEntitySpatialBoundsGetAPIFn>(
                        GetProcAddress(
                            module,
                            "BlueEngine_GetEntitySpatialBoundsAPI"));

                if (!query)
                {
                    FreeLibrary(module);
                    BlueTier0Binding::Fail(
                        "BlueEngine_GetEntitySpatialBoundsAPI is missing.");
                }

                const auto* result = query(
                    1u,
                    static_cast<uint32_t>(
                        sizeof(BlueEntitySpatialBoundsAPI)));

                if (!result ||
                    result->version != 1u ||
                    result->size != sizeof(BlueEntitySpatialBoundsAPI) ||
                    !result->SetWorld ||
                    !result->ClearWorld)
                {
                    FreeLibrary(module);
                    BlueTier0Binding::Fail(
                        "Incompatible entity spatial bounds API.");
                }

                return result;
            }();

        return *api;
    }
}