// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once

// Standalone gameplay bridge / 独立运行游戏逻辑桥
//
// 中文：该类编译进 VPhysics-Jolt.dll，而不是 Launcher 或 Engine.dll。Engine
// 通过稳定的 VPhysicsJolt C ABI 提交通用 BSP 三角网格和回调；本类在模块内部
// 驱动 Jolt，并按 Source 风格解释移动输入，再把 POD 玩家状态回写给 Engine。
// 因此独立 Engine 无需启动完整 Half-Life/Source 宿主，也不直接依赖 Jolt 或
// Source SDK 类型；所有 Jolt 对象的构造与销毁均留在物理 DLL 内。
// English: This class is compiled into VPhysics-Jolt.dll, not Launcher or
// Engine.dll. Engine submits generic BSP triangles and callbacks through the
// stable VPhysicsJolt C ABI. This module drives Jolt, interprets movement using
// Source-style rules, and publishes POD player state back to Engine. The
// independent engine therefore starts no Half-Life/Source host and directly
// depends on neither Jolt nor Source SDK types; all Jolt lifetimes stay in DLL.

#include <cstdint>
#include <memory>

#include "BlueEngineAPI.h"
#include "BluePhysicsTraceAPI.h"

class StandaloneMovementBridge final
{
public:
    using GetInputFn = bool (*)(BlueInputSnapshot*);
    using SetPlayerStateFn = void (*)(const BluePlayerStateData*);

    StandaloneMovementBridge();
    ~StandaloneMovementBridge();

    StandaloneMovementBridge(const StandaloneMovementBridge&) = delete;
    StandaloneMovementBridge& operator=(const StandaloneMovementBridge&) = delete;

    // Copies all mesh data required by Jolt before returning.
    // 返回前复制 Jolt 所需的全部网格数据，调用方可立即释放 BSP 缓存。
    bool Initialize(const BlueWorldMeshData& mesh,
                    const BluePlayerSpawnData* spawn,
                    GetInputFn getInput,
                    SetPlayerStateFn setPlayerState);

    // Advances one bounded simulation step and publishes eye position.
    // 推进一步有上限的模拟，并回写玩家眼睛位置。
    void Tick();
    void Shutdown();
    bool IsInitialized() const;

    // Restored query declarations from the previously delivered implementation.
    BluePhysicsQueryResult TraceWorldRay(
        const BlueWorldRay* ray,
        BlueWorldRayHit* output) const;
    BluePhysicsQueryResult TraceWorldBox(
        const BlueWorldBoxCast* query,
        BlueWorldBoxHit* output) const;
    BluePhysicsQueryResult OverlapWorldBox(
        const BlueWorldBoxOverlap* query,
        BlueWorldBoxOverlapHit* output) const;
    BluePhysicsQueryResult QueryWorldPoint(
        const BlueWorldPointQuery* query,
        BlueWorldPointHit* output) const;

private:
    struct Impl;
    std::unique_ptr<Impl> m_impl;
};
