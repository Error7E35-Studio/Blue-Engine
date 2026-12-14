// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once
#include "BlueEntityAPI.h"

// Engine-owned clock handles; no SDK objects or callbacks cross this ABI.
using BlueSimulationClock=uint64_t;
struct BlueSimulationStep
{
    // Caller supplies size. count is the number of simulation ticks due now.
    uint32_t size,count;
    uint64_t frame,firstTick,totalTicks;
    // Unprocessed simulation time is retained in remainingSeconds.
    double interval,realSeconds,remainingSeconds;
};
struct BlueSimulationClockAPI
{
    uint32_t size,version;
    BlueEntityResult(__cdecl* Create)(double interval,BlueSimulationClock*);
    BlueEntityResult(__cdecl* Destroy)(BlueSimulationClock);
    BlueEntityResult(__cdecl* Advance)(BlueSimulationClock,double elapsed,uint32_t simulating,BlueSimulationStep*);
    // Host policy: paused clocks stay paused; otherwise exactly one tick/frame.
    BlueEntityResult(__cdecl* SetBenchmark)(uint32_t enabled);
};
using BlueSimulationClockGetAPIFn=const BlueSimulationClockAPI*(__cdecl*)(uint32_t,uint32_t);
