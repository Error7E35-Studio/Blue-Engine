// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once
#include "BlueLifecycleAPI.h"
enum BlueClientToolOptions : uint32_t
{
    BlueToolViewport = 1,
    BlueToolCamera = 2,
    BlueToolAudio = 4,
    BlueToolThirdPerson = 8
};
struct BlueClientToolState
{
    uint32_t size, options;
    uint64_t lifecycle, entity;
    int32_t x, y, width, height;
    float origin[3], angles[3], fov;
    float audioOrigin[3], audioAngles[3];
    uint32_t underwater, paintMode;
};
// 宿主/编辑器可通过生命周期通道订阅事件；默认没有工具，也不覆盖游戏视图。
// Hosts/editors subscribe through the lifecycle channel; no tools or view override exist by default.
struct BlueClientToolsAPI
{
    uint32_t size, version;
    BlueEntityResult(__cdecl *Create)(uint64_t *);
    BlueEntityResult(__cdecl *Destroy)(uint64_t);
    BlueEntityResult(__cdecl *Read)(uint64_t, BlueClientToolState *);
    BlueEntityResult(__cdecl *Configure)(uint64_t, const BlueClientToolState *);
    BlueEntityResult(__cdecl *Message)(uint64_t, uint64_t, const char *);
    BlueEntityResult(__cdecl *PaintMode)(uint64_t, uint32_t);
};
