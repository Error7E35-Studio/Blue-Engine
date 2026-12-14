// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once

#include "BridgeExport.h"
#include "../../Blue Engine Core/Engine/BlueEntityAPI.h"

struct BlueSourceWorldTraceQuery
{
    uint32_t size;
    uint32_t contentsMask;

    // 全部使用 Source 坐标。
    // All inputs use Source coordinates.
    float start[3];
    float end[3];

    // 相对于 start/end 原点的盒体范围；全零表示射线。
    // Hull bounds relative to start/end; all zeros mean a ray.
    float mins[3];
    float maxs[3];
};

struct BlueSourceWorldTraceResult
{
    uint32_t size;

    uint32_t hit;
    uint32_t startSolid;
    uint32_t allSolid;
    uint32_t hasNormal;

    uint32_t contents;
    uint32_t brushId;

    float fraction;
    float fractionLeftSolid;

    // 运动原点的位置，不是盒体表面接触点。
    // Position of the moving origin, not a hull contact point.
    float endPosition[3];
    float normal[3];
    // Source 坐标中的平面距离；仅 hasNormal 非零时有效。
    // Source-space plane distance, valid only when hasNormal is set.
    float planeDistance;
};

extern "C" BLUE_BRIDGE_API BlueEntityResult __cdecl
BlueBridge_TraceWorldBrushes(
    const BlueSourceWorldTraceQuery* query,
    BlueSourceWorldTraceResult* output);