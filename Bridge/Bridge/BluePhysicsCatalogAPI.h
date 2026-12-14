// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once
#include "BlueEntityAPI.h"

// 通用接触材质、碰撞规则及盒形几何；边界不包含 SDK/Jolt 类。
// Generic contact materials, collision rules and box geometry; no SDK/Jolt classes cross this boundary.
struct BlueContactMaterial
{
    uint32_t size;
    float physics[5];
    float audio[6];
    float speedFactor, jumpFactor;
    uint32_t gameMaterial, climbable;
    uint16_t sounds[10];
    char name[128];
};
struct BlueContactMaterialInput
{
    BlueContactMaterial value;
    const char *sounds[10];
};
struct BlueBoxGeometry
{
    uint32_t size;
    float mins[3], maxs[3];
    float massCenter[3];
    float projectedAreas[3];
    float volume, area;
    uint32_t gameData;
};
struct BluePhysicsCatalogAPI
{
    uint32_t size, version;
    BlueEntityResult(__cdecl *Start)(uint64_t *);
    BlueEntityResult(__cdecl *Stop)(uint64_t);
    BlueEntityResult(__cdecl *CommitSurfaces)(const char *, const BlueContactMaterialInput *, uint32_t);
    BlueEntityResult(__cdecl *SurfaceCount)(uint32_t *);
    BlueEntityResult(__cdecl *FindSurface)(const char *, int32_t *);
    BlueEntityResult(__cdecl *ReadSurface)(int32_t, BlueContactMaterial *);
    BlueEntityResult(__cdecl *SoundName)(uint32_t, char *, uint32_t, uint32_t *);
    BlueEntityResult(__cdecl *WorldMaterials)(const int32_t *, uint32_t);
    BlueEntityResult(__cdecl *CreateRelations)(uint64_t *);
    BlueEntityResult(__cdecl *DestroyRelations)(uint64_t);
    BlueEntityResult(__cdecl *Pair)(uint64_t, uint64_t, uint64_t, int32_t, uint32_t *);
    BlueEntityResult(__cdecl *RemoveObject)(uint64_t, uint64_t);
    BlueEntityResult(__cdecl *Partners)(uint64_t, uint64_t, uint64_t *, uint32_t, uint32_t *);
    BlueEntityResult(__cdecl *CreateRules)(uint32_t, uint64_t *);
    BlueEntityResult(__cdecl *DestroyRules)(uint64_t);
    BlueEntityResult(__cdecl *Rule)(uint64_t, uint32_t, uint32_t, int32_t, uint32_t *);
    BlueEntityResult(__cdecl *CreateBox)(const float *, const float *, uint64_t *);
    BlueEntityResult(__cdecl *ReadBox)(uint64_t, BlueBoxGeometry *);
    BlueEntityResult(__cdecl *UpdateBox)(uint64_t, const float *, const float *, uint32_t);
    BlueEntityResult(__cdecl *DestroyBox)(uint64_t);
};
