// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once
#include "BlueEntityAPI.h"
enum BlueClearFlags : uint32_t
{
    BlueClearColor = 1,
    BlueClearDepth = 2,
    BlueClearStencil = 4
};
struct BlueRenderContextState
{
    uint32_t size, references, depth, width, height, renderDataReferences;
    int32_t x, y, viewportWidth, viewportHeight;
    float tone[3], goalTone[3];
    uint8_t clear[4];
    uint64_t material=0;
};
struct BlueRenderContextAPI
{
    uint32_t size, version;
    BlueEntityResult(__cdecl *Create)(uint64_t *);
    BlueEntityResult(__cdecl *Destroy)(uint64_t);
    BlueEntityResult(__cdecl *Reference)(uint64_t, int32_t, uint32_t *);
    BlueEntityResult(__cdecl *Read)(uint64_t, BlueRenderContextState *);
    BlueEntityResult(__cdecl *Scope)(uint64_t, uint32_t);
    // Viewport operations: 0 set, 1 push, 2 pop, 3 reset to actual backbuffer.
    BlueEntityResult(__cdecl *Viewport)(uint64_t, uint32_t, int32_t, int32_t, int32_t, int32_t);
    // Tone operations: 0 reset, 1 goal, 2 enable interpolation, 3 set linear RGB.
    BlueEntityResult(__cdecl *Tone)(uint64_t, uint32_t, const float *);
    BlueEntityResult(__cdecl *ClearColor)(uint64_t, const uint8_t *);
    BlueEntityResult(__cdecl *Clear)(uint64_t, uint32_t);
    BlueEntityResult(__cdecl *Data)(uint64_t, uint32_t, void **);
    BlueEntityResult(__cdecl *UnlockData)(uint64_t, void *);
    BlueEntityResult(__cdecl *DataReference)(uint64_t, int32_t);
    BlueEntityResult(__cdecl *IsData)(uint64_t, const void *, uint32_t *);
    BlueEntityResult(__cdecl *Bind)(uint64_t,uint64_t material);
    // 0 create, 1 destroy, 2 begin, 3 end, 4 read pixels, 5 reset.
    BlueEntityResult(__cdecl *Query)(uint64_t,uint32_t,uint64_t*,int32_t*);
};
// 内部渲染接点：状态会被实际 BSP 绘制和 backbuffer 清理消费。
// Internal renderer integration: actual BSP draws and backbuffer clears consume this state.
void BlueReadRenderTone(float *);
bool BlueTakeRenderClear(uint32_t *, uint8_t *);
bool BlueReadRenderViewport(int32_t *, int32_t *, int32_t *, int32_t *);
