// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once

#include <cstdint>

enum class BluePhysicsQueryResult : uint32_t
{
    Ok = 0,
    InvalidArgument = 1,
    NotReady = 2,
    Busy = 3,
    Failed = 4
};

struct BlueWorldRay
{
    uint32_t size;
    float start[3];
    float end[3];
};

struct BlueWorldRayHit
{
    uint32_t size;
    uint32_t hit;

    float fraction;
    float position[3];
    float normal[3];
};

using BlueTraceWorldRayFn =
BluePhysicsQueryResult(__cdecl*)(
    const BlueWorldRay* ray,
    BlueWorldRayHit* output);

struct BlueWorldBoxCast
{
    uint32_t size;

    float start[3];
    float end[3];
    float halfExtents[3];
};

enum BlueWorldBoxHitFlags : uint32_t
{
    BLUE_BOX_HAS_NORMAL = 1u << 0,
    BLUE_BOX_INITIAL_PENETRATION = 1u << 1
};

struct BlueWorldBoxHit
{
    uint32_t size;
    uint32_t hit;
    uint32_t flags;

    float fraction;

    // 命中时盒体中心，不是表面接触点。
    // Box center at impact, not a surface contact point.
    float center[3];
    float normal[3];

    float penetrationDepth;
};

using BlueTraceWorldBoxFn =
BluePhysicsQueryResult(__cdecl*)(
    const BlueWorldBoxCast* query,
    BlueWorldBoxHit* output);

struct BlueWorldBoxOverlap
{
    uint32_t size;

    float center[3];
    float halfExtents[3];

    // 超过该深度才设置 penetrating。
    // Penetrating requires depth greater than this threshold.
    float penetrationThreshold;
};

struct BlueWorldBoxOverlapHit
{
    uint32_t size;

    uint32_t contact;
    uint32_t penetrating;

    // 使用已有 BLUE_BOX_HAS_NORMAL。
    // Uses BLUE_BOX_HAS_NORMAL when a normal is available.
    uint32_t flags;

    float normal[3];
    float penetrationDepth;
};

using BlueOverlapWorldBoxFn =
BluePhysicsQueryResult(__cdecl*)(
    const BlueWorldBoxOverlap* query,
    BlueWorldBoxOverlapHit* output);

struct BlueWorldPointQuery
{
    uint32_t size;
    float position[3];
};

enum BlueWorldPointFlags : uint32_t
{
    // 当前静态世界是 BSP 三角网格，尚未验证闭合及内部语义。
    // The BSP triangle mesh has unverified volume semantics.
    BLUE_POINT_UNVERIFIED_MESH_VOLUME = 1u << 0
};

struct BlueWorldPointHit
{
    uint32_t size;

    // Jolt 的原始命中结果，不直接表示 Source CONTENTS_SOLID。
    // Raw Jolt result, not Source CONTENTS_SOLID.
    uint32_t hit;
    uint32_t flags;
};

using BlueQueryWorldPointFn =
BluePhysicsQueryResult(__cdecl*)(
    const BlueWorldPointQuery* query,
    BlueWorldPointHit* output);