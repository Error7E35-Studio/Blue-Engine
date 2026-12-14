// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once
#include "BlueEntityAPI.h"
// API 后端与 Feature Level 是独立字段，不使用 Source 的旧 shader 兼容等级代替。
// API backend and Feature Level are separate; legacy Source shader levels are not hardware capabilities.
struct BlueGraphicsDeviceInfo
{
    uint32_t size, backend, deviceFeatureLevel, adapterFeatureLevel;
};
struct BlueGraphicsDeviceAPI
{
    uint32_t size, version;
    BlueEntityResult(__cdecl* Read)(BlueGraphicsDeviceInfo*);
};
