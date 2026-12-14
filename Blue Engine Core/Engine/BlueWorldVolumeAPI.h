// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once

#include "BlueEntityAPI.h"

struct BlueVolumePlane
{
    float normal[3];
    float distance;
};

struct BlueWorldVolume
{
    uint32_t id;
    uint32_t firstPlane;
    uint32_t planeCount;
};

struct BlueWorldVolumeAPI
{
    uint32_t size;
    uint32_t version;

    // 同步复制全部输入，成功后替换旧数据。
    // Copy inputs synchronously; commit only after validation succeeds.
    BlueEntityResult(__cdecl* Replace)(
        const BlueVolumePlane* planes,
        uint32_t planeCount,
        const BlueWorldVolume* volumes,
        uint32_t volumeCount);

    BlueEntityResult(__cdecl* Clear)();

    // 返回包含该点的全部体积编号。
    // tolerance 是归一化平面下的世界距离容差，必须非负。
    // Return IDs of volumes containing the point.
    BlueEntityResult(__cdecl* QueryPoint)(
        const float* position,
        float tolerance,
        uint32_t* ids,
        uint32_t capacity,
        uint32_t* count);
};

using BlueWorldVolumeGetAPIFn =
const BlueWorldVolumeAPI* (__cdecl*)(
    uint32_t version,
    uint32_t size);