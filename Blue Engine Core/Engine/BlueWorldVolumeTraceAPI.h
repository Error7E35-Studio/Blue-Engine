// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once

#include "BlueWorldVolumeAPI.h"

struct BlueVolumeCast
{
    uint32_t size;

    float start[3];
    float end[3];
    float halfExtents[3];
};

enum BlueVolumeIntervalFlags : uint32_t
{
    BLUE_VOLUME_START_CONTAINED = 1u << 0,
    BLUE_VOLUME_START_STRICTLY_INSIDE = 1u << 1,
    BLUE_VOLUME_HAS_ENTRY_NORMAL = 1u << 2
};

struct BlueVolumeInterval
{
    uint32_t size;
    uint32_t volumeId;
    uint32_t flags;

    float enterFraction;
    float exitFraction;
    float entryNormal[3];
    // 原始平面的距离，不包含运动盒体的扩张距离。
    // Original plane distance before hull expansion.
    float entryPlaneDistance;
};

struct BlueWorldVolumeTraceAPI
{
    uint32_t size;
    uint32_t version;

    // nullptr/zero 查询数量；容量不足时不写 output。
    // nullptr/zero queries capacity; insufficient capacity writes no records.
    BlueEntityResult(__cdecl* Cast)(
        const BlueVolumeCast* query,
        BlueVolumeInterval* output,
        uint32_t capacity,
        uint32_t* count);
};

using BlueWorldVolumeTraceGetAPIFn =
const BlueWorldVolumeTraceAPI* (__cdecl*)(
    uint32_t version,
    uint32_t size);