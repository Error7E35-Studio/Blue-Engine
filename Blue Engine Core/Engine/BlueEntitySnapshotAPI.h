// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once

#include "BlueEntityTransformAPI.h"

enum BlueEntitySnapshotFlags : uint32_t
{
    BLUE_ENTITY_HAS_TRANSFORM = 1u << 0
};

struct BlueEntitySnapshot
{
    uint32_t size;
    uint32_t flags;

    BlueEntityHandle entity;
    BlueEntityTransform transform;
};

struct BlueEntitySnapshotAPI
{
    uint32_t size;
    uint32_t version;

    // records=nullptr 且 capacity=0：仅查询所需记录数量。
    // 容量不足时不写 records，count 返回所需容量。
    // nullptr/zero queries capacity; insufficient capacity writes no records.
    BlueEntityResult(__cdecl* Copy)(
        BlueEntitySnapshot* records,
        uint32_t capacity,
        uint32_t* count);
};

using BlueEntitySnapshotGetAPIFn =
const BlueEntitySnapshotAPI* (__cdecl*)(
    uint32_t version,
    uint32_t size);