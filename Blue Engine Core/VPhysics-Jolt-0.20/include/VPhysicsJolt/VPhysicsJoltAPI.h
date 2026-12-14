// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once

#include <stdint.h>

#include "BlueEngineAPI.h"
#include "BluePhysicsTraceAPI.h"

// VPhysics-Jolt stable module boundary / VPhysics-Jolt 稳定模块边界
//
// 中文：本头文件是 Engine.dll 与 VPhysics-Jolt.dll 之间唯一允许共享的接口。
// 边界只使用固定宽度整数、Blue Engine 的 POD 数据结构、函数指针和不透明句柄；
// Jolt 类、STL 容器、异常以及内存所有权绝不跨越 DLL。这样可以独立升级物理模块，
// 也不会把 Jolt 的编译选项或 C++ ABI 泄漏给 Engine、Launcher 或 Source 桥接层。
// English: This header is the only supported boundary between Engine.dll and
// VPhysics-Jolt.dll. It exposes fixed-width values, Blue Engine POD structures,
// callbacks, and an opaque handle only. Jolt classes, STL containers, exceptions,
// and allocation ownership never cross the DLL boundary, allowing the physics
// module to evolve without leaking Jolt build flags or a C++ ABI into callers.

#ifdef _WIN32
#if defined(VPHYSICS_JOLT_EXPORTS)
#define VPHYSICS_JOLT_API extern "C" __declspec(dllexport)
#else
#define VPHYSICS_JOLT_API extern "C" __declspec(dllimport)
#endif
#else
#define VPHYSICS_JOLT_API extern "C"
#endif

// 不透明世界句柄只能传回本 DLL；调用方不得解引用或自行释放。
// The opaque world handle must only be passed back to this DLL.
typedef void* VPhysicsJoltWorldHandle;

// Engine 提供输入读取和玩家状态回写回调。物理 DLL 不直接访问窗口、ECS
// 或渲染器，因此依赖方向始终保持为 Engine -> VPhysics-Jolt。
// Engine supplies input and player-state callbacks. The physics DLL never
// reaches into the window, ECS, or renderer, preserving Engine -> physics flow.
typedef bool (*VPhysicsJoltGetInputFn)(BlueInputSnapshot* snapshot);
typedef void (*VPhysicsJoltSetPlayerStateFn)(const BluePlayerStateData* state);

enum : uint32_t
{
    VPHYSICS_JOLT_ABI_VERSION = 1u
};

// 返回 ABI 版本，便于 Engine 在未来加载不同版本 DLL 时拒绝不兼容接口。
// Returns the ABI version so Engine can reject incompatible future DLLs.
VPHYSICS_JOLT_API uint32_t VPhysicsJolt_GetAbiVersion() noexcept;

// 创建一个尚未包含碰撞世界的模块实例。返回值由 Destroy 释放。
// Creates an empty module instance; ownership is released by Destroy.
VPHYSICS_JOLT_API VPhysicsJoltWorldHandle VPhysicsJolt_Create() noexcept;

// 销毁实例及其所有 Jolt 资源。允许传入 nullptr，便于错误清理路径。
// Destroys the instance and all Jolt resources. nullptr is accepted.
VPHYSICS_JOLT_API void VPhysicsJolt_Destroy(
    VPhysicsJoltWorldHandle world) noexcept;

// 同步复制 BSP 网格并烘焙静态碰撞世界。mesh、spawn 与回调只在调用期间
// 借用；成功返回后，地图顶点由 DLL 自己的 Jolt Shape 持有。
// Synchronously copies/cooks the BSP collision world. Inputs and callbacks are
// borrowed for the call; after success the Jolt shape owns its required data.
VPHYSICS_JOLT_API bool VPhysicsJolt_InitializeWorld(
    VPhysicsJoltWorldHandle world,
    const BlueWorldMeshData* mesh,
    const BluePlayerSpawnData* spawn,
    VPhysicsJoltGetInputFn getInput,
    VPhysicsJoltSetPlayerStateFn setPlayerState) noexcept;

// 推进一个有上限的 Source 风格移动步，并通过回调发布玩家状态。
// Advances one bounded Source-style movement step and publishes player state.
VPHYSICS_JOLT_API void VPhysicsJolt_Tick(
    VPhysicsJoltWorldHandle world) noexcept;

// 清除当前碰撞世界但保留句柄，供切图时复用；可重复调用。
// Clears the current world while retaining the handle for map changes.
VPHYSICS_JOLT_API void VPhysicsJolt_ShutdownWorld(
    VPhysicsJoltWorldHandle world) noexcept;

// 查询实例是否已经成功烘焙世界并可参与帧更新。
// Reports whether the instance has a cooked world ready for frame updates.
VPHYSICS_JOLT_API bool VPhysicsJolt_IsWorldReady(
    VPhysicsJoltWorldHandle world) noexcept;


// 调用方必须串行化查询、世界更新和销毁。
// The owner must serialize queries, simulation and world teardown.
VPHYSICS_JOLT_API BluePhysicsQueryResult
VPhysicsJolt_TraceWorldRay(
    VPhysicsJoltWorldHandle world,
    const BlueWorldRay* ray,
    BlueWorldRayHit* output) noexcept;


VPHYSICS_JOLT_API BluePhysicsQueryResult
VPhysicsJolt_TraceWorldBox(
    VPhysicsJoltWorldHandle world,
    const BlueWorldBoxCast* query,
    BlueWorldBoxHit* output) noexcept;

VPHYSICS_JOLT_API BluePhysicsQueryResult
VPhysicsJolt_OverlapWorldBox(
    VPhysicsJoltWorldHandle world,
    const BlueWorldBoxOverlap* query,
    BlueWorldBoxOverlapHit* output) noexcept;

VPHYSICS_JOLT_API BluePhysicsQueryResult
VPhysicsJolt_QueryWorldPoint(
    VPhysicsJoltWorldHandle world,
    const BlueWorldPointQuery* query,
    BlueWorldPointHit* output) noexcept;