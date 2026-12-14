// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once
#include "BlueWorldServiceBinding.h"
#include "../../Blue Engine Core/Engine/BlueSimulationClockAPI.h"
namespace BlueSource
{
    inline const BlueSimulationClockAPI& SimulationClockAPI()
    {
        const auto& a=BlueWorldServiceBinding::Acquire<BlueSimulationClockAPI>("BlueEngine_GetSimulationClockAPI",1);
        if(!a.Create || !a.Destroy || !a.Advance || !a.SetBenchmark)BlueTier0Binding::Fail("Incomplete Engine simulation clock API.");
        return a;
    }
}
