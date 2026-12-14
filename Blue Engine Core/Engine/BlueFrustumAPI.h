// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once
#include "BlueEntityBoundsAPI.h"

// Generic column-major clip matrix and Blue-coordinate bounds; no SDK types.
struct BlueFrustumAPI
{
    uint32_t size, version;
    BlueEntityResult(__cdecl *BoxVisible)(const float *viewProjection,
        const BlueEntityBounds *, uint32_t homogeneousDepth, uint32_t *visible);
};
using BlueFrustumGetAPIFn = const BlueFrustumAPI *(__cdecl *)(uint32_t, uint32_t);
