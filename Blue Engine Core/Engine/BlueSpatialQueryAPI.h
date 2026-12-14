// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once

#include "BlueEntityBoundsAPI.h"

struct BlueEntityOverlap
{
    uint32_t size;
    uint32_t reserved;

    BlueEntityHandle entity;
    BlueEntityBounds worldBounds;
};

struct BlueSpatialQueryAPI
{
    uint32_t size;
    uint32_t version;

    // query 使用 Blue 世界坐标。
    // ignoreEntity=0 表示不排除实体。
    //
    // output=nullptr、capacity=0：查询所需数量。
    // 容量不足时不写 output，count 返回所需容量。
    //
    // Bounds are in Blue world coordinates.
    // nullptr/zero queries capacity; insufficient capacity writes no records.
    BlueEntityResult(__cdecl* QueryAABB)(
        const BlueEntityBounds* query,
        BlueEntityHandle ignoreEntity,
        BlueEntityOverlap* output,
        uint32_t capacity,
        uint32_t* count);
};

using BlueSpatialQueryGetAPIFn =
const BlueSpatialQueryAPI* (__cdecl*)(
    uint32_t version,
    uint32_t size);