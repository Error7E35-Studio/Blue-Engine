// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once

#include "BlueEntityAPI.h"

struct BlueEntityBounds
{
    uint32_t size;
    float mins[3];
    float maxs[3];
};

struct BlueEntityBoundsAPI
{
    uint32_t size;
    uint32_t version;

    BlueEntityResult(__cdecl* SetLocal)(
        BlueEntityHandle entity,
        const BlueEntityBounds* bounds);

    BlueEntityResult(__cdecl* GetWorld)(
        BlueEntityHandle entity,
        BlueEntityBounds* bounds);
};

using BlueEntityBoundsGetAPIFn =
const BlueEntityBoundsAPI* (__cdecl*)(
    uint32_t version,
    uint32_t size);