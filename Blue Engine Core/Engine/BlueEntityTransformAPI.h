// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once

#include "BlueEntityAPI.h"

// Blue 坐标中的世界变换。
// World transform in Blue coordinates.
struct BlueEntityTransform
{
    uint32_t size;

    float position[3];

    // 四元数顺序：x、y、z、w。
    // Quaternion order: x, y, z, w.
    float rotation[4];

    float scale[3];
};

struct BlueEntityTransformAPI
{
    uint32_t size;
    uint32_t version;

    BlueEntityResult(__cdecl* Set)(
        BlueEntityHandle entity,
        const BlueEntityTransform* transform);

    BlueEntityResult(__cdecl* Get)(
        BlueEntityHandle entity,
        BlueEntityTransform* transform);
};

using BlueEntityTransformGetAPIFn =
const BlueEntityTransformAPI* (__cdecl*)(
    uint32_t version,
    uint32_t size);