// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once

#include "BlueEngineAPI.h"

#include <mutex>
#include "BluePhysicsTraceAPI.h"

// Engine-side VPhysics-Jolt owner / Engine 侧 VPhysics-Jolt 所有者
//
// 中文：该类是 Engine 内部适配器，不属于公共 ABI。它串行化切图、销毁和帧更新，
// 并允许 Launcher 在工作线程烘焙碰撞时，主线程继续 Tick 窗口而不触碰半初始化世界。
// English: This is an Engine-private adapter, not public ABI. It serializes map
// changes, teardown, and frame updates while allowing the main thread to keep
// pumping the window as collision cooking runs on a Launcher worker thread.
class VPhysicsJoltClient final
{
public:
    using GetInputFn = bool (*)(BlueInputSnapshot* snapshot);
    using SetPlayerStateFn = void (*)(const BluePlayerStateData* state);

    VPhysicsJoltClient() = default;
    ~VPhysicsJoltClient();

    VPhysicsJoltClient(const VPhysicsJoltClient&) = delete;
    VPhysicsJoltClient& operator=(const VPhysicsJoltClient&) = delete;

    bool Initialize(const BlueWorldMeshData* mesh,
                    const BluePlayerSpawnData* spawn,
                    GetInputFn getInput,
                    SetPlayerStateFn setPlayerState);
    void Tick();
    void Shutdown();
    bool IsReady() const;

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
    // void* keeps VPhysics/Jolt implementation types out of Engine public headers.
    // void* 避免 VPhysics/Jolt 实现类型进入 Engine 公共头文件。
    void* m_world = nullptr;
    mutable std::mutex m_lifecycleMutex;
    bool m_ready = false;
};

