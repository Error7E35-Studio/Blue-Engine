// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once
#include "BlueEntityAPI.h"
// Generic projected surface mark; target=0 is the installed static scene.
// All coordinates and ownership belong to Blue; no SDK objects cross the API.
struct BlueSurfaceMark
{
    uint32_t size, pointProjection, frontSurfaceOnly;
    uint64_t target, appearance;
    float start[3], delta[3], up[3], width, height, color[4];
    uint32_t useUVRegion;
    float uvRegion[4]; // min U/V, max U/V; ignored when useUVRegion is zero.
};
struct BlueModelDecalAPI
{
    uint32_t size, version;
    BlueEntityResult(__cdecl *Project)(const BlueSurfaceMark *);
    // UINT64_MAX clears all; UINT64_MAX-1 clears model marks, retaining world marks.
    void(__cdecl *Remove)(uint64_t target);
    BlueEntityResult(__cdecl *Read)(uint32_t *modelMarks,uint32_t *worldMarks,uint32_t *vertices);
    // resource=0 samples the static scene; otherwise transform local model geometry.
    BlueEntityResult(__cdecl *Sample)(uint64_t resource,const float *transform,
        const float *start,const float *delta,float *rgb,uint32_t *material);
};
using BlueModelDecalGetAPIFn = const BlueModelDecalAPI *(__cdecl *)(uint32_t, uint32_t);
