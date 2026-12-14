// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once
#include "BlueClientSceneAPI.h"

// 渲染线程只复制当前有效灯光；SDK 的可写对象始终留在 Bridge。
// The renderer copies live numeric lights; writable SDK objects remain in
// Bridge.
uint32_t BlueGatherSceneLights(bool models, const float *mins,
                               const float *maxs, BlueClientLight *output,
                               uint32_t capacity);
void BlueResetSceneLights();
