// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once
#include "BlueEntityAPI.h"
#include <cstdint>

// 原生材质记录不包含 Source、KeyValues 或渲染后端对象。
// Native material records contain no Source, KeyValues or backend objects.
struct BlueMaterialProperty
{
    const char *name;
    const char *value;
};
struct BlueMaterialDescription
{
    uint32_t size;
    const char *name;
    const char *group;
    const char *program;
    const BlueMaterialProperty *properties;
    uint32_t propertyCount;
    uint32_t error;
};
struct BlueMaterialInfo
{
    uint32_t size;
    uint64_t handle;
    int32_t references;
    uint32_t error;
    uint32_t revision;
    uint32_t flags;
    float alpha;
    float color[3];
    char name[260];
    char group[128];
    char program[128];
};
struct BlueRenderDeviceInfo
{
    uint32_t size;
    uint32_t ready;
    uint32_t backend;
    uint32_t width, height;
    uint32_t textureLimit;
    uint32_t samplerLimit;
    uint32_t colorAttachments;
    uint32_t vertexStreams;
    uint32_t homogeneousDepth;
    uint32_t texture3D;
    uint32_t textureBlit;
    uint32_t textureReadback;
    uint32_t bc1, bc3, bc5;
    uint32_t srgb;
    uint32_t depthTexture;
    uint32_t vertexTexture;
    uint32_t maxAnisotropy;
    char name[64];
};
struct BlueMaterialCatalogAPI
{
    uint32_t size, version;
    BlueEntityResult(__cdecl *Create)(const BlueMaterialDescription *, uint64_t *);
    BlueEntityResult(__cdecl *Find)(const char *, uint64_t *);
    BlueEntityResult(__cdecl *Read)(uint64_t, BlueMaterialInfo *);
    BlueEntityResult(__cdecl *Property)(uint64_t, const char *, char *, uint32_t, uint32_t *);
    BlueEntityResult(__cdecl *SetProperty)(uint64_t, const char *, const char *);
    BlueEntityResult(__cdecl *Reference)(uint64_t, int32_t);
    BlueEntityResult(__cdecl *State)(uint64_t, uint32_t, float, const float *);
    BlueEntityResult(__cdecl *Device)(BlueRenderDeviceInfo *);
    BlueEntityResult(__cdecl *Erase)(uint64_t);
    BlueEntityResult(__cdecl *Program)(uint64_t, const char *);
};
