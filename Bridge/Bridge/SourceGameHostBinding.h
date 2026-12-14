// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once
#include "BlueWorldServiceBinding.h"
#include "../../Blue Engine Core/Engine/BlueGameHostAPI.h"

bool BlueBridge_InitializeGameHost(uint32_t maxClients);
void BlueBridge_ShutdownGameHost();
BlueGameHost BlueBridge_GetGameHost();

namespace BlueGameHostBinding
{
    inline bool Compatible(const BlueGameHostAPI* api)
    {
        return api && api->version == 1 && api->size == sizeof(BlueGameHostAPI) &&
            api->Create && api->Destroy && api->RegisterClient && api->UnregisterClient && api->ReadClient &&
            api->SetIdentity && api->SetNameLocked && api->SetView && api->SetCrosshair && api->ReadUserValue &&
            api->WriteUserValue && api->ReadHost && api->SetServerIdentity && api->SetSaveInfo;
    }
    inline const BlueGameHostAPI& Get()
    {
        const auto& api = BlueWorldServiceBinding::Acquire<BlueGameHostAPI>("BlueEngine_GetGameHostAPI", 1);
        if (!Compatible(&api))
            BlueTier0Binding::Fail("Incomplete Blue game-host API.");
        return api;
    }
}
