// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once
// 通用调试绘图 ABI；不包含游戏或 GUI SDK。/ Generic debug-draw ABI without game or GUI SDKs.
#include "BlueEntityAPI.h"
struct BlueDebugVertex
{
    float position[3];
    uint32_t rgba;
};
struct BlueDebugText
{
    uint32_t size, id, world, rgba;
    float position[3], duration;
    int32_t line;
    char text[512];
};
struct BlueDebugOverlayAPI
{
    uint32_t size, version;
    BlueEntityResult(__cdecl *Geometry)(const BlueDebugVertex *, uint32_t, uint32_t lines, uint32_t noDepth,
                                        float seconds);
    BlueEntityResult(__cdecl *Text)(const BlueDebugText *);
    BlueEntityResult(__cdecl *ReadTexts)(BlueDebugText *, uint32_t, uint32_t *);
    BlueEntityResult(__cdecl *Clear)(uint32_t all);
    BlueEntityResult(__cdecl *Box)(const float *, const float *, const float *, const float *, uint32_t,
                                   uint32_t, float);
};
