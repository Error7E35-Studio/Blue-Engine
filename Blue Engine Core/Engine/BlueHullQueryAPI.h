// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once

#include "BlueEntityAPI.h"

struct BlueHullQuery
{
    uint32_t size;

    // Blue 世界坐标中的盒体中心。
    // Box center in Blue world coordinates.
    float start[3];
    float end[3];

    // 世界轴对齐盒体半尺寸，必须非负。
    // Non-negative half extents of a world-axis-aligned box.
    float halfExtents[3];

    BlueEntityHandle ignoreEntity;
};

enum BlueHullCandidateFlags : uint32_t
{
    BLUE_HULL_START_OVERLAPPING_BOUNDS = 1u << 0
};

struct BlueHullCandidate
{
    uint32_t size;
    uint32_t flags;

    BlueEntityHandle entity;

    float enterFraction;
    float exitFraction;
};

struct BlueHullQueryAPI
{
    uint32_t size;
    uint32_t version;

    // nullptr/zero 查询数量；容量不足时不写 output。
    // nullptr/zero queries capacity; insufficient capacity writes no records.
    BlueEntityResult(__cdecl* QueryCandidates)(
        const BlueHullQuery* query,
        BlueHullCandidate* output,
        uint32_t capacity,
        uint32_t* count);
};

using BlueHullQueryGetAPIFn =
const BlueHullQueryAPI* (__cdecl*)(
    uint32_t version,
    uint32_t size);