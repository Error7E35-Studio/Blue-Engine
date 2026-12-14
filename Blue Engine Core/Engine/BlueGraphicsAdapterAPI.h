// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once
#include "BlueEntityAPI.h"
struct BlueGraphicsAdapterInfo
{
    uint32_t size, available, vendor, device, subsystem, revision;
    uint64_t driverVersion;
    char description[256];
};
struct BlueGraphicsMode
{
    int32_t width, height, refresh, bits;
};
// 公开的是当前 bgfx 实例可用的逻辑适配器；未实现的 GPU 切换不伪装为可选设备。
// Expose the current bgfx instance's logical adapter; unsupported GPU switching is not advertised.
struct BlueGraphicsAdapterAPI
{
    uint32_t size, version;
    BlueEntityResult(__cdecl *Current)(BlueGraphicsAdapterInfo *);
    BlueEntityResult(__cdecl *Modes)(BlueGraphicsMode *, uint32_t, uint32_t *);
    BlueEntityResult(__cdecl *Desktop)(BlueGraphicsMode *);
};
