// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once
#include "BlueModelAssetAPI.h"
#include "BlueWorldRenderAPI.h"

// 通用蒙皮模型渲染，不携带 MDL、SDK renderable 或游戏虚函数表。
// Generic skinned rendering; no MDL files, SDK renderables or game vtables cross this ABI.
struct BlueModelRenderDefinition
{
    uint32_t size;
    const BlueModelDefinition *geometry;
    const BlueWorldRenderTexture *textures;
    uint32_t textureCount;
    const BlueWorldRenderMaterial *materials;
    uint32_t materialCount;
    const uint32_t *materialMap;
    uint32_t materialMapCount;
};
struct BlueModelRenderPose
{
    uint32_t size;
    uint64_t resource, instance;
    float transform[12];
    const float *bones;
    uint32_t boneCount;
    int32_t skin, body;
    uint32_t viewModel;
    float viewModelFov, color[4];
};
struct BlueModelRenderStatus
{
    uint32_t size, resources, instances, submitted, viewModels;
    uint64_t renderedFrames;
};
struct BlueModelRenderAPI
{
    uint32_t size, version;
    uint32_t(__cdecl *Create)(const BlueModelRenderDefinition *, uint64_t *);
    uint32_t(__cdecl *Begin)();
    uint32_t(__cdecl *Submit)(const BlueModelRenderPose *);
    void(__cdecl *Clear)();
    uint32_t(__cdecl *Read)(BlueModelRenderStatus *);
};
using BlueModelRenderGetAPIFn = const BlueModelRenderAPI *(__cdecl *)(uint32_t, uint32_t);
