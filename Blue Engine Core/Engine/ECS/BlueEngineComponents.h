// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once

#include "BlueECS.h"
#include "BlueEngineAPI.h"
#include "BspMesh.h"
#include "CameraTypes.h"
#include "BlueEntityTransformAPI.h"
#include "BlueEntityBoundsAPI.h"
#include <cstdint>

namespace Blue::EngineECS
{
    
    // 这是局部 AABB，不是物理形状或模型网格。
    // Local AABB, not a physics shape or model mesh.
    struct EntityLocalBounds
    {
        BlueEntityBounds value{
            static_cast<uint32_t>(sizeof(BlueEntityBounds)),
            { 0.0f, 0.0f, 0.0f },
            { 0.0f, 0.0f, 0.0f }
        };
    };
    
    struct EntityTransform
    {
        BlueEntityTransform value{
            static_cast<uint32_t>(sizeof(BlueEntityTransform)),
            { 0.0f, 0.0f, 0.0f },
            { 0.0f, 0.0f, 0.0f, 1.0f },
            { 1.0f, 1.0f, 1.0f }
        };
    };

    // 由游戏或物理服务提供的世界空间候选边界。
    // World-space candidate bounds supplied by game/physics services.
    struct EntitySpatialBounds
    {
        BlueEntityBounds value{
            static_cast<uint32_t>(sizeof(BlueEntityBounds)),
            { 0.0f, 0.0f, 0.0f },
            { 0.0f, 0.0f, 0.0f }
        };
    };
    
    struct RuntimeState
    {
        uint64_t frameIndex = 0;
        bool running = false;
    };

    struct SchedulerTelemetry
    {
        uint64_t observedFrame = 0;
        uint64_t observedInputSequence = 0;
        uint32_t workerCount = 0;
        uint32_t numaNodeCount = 0;
    };

    struct InputState
    {
        BlueInputSnapshot snapshot{};
        uint64_t nextSequence = 0;
    };

    struct CameraState
    {
        Camera camera{};
        BlueCameraData externalCamera{};
        bool hasExternalCamera = false;
    };

    struct PlayerState
    {
        BluePlayerStateData state{};
        BluePlayerSpawnData spawn{};
        bool hasState = false;
        bool hasSpawn = false;
    };

    struct WorldState
    {
        BspMeshData mesh;
        float boundsMins[3] = { 0.0f, 0.0f, 0.0f };
        float boundsMaxs[3] = { 0.0f, 0.0f, 0.0f };
        bool loaded = false;
    };

    struct SceneEntities
    {
        ECS::Entity runtime;
        ECS::Entity input;
        ECS::Entity camera;
        ECS::Entity player;
        ECS::Entity world;
    };
}
