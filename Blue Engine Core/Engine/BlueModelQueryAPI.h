// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once
#include "BlueModelAssetAPI.h"

// 格式无关的模型查询和缓存描述；SDK 结构只作为不透明适配载荷保存。
// Format-neutral metadata/cache operations. SDK images are opaque payloads only.
enum BlueModelKind : uint32_t
{
    BLUE_MODEL_MESH = 1,
    BLUE_MODEL_BRUSH = 2,
    BLUE_MODEL_BILLBOARD = 3
};
enum BlueModelFlags : uint32_t
{
    BLUE_MODEL_TRANSLUCENT = 1,
    BLUE_MODEL_TWO_PASS = 2,
    BLUE_MODEL_PROXY = 4,
    BLUE_MODEL_VERTEX_LIT = 8,
    BLUE_MODEL_FRAMEBUFFER = 16,
    BLUE_MODEL_MATERIAL_UNCLASSIFIED = 32
};
enum BlueModelPart : uint32_t
{
    BLUE_MODEL_TEXT = 0,
    BLUE_MODEL_ADAPTER_IMAGE = 1,
    BLUE_MODEL_VERTEX_IMAGE = 2,
    BLUE_MODEL_STREAM_IMAGE = 3,
    BLUE_MODEL_PLANES = 4,
    BLUE_MODEL_AUTOPLAY = 5
};
struct BlueModelPlane
{
    float normal[3], distance, origin[3];
};
struct BlueModelDetails
{
    uint32_t size, kind, frames, width, height, collisionBits, flags;
    float illumination[3];
    const char *text;
    const BlueModelPlane *planes;
    uint32_t planeCount;
    const uint16_t *autoplay;
    uint32_t autoplayCount;
    const uint8_t *adapterImage;
    uint32_t adapterBytes;
    const uint8_t *vertexImage;
    uint32_t vertexBytes;
    const uint8_t *streamImage;
    uint32_t streamBytes;
};
struct BlueModelQueryInfo
{
    uint32_t size, resource, kind, frames, width, height, collisionBits, flags;
    uint32_t references, locks, dynamic;
    float radius, illumination[3];
    BlueModelInfo asset;
};
struct BlueModelCacheStatus
{
    uint32_t size, frameDepth, unlockCounter, resources;
    uint64_t bytes;
};
struct BlueModelQueryAPI
{
    uint32_t size, version;
    // 原子导入几何与描述；不会留下只成功导入一半的预缓存项。
    // Import geometry/details atomically, without half-published precache entries.
    BlueEntityResult(__cdecl *Add)(BlueModelCatalog, const BlueModelDefinition *, const BlueModelDetails *,
                                   uint32_t *);
    BlueEntityResult(__cdecl *Acquire)(BlueModelCatalog, uint32_t model, uint32_t *resource);
    BlueEntityResult(__cdecl *Info)(uint32_t resource, BlueModelQueryInfo *);
    // 容量单位是字节；短缓冲区不部分写入。 / Capacities/counts are bytes; no partial writes.
    BlueEntityResult(__cdecl *Read)(uint32_t resource, uint32_t part, void *, uint32_t capacity,
                                    uint32_t *bytes);
    BlueEntityResult(__cdecl *Reference)(uint32_t resource, int32_t delta, uint32_t *count);
    BlueEntityResult(__cdecl *Lock)(uint32_t resource, int32_t delta, uint32_t *count);
    BlueEntityResult(__cdecl *Dynamic)(uint32_t resource, uint32_t enabled);
    // action: 0 begin,1 end,2 query,3 mark frame。状态由 Engine 持有。
    // 4/5 are lightweight begin/end: only frameDepth/unlockCounter are returned; action 2 queries totals.
    // 4/5 为轻量开始/结束，仅返回嵌套深度和解锁序号；2 才查询资源统计。
    // Engine owns nested frame protection and the unlock generation.
    BlueEntityResult(__cdecl *Frame)(uint32_t action, BlueModelCacheStatus *);
    BlueEntityResult(__cdecl *FindDynamic)(const char *name, uint32_t *resource);
};
using BlueModelQueryGetAPIFn = const BlueModelQueryAPI *(__cdecl *)(uint32_t, uint32_t);
