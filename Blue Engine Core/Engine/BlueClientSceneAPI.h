// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once
// 场景控制是 Blue 状态，不持有 SDK renderable/material 指针。
// Scene controls are Blue state and never retain SDK renderable/material pointers.
#include "BlueEntityAPI.h"
struct BlueClientSceneState
{
    uint32_t size, depth, instances, suppressLighting;
    float blend, color[3];
    float maxOccludeeArea, minOccluderArea;
    float levelFadeMin, levelFadeMax, viewFadeMin, viewFadeMax;
};
struct BlueClientLight
{
    uint32_t size, slot, kind, flags;
    int32_t key;
    float position[3], color[3], direction[3], radius, die, decay, innerAngle, outerAngle;
};
struct BlueClientSceneAPI
{
    uint32_t size, version;
    BlueEntityResult(__cdecl *Read)(BlueClientSceneState *);
    BlueEntityResult(__cdecl *Blend)(float);
    BlueEntityResult(__cdecl *Color)(const float *);
    BlueEntityResult(__cdecl *Scope)(uint32_t begin);
    BlueEntityResult(__cdecl *Lighting)(uint32_t suppress);
    BlueEntityResult(__cdecl *Instance)(uint32_t *);
    BlueEntityResult(__cdecl *Release)(uint32_t);
    BlueEntityResult(__cdecl *Alive)(uint32_t, uint32_t *);
    BlueEntityResult(__cdecl *AllocateLight)(int32_t, uint32_t, float, uint32_t *);
    BlueEntityResult(__cdecl *WriteLight)(const BlueClientLight *);
    BlueEntityResult(__cdecl *ReadLight)(uint32_t, BlueClientLight *);
    BlueEntityResult(__cdecl *AdvanceLights)(float);
    // Policy: 0 occlusion thresholds; 1 level fade; 2 view fade (screen pixels).
    // 策略：0 遮挡面积阈值；1 关卡淡出；2 当前视图淡出（屏幕像素）。
    BlueEntityResult(__cdecl *Policy)(uint32_t, float, float);
    BlueEntityResult(__cdecl *ScreenFade)(uint32_t, const float *view, const float *viewProjection,
        uint32_t width, const float *center, float radius, float scale, uint8_t *alpha);
    // Read/write raw area and portal masks; format decoding stays in the adapter.
    // 读写纯字节区域/门户掩码，格式解码留在适配层。
    BlueEntityResult(__cdecl *AreaState)(uint32_t write, uint8_t *areas, uint32_t areaBytes,
        uint8_t *portals, uint32_t portalBytes);
    BlueEntityResult(__cdecl *AreasVisible)(const uint32_t *areas,uint32_t count,uint32_t *visible);
};
void BlueReadSceneModulation(float *color, float *alpha);
void BlueSampleSceneLights(const float *position, float *color);
