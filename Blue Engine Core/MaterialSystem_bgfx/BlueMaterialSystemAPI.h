// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once
#include <stdint.h>
#include "../Engine/BlueMaterialCatalogAPI.h"

struct BlueMaterialSystemHost
{
    uint32_t size, version;
    uint32_t (__cdecl *IsLoading)();
};
struct BlueMaterialMesh
{
    uint32_t size, vertexCount, indexCount;
    const void* vertices; // Blue BspMeshVertex: position float[3], RGBA uint8[4].
    const uint32_t* indices;
};
struct BlueMaterialSystemAPI
{
    uint32_t size, version;
    uint32_t (__cdecl *Configure)(const BlueMaterialSystemHost*);
    uint32_t (__cdecl *Initialize)(uint32_t backend, void* window, uint32_t width, uint32_t height);
    void (__cdecl *Shutdown)();
    void (__cdecl *Resize)(uint32_t width, uint32_t height);
    uint32_t (__cdecl *VideoSampleMask)();
    uint32_t (__cdecl *ApplyVideoSettings)(uint32_t width,uint32_t height,uint32_t vsync,uint32_t samples);
    void (__cdecl *BeginFrame)();
    void (__cdecl *SetCameraMatrices)(const float*,const float*);
    void (__cdecl *DrawDebugWorld)();
    void (__cdecl *DrawMesh)(const BlueMaterialMesh*);
    void (__cdecl *EndFrame)();
    BlueEntityResult (__cdecl *Device)(BlueRenderDeviceInfo*);
    const void* (__cdecl *Query)(const char* name,uint32_t version,uint32_t size);
    void (__cdecl *Reset)(uint32_t flags);
};
using BlueMaterialSystemGetAPIFn = const BlueMaterialSystemAPI* (__cdecl *)(uint32_t,uint32_t);
