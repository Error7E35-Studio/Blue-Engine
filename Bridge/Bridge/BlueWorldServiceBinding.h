// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once

#include "BlueTier0Binding.h"
#include "../../Blue Engine Core/Engine/BlueSpatialPartitionAPI.h"
#include "../../Blue Engine Core/Engine/BlueBoxCastAPI.h"
#include "../../Blue Engine Core/Engine/BlueVisibilityAPI.h"

namespace BlueWorldServiceBinding
{
    template<class API>
    inline const API& Acquire(const char* entry, uint32_t version)
    {
        static const API* result = [entry, version]() -> const API*
        {
            HMODULE module = nullptr;
            if (!GetModuleHandleExW(0, L"Engine.dll", &module))
                BlueTier0Binding::Fail("Engine.dll must be loaded before using the world-service adapter.");
            using QueryFn = const API* (__cdecl*)(uint32_t, uint32_t);
            const auto query = reinterpret_cast<QueryFn>(GetProcAddress(module, entry));
            if (!query)
            {
                FreeLibrary(module);
                BlueTier0Binding::Fail(entry);
            }
            const API* api = query(version, static_cast<uint32_t>(sizeof(API)));
            if (!api || api->version != version || api->size != sizeof(API))
            {
                FreeLibrary(module);
                BlueTier0Binding::Fail("World-service API mismatch; rebuild and deploy the matching Engine.dll.");
            }
            // 模块引用保留到进程结束，避免外部 ABI 对象晚析构时函数指针悬空。
            // Retain the module through late ABI-object destruction.
            return api;
        }();
        return *result;
    }
    inline const BlueSpatialPartitionAPI& Partition()
    {
        const auto& api = Acquire<BlueSpatialPartitionAPI>("BlueEngine_GetSpatialPartitionAPI", 2);
        if (!api.Create || !api.Destroy || !api.CreateObject || !api.DestroyObject || !api.Move ||
            !api.ChangeLists || !api.Hide || !api.Unhide || !api.Suppress || !api.ReadObject ||
            !api.Query || !api.MatchObject || !api.GetStats || !api.WriteStats)
            BlueTier0Binding::Fail("Incomplete Blue spatial partition API.");
        return api;
    }
    inline const BlueBoxCastAPI& BoxCast()
    {
        const auto& api = Acquire<BlueBoxCastAPI>("BlueEngine_GetBoxCastAPI", 1);
        if (!api.Cast) BlueTier0Binding::Fail("Incomplete Blue box-cast API.");
        return api;
    }
    inline const BlueVisibilityAPI& Visibility()
    {
        const auto& api = Acquire<BlueVisibilityAPI>("BlueEngine_GetVisibilityAPI", 1);
        if (!api.Create || !api.Destroy || !api.GetPoint || !api.GetPVS ||
            !api.CheckPoint || !api.CheckBox || !api.CheckHeadnode || !api.UnionBoxPVS ||
            !api.GetBoxInfo || !api.SetPortals || !api.AreasConnected ||
            !api.GetAreaBits || !api.GetPortalPlane || !api.GetClusterBounds)
            BlueTier0Binding::Fail("Incomplete Blue visibility API.");
        return api;
    }
    inline void Require(BlueEntityResult status, const char* operation)
    {
        if (status == BlueEntityResult::Ok) return;
        BlueTier0Binding::Get().WriteText(BlueTier0LogLevel::Error, "WorldServiceAdapter", operation);
        BlueTier0Binding::Fail(operation);
    }
}
