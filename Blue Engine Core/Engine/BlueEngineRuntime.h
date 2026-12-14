// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once

// Engine runtime coordinator / 引擎运行时协调器
//
// 中文：BlueEngineRuntime 被启动器通过 Engine.dll 动态加载，统一管理窗口、
// 渲染器、相机、输入快照与每帧 Tick。Engine 只接收桥接层交付的通用
// POD 世界网格和玩家状态，不依赖 gameinfo、VPK、BSP 解析或 Source SDK。
// English: BlueEngineRuntime is loaded through Engine.dll and coordinates the
// window, renderer, camera, input snapshots, and per-frame tick. Engine accepts
// only generic POD world/player data delivered by the bridge; it does not know
// gameinfo, VPK, BSP parsing, or Source SDK types.

#include <stdint.h>
#include <mutex>

#include "BlueRayQueryAPI.h"

#include "BlueEngineAPI.h"
#include "BlueWindowGLFW.h"
#include "ECS/BlueECS.h"
#include "ECS/BlueEngineComponents.h"
#include "ECS/BlueSystemScheduler.h"
#include "Jobs/BlueJobSystem.h"
#include <thread>
#include <unordered_set>
#include "BlueEntityTransformAPI.h"
#include "BlueEntityBoundsAPI.h"
#include "BlueEntitySnapshotAPI.h"
#include "BlueSpatialQueryAPI.h"

#include "BlueHullQueryAPI.h"

#include "BlueEntitySpatialBoundsAPI.h"

#include "BlueEntityAPI.h"
#include <vector>
#include "BlueWorldVolumeAPI.h"

#include "BlueWorldVolumeTraceAPI.h"

class BlueEngineRuntime
{
public:
    bool Init(const BlueEngineConfig* config);

    void BeginFrame();
    void Tick();
    void RunStandalone();

    void Shutdown();

    bool IsRunning() const;
    void RequestQuit() { m_window.RequestClose(); }

    // Borrowed native window, queried only on the runtime owner thread.
    void* NativeInputWindow() const { return m_window.GetNativeHandle(); }

    void SetCamera(const BlueCameraData* camera);
    bool GetInputSnapshot(BlueInputSnapshot* snapshot) const;
    void SetPlayerState(const BluePlayerStateData* state);
    void SetPlayerSpawn(const BluePlayerSpawnData* spawn);

    bool SetWorldMesh(const BlueWorldMeshData* mesh);
    void ClearWorldMesh();

    BlueEntityResult QueryExternalEntityHullCandidates(
        const BlueHullQuery* query,
        BlueHullCandidate* output,
        uint32_t capacity,
        uint32_t* count);

    BlueEntityResult QueryExternalEntityRayCandidates(
        const BlueRayQuery* query,
        BlueRayCandidate* output,
        uint32_t capacity,
        uint32_t* count);

    BlueEntityResult SetExternalEntitySpatialBounds(
        BlueEntityHandle entity,
        const BlueEntityBounds* bounds);

    BlueEntityResult ClearExternalEntitySpatialBounds(
        BlueEntityHandle entity);

    BlueEntityResult QueryExternalEntitiesAABB(
        const BlueEntityBounds* query,
        BlueEntityHandle ignoreEntity,
        BlueEntityOverlap* output,
        uint32_t capacity,
        uint32_t* count);

    BlueEntityResult SetExternalEntityLocalBounds(
        BlueEntityHandle entity,
        const BlueEntityBounds* bounds);

    BlueEntityResult GetExternalEntityWorldBounds(
        BlueEntityHandle entity,
        BlueEntityBounds* bounds);

    BlueEntityResult CopyExternalEntitySnapshots(
        BlueEntitySnapshot* records,
        uint32_t capacity,
        uint32_t* count);

    BlueEntityResult SetExternalEntityTransform(
        BlueEntityHandle entity,
        const BlueEntityTransform* transform);

    BlueEntityResult GetExternalEntityTransform(
        BlueEntityHandle entity,
        BlueEntityTransform* transform);

    BlueEntityResult CreateExternalEntity(BlueEntityHandle* output);

    BlueEntityResult DestroyExternalEntity(
        BlueEntityHandle entity);

    BlueEntityResult IsExternalEntityAlive(
        BlueEntityHandle entity,
        uint32_t* output);

    BlueEntityResult ReplaceWorldVolumes(
        const BlueVolumePlane* planes,
        uint32_t planeCount,
        const BlueWorldVolume* volumes,
        uint32_t volumeCount);

    BlueEntityResult ClearWorldVolumes();

    BlueEntityResult QueryWorldVolumePoint(
        const float* position,
        float tolerance,
        uint32_t* ids,
        uint32_t capacity,
        uint32_t* count);

    BlueEntityResult CastWorldVolumes(
        const BlueVolumeCast* query,
        BlueVolumeInterval* output,
        uint32_t capacity,
        uint32_t* count);

private:
    // 这些 Tick 阶段只由主线程调用；外部提交数据由互斥量保护。
    // These tick phases run on the main thread; mutexes protect external submissions.
    void TickWindow();
    void TickInputFrame();
    void TickCameraDebug();
    void TickInput(Camera& camera); // 没外部相机时,用 GLFW 输入驱动相机
    void CaptureInputSnapshot();
    void ApplyExternalState();
    void RenderFrame();
    void RegisterSystems();

    bool InitRenderer(const BlueEngineConfig* config);

    bool ValidateConfig(const BlueEngineConfig* config) const;
    bool ValidateCamera(const BlueCameraData& camera) const;
    bool ValidatePlayerState(const BluePlayerStateData& state) const;

    void ClearWorldMeshInternal();

    std::vector<BlueVolumePlane> m_volumePlanes;
    std::vector<BlueWorldVolume> m_worldVolumes;

    bool m_worldVolumesReady = false;

private:
    BlueWindowGLFW m_window;

    bool m_initialized = false;
    bool m_uiOwnsPointer = false;

    // ECS is the authoritative runtime state. ABI submissions enter the small
    // mutex-protected mailboxes below and are consumed by main-thread systems.
    Blue::ECS::Registry m_ecs;
    Blue::EngineECS::SceneEntities m_entities{};
    Blue::ECS::SystemScheduler m_systems;
    Blue::Jobs::JobSystem m_jobs;
    Blue::HAL::NumaTopology m_numaTopology;

    bool m_lastF8Down = false;
    bool m_lastEscapeDown = false;
    bool m_inputPrepared = false;

    mutable std::mutex m_cameraMutex;
    BlueCameraData m_latestCamera{};
    bool m_hasCamera = false;

    mutable std::mutex m_inputMutex;
    BlueInputSnapshot m_latestInput{};

    mutable std::mutex m_playerStateMutex;
    BluePlayerStateData m_latestPlayerState{};
    bool m_hasPlayerState = false;

    BluePlayerSpawnData m_pendingPlayerSpawn{};
    bool m_hasPendingPlayerSpawn = false;

    mutable std::mutex m_worldMutex;

    // 外部实体与相机、世界等 Engine 内部实体分开记录。
    // Track externally created entities separately from internal entities.
    std::unordered_set<BlueEntityHandle> m_externalEntities;

    std::thread::id m_entityOwnerThread;
};
