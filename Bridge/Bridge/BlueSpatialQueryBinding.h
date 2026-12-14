// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once

#include "BlueTier0Binding.h"
#include "../../Blue Engine Core/Engine/BlueSpatialQueryAPI.h"

namespace BlueSpatialQueryBinding
{
    inline const BlueSpatialQueryAPI& Get()
    {
        static const BlueSpatialQueryAPI* api = []()
            -> const BlueSpatialQueryAPI*
            {
                HMODULE module = nullptr;

                if (!GetModuleHandleExW(0, L"Engine.dll", &module))
                {
                    BlueTier0Binding::Fail(
                        "Spatial query: Engine.dll is not loaded.");
                }

                const auto query =
                    reinterpret_cast<BlueSpatialQueryGetAPIFn>(
                        GetProcAddress(
                            module,
                            "BlueEngine_GetSpatialQueryAPI"));

                if (!query)
                {
                    FreeLibrary(module);
                    BlueTier0Binding::Fail(
                        "BlueEngine_GetSpatialQueryAPI is missing.");
                }

                const BlueSpatialQueryAPI* result = query(
                    1u,
                    static_cast<uint32_t>(sizeof(BlueSpatialQueryAPI)));

                if (!result ||
                    result->version != 1u ||
                    result->size != sizeof(BlueSpatialQueryAPI) ||
                    !result->QueryAABB)
                {
                    FreeLibrary(module);
                    BlueTier0Binding::Fail(
                        "Incompatible Blue spatial query API.");
                }

                return result;
            }();

        return *api;
    }
}