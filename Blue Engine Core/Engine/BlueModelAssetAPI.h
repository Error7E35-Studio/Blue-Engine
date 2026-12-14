// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once
#include "BlueEntityBoundsAPI.h"

// 通用 CPU 模型数据。所有坐标已转换到 Blue，SDK/文件格式不跨此 ABI。
// Generic CPU assets in Blue coordinates; no SDK or file-format objects cross the ABI.
using BlueModelCatalog = uint64_t;
struct BlueModelBone
{
    char name[128];
    int32_t parent;
    float position[3];
    float rotation[4]; // x,y,z,w
    float inverseBind[12]; // row-major affine matrix
};
struct BlueModelVertex
{
    float position[3],normal[3],uv[2];
    float tangent[4]; // xyz tangent, w handedness; w=0 means absent
    uint32_t influenceCount;
    uint32_t bones[4];
    float weights[4];
};
struct BlueModelMesh
{
    uint32_t bodyPart,variant,bodyBase,materialSlot;
    uint32_t firstIndex,indexCount;
};
struct BlueModelHitbox
{
    char name[128];
    uint32_t set,bone;
    int32_t group;
    BlueEntityBounds bounds;
};
struct BlueModelMaterial { char name[256]; };
struct BlueModelDefinition
{
    uint32_t size;
    const char* name;
    BlueEntityBounds hullBounds,renderBounds;
    const BlueModelBone* bones; uint32_t boneCount;
    const BlueModelHitbox* hitboxes; uint32_t hitboxCount;
    const BlueModelVertex* vertices; uint32_t vertexCount;
    const uint32_t* indices; uint32_t indexCount;
    const BlueModelMesh* meshes; uint32_t meshCount;
    const BlueModelMaterial* materials; uint32_t materialCount;
    const uint32_t* skins; uint32_t skinFamilyCount,skinSlotCount;
};
struct BlueModelInfo
{
    uint32_t size,index;
    char name[1024];
    BlueEntityBounds hullBounds,renderBounds;
    uint32_t boneCount,hitboxCount,vertexCount,indexCount,meshCount,materialCount;
    uint32_t skinFamilyCount,skinSlotCount;
};
struct BlueModelAssetAPI
{
    uint32_t size,version;
    BlueEntityResult(__cdecl* Create)(BlueModelCatalog*);
    BlueEntityResult(__cdecl* Destroy)(BlueModelCatalog);
    // Atomically copies validated generic data. Model indices start at 1; 0 is invalid.
    BlueEntityResult(__cdecl* Add)(BlueModelCatalog,const BlueModelDefinition*,uint32_t* index);
    BlueEntityResult(__cdecl* Find)(BlueModelCatalog,const char*,uint32_t* index);
    BlueEntityResult(__cdecl* GetInfo)(BlueModelCatalog,uint32_t,BlueModelInfo*);
    // Count-only: nullptr/0. Short output writes no partial array.
    BlueEntityResult(__cdecl* ReadBones)(BlueModelCatalog,uint32_t,BlueModelBone*,uint32_t,uint32_t*);
    BlueEntityResult(__cdecl* ReadHitboxes)(BlueModelCatalog,uint32_t,BlueModelHitbox*,uint32_t,uint32_t*);
    BlueEntityResult(__cdecl* ReadVertices)(BlueModelCatalog,uint32_t,BlueModelVertex*,uint32_t,uint32_t*);
    BlueEntityResult(__cdecl* ReadIndices)(BlueModelCatalog,uint32_t,uint32_t*,uint32_t,uint32_t*);
    BlueEntityResult(__cdecl* ReadMeshes)(BlueModelCatalog,uint32_t,BlueModelMesh*,uint32_t,uint32_t*);
    BlueEntityResult(__cdecl* ReadMaterials)(BlueModelCatalog,uint32_t,BlueModelMaterial*,uint32_t,uint32_t*);
    BlueEntityResult(__cdecl* ReadSkins)(BlueModelCatalog,uint32_t,uint32_t*,uint32_t,uint32_t*);
};
using BlueModelAssetGetAPIFn = const BlueModelAssetAPI* (__cdecl*)(uint32_t,uint32_t);
