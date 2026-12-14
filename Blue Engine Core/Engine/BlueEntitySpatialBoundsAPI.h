// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once

#include "BlueEntityBoundsAPI.h"

struct BlueEntitySpatialBoundsAPI
{
    uint32_t size;
    uint32_t version;

    // 世界空间中的宽阶段候选边界，不代表精确物理形状。
    // World-space broad-phase bounds, not an exact physics shape.
    BlueEntityResult(__cdecl* SetWorld)(
        BlueEntityHandle entity,
        const BlueEntityBounds* bounds);

    BlueEntityResult(__cdecl* ClearWorld)(
        BlueEntityHandle entity);
};

using BlueEntitySpatialBoundsGetAPIFn =
const BlueEntitySpatialBoundsAPI* (__cdecl*)(
    uint32_t version,
    uint32_t size);