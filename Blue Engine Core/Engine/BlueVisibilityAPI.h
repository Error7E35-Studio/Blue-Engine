// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once

#include "BlueEntityBoundsAPI.h"

using BlueVisibilityHandle = uint64_t;

// 通用平面树数据，全部使用 Blue 世界坐标，不接受 BSP 文件或 SDK 对象。
// Generic plane-tree data in Blue coordinates; no file formats or SDK objects.
struct BlueVisibilityPlane { float normal[3]; float distance; };
struct BlueVisibilityNode
{
    uint32_t plane;
    int32_t children[2]; // nonnegative=node index; negative=-(leaf index+1)
};
struct BlueVisibilityLeaf
{
    int32_t cluster; // -1 means no visibility cluster
    uint32_t area;
    BlueEntityBounds bounds;
};
struct BlueVisibilityPortal
{
    uint32_t key;
    uint32_t areaA;
    uint32_t areaB;
    uint32_t plane; // input normal points from areaA to areaB
    uint32_t open;  // zero or one; all edges with the same key share state
};
struct BlueVisibilityWorldData
{
    uint32_t size;
    const BlueVisibilityPlane* planes;
    uint32_t planeCount;
    const BlueVisibilityNode* nodes;
    uint32_t nodeCount;
    const BlueVisibilityLeaf* leaves;
    uint32_t leafCount;
    int32_t root;
    uint32_t clusterCount;
    uint32_t areaCount;
    const BlueVisibilityPortal* portals;
    uint32_t portalCount;
    // Dense rows, ceil(clusterCount/8) bytes each. Decoder belongs to the loader.
    // nullptr/zero explicitly selects all-visible cluster rows.
    const uint8_t* visibility;
    uint64_t visibilityBytes;
};
struct BlueVisibilityBoxInfo
{
    uint32_t size;
    int32_t headNode; // subtree containing the entire box, same encoding as root
    uint32_t clusterCount;
    uint32_t areaCount;
    float center[3];
};
struct BlueVisibilityAPI
{
    uint32_t size;
    uint32_t version;
    // Copies all data; failure never publishes a handle.
    BlueEntityResult(__cdecl* Create)(const BlueVisibilityWorldData*, BlueVisibilityHandle*);
    BlueEntityResult(__cdecl* Destroy)(BlueVisibilityHandle);
    BlueEntityResult(__cdecl* GetPoint)(BlueVisibilityHandle, const float* position,
        int32_t* cluster, uint32_t* area);
    // cluster=-1 returns an all-visible row, with padding bits cleared.
    BlueEntityResult(__cdecl* GetPVS)(BlueVisibilityHandle, int32_t cluster,
        uint8_t* output, uint32_t capacity, uint32_t* count);
    BlueEntityResult(__cdecl* CheckPoint)(BlueVisibilityHandle, const float*,
        const uint8_t* pvs, uint32_t bytes, uint32_t* visible);
    BlueEntityResult(__cdecl* CheckBox)(BlueVisibilityHandle, const BlueEntityBounds*,
        const uint8_t* pvs, uint32_t bytes, uint32_t* visible);
    BlueEntityResult(__cdecl* CheckHeadnode)(BlueVisibilityHandle, int32_t node,
        const uint8_t* pvs, uint32_t bytes, uint32_t* visible);
    // OR all rows of clusters touched by the box into the existing buffer.
    BlueEntityResult(__cdecl* UnionBoxPVS)(BlueVisibilityHandle, const BlueEntityBounds*,
        uint8_t* pvs, uint32_t bytes);
    // No Source-specific limit on clusters or areas. nullptr/zero requests counts.
    // BufferTooSmall updates info counts but writes neither output array.
    BlueEntityResult(__cdecl* GetBoxInfo)(BlueVisibilityHandle, const BlueEntityBounds*,
        BlueVisibilityBoxInfo*, uint32_t* clusters, uint32_t clusterCapacity,
        uint32_t* areas, uint32_t areaCapacity);
    // Whole batch validation precedes changes. Repeated keys use the final value.
    BlueEntityResult(__cdecl* SetPortals)(BlueVisibilityHandle, const uint32_t* keys,
        const uint32_t* open, uint32_t count);
    BlueEntityResult(__cdecl* AreasConnected)(BlueVisibilityHandle, uint32_t, uint32_t, uint32_t* connected);
    BlueEntityResult(__cdecl* GetAreaBits)(BlueVisibilityHandle, uint32_t area,
        uint8_t* output, uint32_t capacity, uint32_t* count);
    BlueEntityResult(__cdecl* GetPortalPlane)(BlueVisibilityHandle, uint32_t key,
        uint32_t fromArea, BlueVisibilityPlane* output);
    BlueEntityResult(__cdecl* GetClusterBounds)(BlueVisibilityHandle,
        BlueEntityBounds* output, uint32_t capacity, uint32_t* count);
};
using BlueVisibilityGetAPIFn = const BlueVisibilityAPI* (__cdecl*)(uint32_t, uint32_t);
