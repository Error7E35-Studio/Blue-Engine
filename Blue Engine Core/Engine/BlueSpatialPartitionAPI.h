// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once

#include "BlueEntityBoundsAPI.h"

// Engine 自有空间索引。句柄和 userId 都是数值 ID，不传入外部 C++ 对象。
// Blue-owned spatial indexes; numeric IDs never expose foreign C++ objects.
using BluePartitionHandle = uint64_t;
using BluePartitionObject = uint64_t;
using BluePartitionHideToken = uint64_t;

enum class BluePartitionQueryKind : uint32_t
{
    Point = 0,
    Box = 1,
    Sphere = 2,
    SweptBox = 3,
    Bounds = 4 // exact min/max: start=mins, delta=maxs; avoids center/extent rounding
};

struct BluePartitionQuery
{
    uint32_t size;
    BluePartitionQueryKind kind;
    uint32_t lists;
    uint32_t includeHidden; // zero or one
    float start[3];
    float delta[3];
    float extents[3];       // nonnegative; used by Box and SweptBox
    float radius;           // nonnegative; used by Sphere
};

struct BluePartitionRecord
{
    BluePartitionObject object;
    uint64_t userId;
    uint64_t revision;       // changes after bounds/list/visibility updates
    uint32_t lists;
    uint32_t hiddenDepth;
    uint32_t hasBounds;
    uint32_t reserved;
    BlueEntityBounds bounds;
};

struct BluePartitionStats;
struct BlueSpatialPartitionAPI
{
    uint32_t size;
    uint32_t version;
    BlueEntityResult(__cdecl* Create)(BluePartitionHandle* output);
    BlueEntityResult(__cdecl* Destroy)(BluePartitionHandle partition);
    // A null bounds pointer creates an object excluded from geometry queries until Move.
    BlueEntityResult(__cdecl* CreateObject)(BluePartitionHandle, uint64_t userId,
        uint32_t lists, const BlueEntityBounds*, BluePartitionObject* output);
    BlueEntityResult(__cdecl* DestroyObject)(BluePartitionHandle, BluePartitionObject);
    BlueEntityResult(__cdecl* Move)(BluePartitionHandle, BluePartitionObject, const BlueEntityBounds*);
    // Remove first, then add; overlapping bits are present in the result.
    BlueEntityResult(__cdecl* ChangeLists)(BluePartitionHandle, BluePartitionObject,
        uint32_t remove, uint32_t add);
    BlueEntityResult(__cdecl* Hide)(BluePartitionHandle, BluePartitionObject, BluePartitionHideToken*);
    BlueEntityResult(__cdecl* Unhide)(BluePartitionHandle, BluePartitionHideToken);
    BlueEntityResult(__cdecl* Suppress)(BluePartitionHandle, uint32_t mask,
        uint32_t enabled, uint32_t* previousMask);
    BlueEntityResult(__cdecl* ReadObject)(BluePartitionHandle, BluePartitionObject, BluePartitionRecord*);
    // 快照查询；不在锁内调用外部回调。回调前可 ReadObject 核对 object/revision。
    // Snapshot only. Callers can revalidate object/revision before external callbacks.
    // nullptr/zero requests count; BufferTooSmall writes no records.
    BlueEntityResult(__cdecl* Query)(BluePartitionHandle, const BluePartitionQuery*,
        BluePartitionRecord* output, uint32_t capacity, uint32_t* count);
    // Version 2 additions. Revalidate candidates after external callbacks in Core.
    BlueEntityResult(__cdecl* MatchObject)(BluePartitionHandle, BluePartitionObject,
        const BluePartitionQuery*, BluePartitionRecord* output, uint32_t* match);
    BlueEntityResult(__cdecl* GetStats)(BluePartitionHandle, BluePartitionStats*);
    BlueEntityResult(__cdecl* WriteStats)(BluePartitionHandle, const char* utf8Filename);
};

struct BluePartitionStats
{
    uint32_t size;
    uint32_t suppressedLists;
    uint64_t objects;
    uint64_t boundedObjects;
    uint64_t hiddenObjects;
    uint64_t queryRequests;
    uint64_t matchRequests;
};

using BlueSpatialPartitionGetAPIFn = const BlueSpatialPartitionAPI* (__cdecl*)(uint32_t, uint32_t);
