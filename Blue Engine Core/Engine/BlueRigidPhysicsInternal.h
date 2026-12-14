// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once
#include "BlueEngineAPI.h"
// Engine 私有缓存入口，不属于模块间 ABI。
// Engine-private map cache entry, outside the module ABI.
bool BlueRigidInstallWorld(const BlueWorldMeshData *mesh);
void BlueRigidClearWorld();
