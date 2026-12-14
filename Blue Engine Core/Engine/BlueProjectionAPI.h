// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once
// 投影资源描述，无 SDK/材质指针。/ Projection resource descriptions without SDK/material pointers.
#include "BlueEntityAPI.h"
struct BlueProjection
{
    uint32_t size, id, kind, cache, enabled, bias;
    uint64_t receiverMaterial, casterMaterial;
    float matrix[16], uv[4], falloffOffset, maximumDistance, falloffAmount;
    uint32_t planeCount;
    float planes[24];
};
struct BlueProjectionAPI
{
    uint32_t size, version;
    BlueEntityResult(__cdecl *Create)(const BlueProjection *, uint32_t *);
    BlueEntityResult(__cdecl *Destroy)(uint32_t);
    BlueEntityResult(__cdecl *Read)(uint32_t, BlueProjection *);
    BlueEntityResult(__cdecl *Write)(const BlueProjection *);
    // 当前后端投影接收器支持情况，和 GPU 格式支持分开报告。
    // Report receiver-pipeline support separately from GPU texture-format support.
    uint32_t(__cdecl *SupportsDepthProjection)();
};
