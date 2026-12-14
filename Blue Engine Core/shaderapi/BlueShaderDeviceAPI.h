// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once
#include <stdint.h>
#include "../Engine/BlueGraphicsAdapterAPI.h"
#include "../Engine/BlueGraphicsDeviceAPI.h"

// Private MaterialSystem/bgfx device boundary. Engine and Bridge never use
// the opaque renderer context or bgfx initialization payload.
struct BlueShaderDeviceAPI
{
    uint32_t size, version, backend, bgfxVersion, initBytes;
    uint32_t (__cdecl *Supported)();
    void* (__cdecl *Create)(const void* initialization, uint32_t bytes);
    void (__cdecl *Destroy)();
    uint32_t (__cdecl *Prepare)(void* initialization, uint32_t bytes);
    void (__cdecl *AfterInitialize)();
    void (__cdecl *BeforeShutdown)();
    void (__cdecl *Release)();
    uint32_t (__cdecl *VideoSampleMask)();
    BlueEntityResult (__cdecl *ReadAdapter)(BlueGraphicsAdapterInfo*);
    BlueEntityResult (__cdecl *ReadGraphicsDevice)(BlueGraphicsDeviceInfo*);
};
using BlueShaderDeviceGetAPIFn = const BlueShaderDeviceAPI* (__cdecl *)(uint32_t, uint32_t);
