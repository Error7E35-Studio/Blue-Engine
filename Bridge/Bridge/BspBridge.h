// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

// Blue Engine <-> BSP 桥接 API
//
// 职责:
//   - 读 .bsp 文件(Source SDK 2013 格式)
//   - 提取 worldspawn 的几何(只画不分析,collision / PVS / entity 留给 Source 引擎)
//   - 输出顶点和索引缓冲,让 Blue Engine 直接喂 bgfx
//
// 设计:
//   - 字段布局照抄 Source SDK 2013 (bspfile.h) — 不依赖 tier0/vstdlib
//   - 单文件 minimal loader,自己 fopen + fread + memcpy
//   - hash face 颜色:相邻 face 差异大,方便调试
//   - triangle fan 拆 triangle list(MVP 简化,顶点不共享)
//
// Boundary / 边界:
//   - This is a format adapter, not an Engine subsystem. Public signatures do
//     not expose Source SDK, tier0/vstdlib, STL, or renderer object types.
//     这是格式适配器，不是 Engine 子系统；公开签名不暴露 Source SDK、
//     tier0/vstdlib、STL 或渲染器对象。
//   - Collision, PVS, gameplay entities, prediction, and movement remain owned
//     by Source. Engine receives render geometry and optional spawn metadata only.
//     碰撞、PVS、游戏实体、预测和移动仍由 Source 负责；Engine 仅收到
//     渲染几何和可选出生点元数据。
//   - info_player_start is preferred. Historical info_player_strat is accepted
//     only as a compatibility fallback and is reported explicitly to the caller.
//     优先识别 info_player_start；历史拼写 info_player_strat 仅作兼容后备，
//     并通过字段明确告知调用者。本层不实例化玩家实体。
//
// 顶点格式必须与 BgfxRenderer::m_posColorLayout 完全一致:
//   pos    (float[3])        offset 0
//   color0 (uint8[4] RGBA)   offset 12
// total = 16 bytes/vertex

#pragma once
#include "BridgeExport.h"
#include <stdint.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

// Renderer-neutral bridge vertex. Its binary layout is also asserted against
// BlueWorldVertex at the Engine submission boundary.
// 渲染器无关的桥接顶点；在向 Engine 提交时还会与 BlueWorldVertex 做布局断言。
typedef struct BspVertex
{
    float    pos[3];
    uint8_t  color[4];   // R, G, B, A
} BspVertex;

// Borrowed snapshot of one mesh handle. Pointer fields refer to bridge-owned
// vectors: never free them, and never retain them after Bsp_Free/Bsp_FreeAll.
// mesh handle 的借用快照。指针指向 Bridge 内部 vector，不得 free，也不得在
// Bsp_Free/Bsp_FreeAll 之后继续持有。
typedef struct BspMeshSlice
{
    int             valid;          // 0 = 无效
    const BspVertex* vertices;       // null if vertexCount==0
    int             vertexCount;
    const uint32_t* indices;        // null if indexCount==0
    int             indexCount;

    float           worldspawnMins[3];
    float           worldspawnMaxs[3];
    int             numFaces;
    int             numFacesSkipped;

    // Optional spawn metadata, still in Source coordinates. Handedness conversion
    // belongs to BlueSourceBridge when it submits the packet to Engine.
    // 可选出生点元数据，此处仍是 Source 坐标。向 Engine 提交时的手性转换
    // 属于 BlueSourceBridge，而不属于该 BSP 解析 API。
    int             hasPlayerStart;
    int             playerStartUsedTypo;
    float           playerStartOrigin[3];
    float           playerStartAngles[3];
} BspMeshSlice;

// Load from a filesystem path. Returns a unique caller-owned handle >= 0, or -1.
// The caller must release every successful handle, including repeated paths.
// 从文件系统路径加载。成功返回调用者拥有的唯一 handle(>=0)，失败返回 -1。
// 每个成功 handle 都必须释放，包括同路径的重复加载。
BLUE_BRIDGE_API int  Bsp_Load(const char* bspPath);

// Load from content-system memory (for example bytes extracted from a VPK).
// data and debugName are borrowed only for this call; parsed cache data is owned
// by the returned handle. / 从内容系统内存加载（如 VPK 中的字节）。
// data/debugName 仅在调用期间借用，解析缓存归返回的 handle 管理。
BLUE_BRIDGE_API int  Bsp_LoadMemory(const void* data, size_t size, const char* debugName);

// Obtain a borrowed mesh view: 0 on success, -1 for invalid arguments/handle/cache.
// 获取借用 mesh 视图：成功返回 0，参数/handle/缓存无效时返回 -1。
BLUE_BRIDGE_API int  Bsp_GetMesh(int handle, BspMeshSlice* out);
// Release one handle and invalidate all borrowed views from it.
// 释放一个 handle，并使所有由它获得的借用视图失效。
BLUE_BRIDGE_API void Bsp_Free(int handle);

// Release all handles, normally during bridge/process teardown.
// 释放所有 handle，通常用于 Bridge/进程退出清理。
BLUE_BRIDGE_API void Bsp_FreeAll(void);

// 安装 BSP 静态世界 brush 体积。
// Install static world brush volumes.
BLUE_BRIDGE_API uint32_t __cdecl
BlueBridge_InstallWorldBrushVolumes(
    const void* bspBytes,
    size_t byteCount);

// 查询 Source 世界坐标处的 contents。
// Query contents at a Source world-space position.
BLUE_BRIDGE_API uint32_t __cdecl
BlueBridge_GetWorldPointContents(
    const float* sourcePosition,
    uint32_t* outputContents);

// 清理静态世界体积。
// Clear static world volumes.
BLUE_BRIDGE_API uint32_t __cdecl
BlueBridge_ClearWorldBrushVolumes();


// 静态道具的通用碰撞顶点；完整定义位于 Engine 公共 API。
// Opaque here to keep this header usable by C callers.
typedef struct BlueStaticVertex BlueStaticVertex;

BLUE_BRIDGE_API uint32_t __cdecl BlueBridge_PrepareStaticProps(
    const wchar_t* gameDirectory, const void* bspBytes, size_t byteCount);

// 返回 1 表示成功，2 表示容量不足（同时返回所需数量），0 表示失败。
// Return 1 on success, 2 for count-only/short buffers, or 0 on failure.
BLUE_BRIDGE_API uint32_t __cdecl BlueBridge_ReadStaticPropCollision(
    BlueStaticVertex* vertices, uint32_t vertexCapacity,
    uint32_t* indices, uint32_t indexCapacity,
    uint32_t* vertexCount, uint32_t* indexCount);

BLUE_BRIDGE_API uint32_t __cdecl BlueBridge_SetStaticPropPhysicsReady(uint32_t ready);

#ifdef __cplusplus
}
#endif

