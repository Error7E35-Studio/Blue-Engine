// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once

#include "BlueEntityBoundsAPI.h"

struct BlueBoxCastQuery
{
    uint32_t size;
    uint32_t categoryBits;
    uint32_t queryMask;
    float start[3];          // moving AABB center in Blue world coordinates
    float delta[3];
    float halfExtents[3];    // all zero for a point/ray
    BlueEntityBounds targetLocalBounds;
    float targetToWorld[3][4]; // fixed orthogonal rotation/scale + translation; no shear
};
enum BlueBoxCastFlags : uint32_t
{
    BLUE_BOX_CAST_HAS_NORMAL = 1u << 0,
    BLUE_BOX_CAST_START_INSIDE = 1u << 1,
    BLUE_BOX_CAST_ALL_INSIDE = 1u << 2
};
struct BlueBoxCastHit
{
    uint32_t size;
    uint32_t hit;
    uint32_t flags;
    uint32_t categoryBits;
    float fraction;
    float exitFraction;     // clipped to the segment [0,1]
    float center[3];        // center at fraction, not a surface contact point
    float normal[3];
    float planeDistance;    // target support plane along the normal
};
struct BlueBoxCastAPI
{
    uint32_t size;
    uint32_t version;
    // 连续 SAT 查询。起点穿入时 fraction=0；边界接触也报告 hit。
    // Continuous SAT. Initial penetration uses fraction=0; touching counts as hit.
    // No SDK trace structure, material or entity pointer crosses this boundary.
    BlueEntityResult(__cdecl* Cast)(const BlueBoxCastQuery*, BlueBoxCastHit*);
};
using BlueBoxCastGetAPIFn = const BlueBoxCastAPI* (__cdecl*)(uint32_t, uint32_t);
