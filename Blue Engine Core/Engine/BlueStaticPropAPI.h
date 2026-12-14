// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once

#include "BlueEntityAPI.h"
#include <cstdint>

// 静态场景使用 Blue 坐标和普通数据；Source 文件及 SDK 对象留在 Bridge。
// Static scenes use Blue coordinates and plain data; SDK objects stay in Bridge.
using BlueStaticScene = uint64_t;

struct BlueStaticVertex
{
    float position[3];
};

struct BlueStaticHull
{
    uint32_t firstVertex;
    uint32_t vertexCount;
    // 索引引用共享顶点数组的绝对编号，不是凸体内的局部编号。
    // Triangle indices are absolute offsets into the shared vertex array.
    uint32_t firstIndex;
    uint32_t indexCount;
};

struct BlueStaticProp
{
    uint32_t size;
    uint32_t model;
    uint32_t solid;
    uint32_t flags;
    int32_t skin;
    uint32_t firstHull;
    uint32_t hullCount;
    uint32_t collisionBits;
    float localMins[3];
    float localMaxs[3];
    float localToWorld[12];
    float angles[3];
};

struct BlueStaticSceneDefinition
{
    uint32_t size;
    const BlueStaticProp* props;
    uint32_t propCount;
    const BlueStaticHull* hulls;
    uint32_t hullCount;
    const BlueStaticVertex* vertices;
    uint32_t vertexCount;
    const uint32_t* indices;
    uint32_t indexCount;
};

struct BlueStaticSceneStatus
{
    uint32_t size;
    uint32_t propCount;
    uint32_t hullCount;
    uint32_t vertexCount;
    uint32_t indexCount;
    uint32_t physicsReady;
};

struct BlueStaticBoxQuery
{
    uint32_t size;
    float center[3];
    // 三个半轴向量，长度就是该轴的半尺寸。
    // Three half-axis vectors; each length is its half extent.
    float halfAxes[9];
};

struct BlueStaticCast
{
    uint32_t size;
    uint32_t propIndex;
    uint32_t collisionMask;
    float start[3];
    float end[3];
    float halfExtents[3];
};

enum BlueStaticHitFlags : uint32_t
{
    BLUE_STATIC_START_SOLID = 1u << 0,
    BLUE_STATIC_ALL_SOLID = 1u << 1,
    BLUE_STATIC_HAS_NORMAL = 1u << 2
};

struct BlueStaticHit
{
    uint32_t size;
    uint32_t hit;
    uint32_t flags;
    float fraction;
    float exitFraction;
    float normal[3];
    float planeDistance;
};

struct BlueStaticPropAPI
{
    uint32_t size;
    uint32_t version;
    // 场景由创建线程串行调用；Import 同步复制数据，不保留调用方指针。
    // The creating thread owns the scene. Import copies all borrowed arrays.
    BlueEntityResult(__cdecl* Create)(BlueStaticScene* outScene);
    BlueEntityResult(__cdecl* Destroy)(BlueStaticScene scene);
    BlueEntityResult(__cdecl* Import)(BlueStaticScene scene, const BlueStaticSceneDefinition* definition);
    BlueEntityResult(__cdecl* Status)(BlueStaticScene scene, BlueStaticSceneStatus* outStatus);
    BlueEntityResult(__cdecl* ReadProp)(BlueStaticScene scene, uint32_t propIndex, BlueStaticProp* outProp);
    // 包围盒用于候选查询；Cast 使用每个实例的真实凸体做连续 SAT 检测。
    // Box queries enumerate bounds; Cast performs continuous convex SAT tests.
    BlueEntityResult(__cdecl* QueryBox)(BlueStaticScene scene, const BlueStaticBoxQuery* query,
        uint32_t* outPropIndices, uint32_t capacity, uint32_t* outCount);
    BlueEntityResult(__cdecl* Cast)(BlueStaticScene scene, const BlueStaticCast* query, BlueStaticHit* outHit);
    // 容量不足时只返回所需数量，不进行部分写入。
    // Short/count-only buffers report required counts without partial writes.
    BlueEntityResult(__cdecl* ReadCollision)(BlueStaticScene scene,
        BlueStaticVertex* outVertices, uint32_t vertexCapacity,
        uint32_t* outIndices, uint32_t indexCapacity,
        uint32_t* outVertexCount, uint32_t* outIndexCount);
    // 只有宿主确认 Jolt 已烘焙当前场景后才能设置为 1。
    // Set to 1 only after the host has actually cooked this scene into Jolt.
    BlueEntityResult(__cdecl* SetPhysicsReady)(BlueStaticScene scene, uint32_t ready);
    BlueEntityResult(__cdecl* Clear)(BlueStaticScene scene);
};

using BlueStaticPropGetAPIFn = const BlueStaticPropAPI*(__cdecl*)(uint32_t, uint32_t);
