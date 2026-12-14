// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once
#include "BlueRigidBodyAPI.h"

// Exact translated convex/compound geometry queries. All coordinates are Blue's.
struct BlueShapePairSweep
{
    uint32_t size;
    uint64_t moving, target;
    float start[3], delta[3], rotation[4];
    float targetPosition[3], targetRotation[4];
};
struct BlueShapeSweepAPI
{
    uint32_t size, version;
    BlueEntityResult(__cdecl *Cast)(const BlueShapePairSweep *, BlueShapeTraceHit *);
};
using BlueShapeSweepGetAPIFn = const BlueShapeSweepAPI *(__cdecl *)(uint32_t, uint32_t);
