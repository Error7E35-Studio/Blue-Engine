// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once

#include "BlueEntityAPI.h"

struct BlueRayQuery
{
    uint32_t size;

    float start[3];
    float end[3];

    BlueEntityHandle ignoreEntity;
};

enum BlueRayCandidateFlags : uint32_t
{
    BLUE_RAY_START_INSIDE_BOUNDS = 1u << 0
};

struct BlueRayCandidate
{
    uint32_t size;
    uint32_t flags;

    BlueEntityHandle entity;

    // 线段参数，范围为 [0, 1]。
    // Segment fractions in [0, 1].
    float enterFraction;
    float exitFraction;
};

struct BlueRayQueryAPI
{
    uint32_t size;
    uint32_t version;

    // output=nullptr、capacity=0：查询所需数量。
    // 容量不足时不写 output。
    // nullptr/zero queries capacity; insufficient capacity writes no records.
    BlueEntityResult(__cdecl* QueryCandidates)(
        const BlueRayQuery* query,
        BlueRayCandidate* output,
        uint32_t capacity,
        uint32_t* count);
};

using BlueRayQueryGetAPIFn =
const BlueRayQueryAPI* (__cdecl*)(
    uint32_t version,
    uint32_t size);