// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

#include "BluePhysics/StandaloneMovementBridge.h"

// Jolt headers require the umbrella header first. The local Jolt project uses
// the standard CRT allocator and an x64 SSE2 baseline.
// Jolt 头要求先包含总入口；本地 Jolt 项目使用标准 CRT 分配器和 x64 SSE2 基线。
#include <Jolt/Jolt.h>
#include <Jolt/Core/Factory.h>
#include <Jolt/Core/TempAllocator.h>
#include <Jolt/Geometry/Triangle.h>
#include <Jolt/RegisterTypes.h>
#include <Jolt/Physics/PhysicsSystem.h>
#include <Jolt/Physics/Body/BodyCreationSettings.h>
#include <Jolt/Physics/Character/CharacterVirtual.h>
#include <Jolt/Physics/Collision/Shape/CapsuleShape.h>
#include <Jolt/Physics/Collision/Shape/MeshShape.h>
#include <Jolt/Physics/Collision/Shape/RotatedTranslatedShape.h>

#include "BluePhysicsTraceAPI.h"
#include <Jolt/Physics/Collision/NarrowPhaseQuery.h>
#include <Jolt/Physics/Collision/RayCast.h>
#include <Jolt/Physics/Collision/CastResult.h>
#include <Jolt/Physics/Body/Body.h>
#include <Jolt/Physics/Body/BodyLock.h>
#include <limits>
#include <Jolt/Physics/Collision/Shape/BoxShape.h>
#include <Jolt/Physics/Collision/ShapeCast.h>
#include <Jolt/Physics/Collision/CollisionCollectorImpl.h>
#include <Jolt/Physics/Collision/CollideShape.h>
#include <Jolt/Physics/Collision/CollidePointResult.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <memory>
#include <thread>

namespace
{
constexpr JPH::ObjectLayer kWorldLayer = 0;
constexpr JPH::ObjectLayer kPlayerLayer = 1;
constexpr JPH::BroadPhaseLayer kWorldBroadPhase(0);
constexpr JPH::BroadPhaseLayer kPlayerBroadPhase(1);

class BlueBroadPhaseLayerInterface final : public JPH::BroadPhaseLayerInterface
{
public:
    JPH::uint GetNumBroadPhaseLayers() const override { return 2; }

    JPH::BroadPhaseLayer GetBroadPhaseLayer(JPH::ObjectLayer layer) const override
    {
        return layer == kWorldLayer ? kWorldBroadPhase : kPlayerBroadPhase;
    }
};

class BlueObjectLayerPairFilter final : public JPH::ObjectLayerPairFilter
{
public:
    bool ShouldCollide(JPH::ObjectLayer first, JPH::ObjectLayer second) const override
    {
        return first != second || first == kPlayerLayer;
    }
};

class BlueObjectVsBroadPhaseFilter final : public JPH::ObjectVsBroadPhaseLayerFilter
{
public:
    bool ShouldCollide(JPH::ObjectLayer layer, JPH::BroadPhaseLayer broadPhase) const override
    {
        if (layer == kWorldLayer)
            return broadPhase == kPlayerBroadPhase;
        return broadPhase == kWorldBroadPhase || broadPhase == kPlayerBroadPhase;
    }
};

// A CharacterVirtual query is not itself a body, so explicit filters describe
// the collision set used by every movement cast. / CharacterVirtual 本身不是
// Body，因此每次移动 cast 都显式限定为世界静态层。
class WorldBroadPhaseFilter final : public JPH::BroadPhaseLayerFilter
{
public:
    bool ShouldCollide(JPH::BroadPhaseLayer layer) const override
    {
        return layer == kWorldBroadPhase;
    }
};

class WorldObjectLayerFilter final : public JPH::ObjectLayerFilter
{
public:
    bool ShouldCollide(JPH::ObjectLayer layer) const override
    {
        return layer == kWorldLayer;
    }
};

static float Approach(float target, float current, float amount)
{
    if (current < target) return std::min(current + amount, target);
    return std::max(current - amount, target);
}
}

struct StandaloneMovementBridge::Impl
{
    BlueBroadPhaseLayerInterface broadPhaseInterface;
    BlueObjectLayerPairFilter pairFilter;
    BlueObjectVsBroadPhaseFilter objectVsBroadPhaseFilter;
    WorldBroadPhaseFilter worldBroadPhaseFilter;
    WorldObjectLayerFilter worldObjectFilter;
    JPH::BodyFilter bodyFilter;
    JPH::ShapeFilter shapeFilter;

    std::unique_ptr<JPH::TempAllocatorImpl> allocator;
    std::unique_ptr<JPH::PhysicsSystem> physics;
    JPH::Ref<JPH::CharacterVirtual> character;
    JPH::BodyID worldBody;

    GetInputFn getInput = nullptr;
    SetPlayerStateFn setPlayerState = nullptr;
    std::uint64_t simulationTick = 0;
    std::uint64_t lastInputSequence = 0;
    float yaw = 0.0f;
    float pitch = 0.0f;
    float horizontalX = 0.0f;
    float horizontalY = 0.0f;
    bool jumpWasDown = false;
    bool initialized = false;

    bool InitializeJolt(const BlueWorldMeshData& mesh, const BluePlayerSpawnData* spawn)
    {
        std::printf("[StandaloneMovementBridge] initializing Jolt factory\n");
        std::fflush(stdout);
        // One Factory registration belongs to this standalone process. The old
        // Source host is no longer loaded, so no second Jolt owner exists.
        // 每个独立进程只注册一个 Factory；默认路径不再加载 Source 宿主，
        // 因而不存在第二个 Jolt 所有者。
        JPH::RegisterDefaultAllocator();
        if (JPH::Factory::sInstance == nullptr)
        {
            JPH::Factory::sInstance = new JPH::Factory();
            JPH::RegisterTypes();
        }

        std::printf("[StandaloneMovementBridge] initializing physics system\n");
        std::fflush(stdout);

        allocator = std::make_unique<JPH::TempAllocatorImpl>(32 * 1024 * 1024);
        physics = std::make_unique<JPH::PhysicsSystem>();
        physics->Init(1024, 0, 4096, 1024,
            broadPhaseInterface, objectVsBroadPhaseFilter, pairFilter);

        std::printf("[StandaloneMovementBridge] building BSP triangle list\n");
        std::fflush(stdout);

        JPH::TriangleList triangles;
        triangles.reserve(mesh.indexCount / 3);
        for (std::uint32_t index = 0; index + 2 < mesh.indexCount; index += 3)
        {
            const BlueWorldVertex& a = mesh.vertices[mesh.indices[index + 0]];
            const BlueWorldVertex& b = mesh.vertices[mesh.indices[index + 1]];
            const BlueWorldVertex& c = mesh.vertices[mesh.indices[index + 2]];
            triangles.emplace_back(
                JPH::Vec3(a.pos[0], a.pos[1], a.pos[2]),
                JPH::Vec3(b.pos[0], b.pos[1], b.pos[2]),
                JPH::Vec3(c.pos[0], c.pos[1], c.pos[2]));
        }

        JPH::MeshShapeSettings worldSettings(triangles);
        JPH::ShapeSettings::ShapeResult worldResult = worldSettings.Create();
        if (!worldResult.IsValid())
        {
            std::fprintf(stderr, "[StandaloneMovementBridge] Jolt mesh error: %s\n",
                worldResult.HasError() ? worldResult.GetError().c_str() : "unknown error");
            return false;
        }

        std::printf("[StandaloneMovementBridge] creating static BSP body\n");
        std::fflush(stdout);

        JPH::BodyCreationSettings bodySettings(
            worldResult.Get().GetPtr(), JPH::RVec3::sZero(), JPH::Quat::sIdentity(),
            JPH::EMotionType::Static, kWorldLayer);
        JPH::BodyInterface& bodies = physics->GetBodyInterface();
        worldBody = bodies.CreateAndAddBody(bodySettings, JPH::EActivation::DontActivate);
        if (worldBody.IsInvalid())
        {
            std::fprintf(stderr, "[StandaloneMovementBridge] could not create static BSP body\n");
            return false;
        }
        physics->OptimizeBroadPhase();

        std::printf("[StandaloneMovementBridge] creating player character\n");
        std::fflush(stdout);

        // Source's standing hull is roughly 32 x 32 x 72 units. Jolt capsules
        // are Y-aligned and centered, so rotate Y to Z and translate the child
        // until the CharacterVirtual origin represents the player's feet.
        // Source 站立 hull 约为 32x32x72；Jolt 胶囊默认沿 Y 且以中心定位，
        // 因此旋转到 Z 并上移，让 CharacterVirtual 原点表示脚底。
        constexpr float radius = 16.0f;
        constexpr float halfCylinder = 20.0f;
        // Shapes are reference-counted Jolt objects. They must not live on the
        // stack after CharacterVirtual retains them; RefConst keeps both nested
        // shapes alive for exactly as long as the character needs them.
        // Shape 是 Jolt 引用计数对象。CharacterVirtual 持有它们后绝不能让其
        // 栈生命周期结束；RefConst 保证内外两层 Shape 与角色同寿命。
        JPH::RefConst<JPH::Shape> capsule =
            new JPH::CapsuleShape(halfCylinder, radius);
        JPH::RefConst<JPH::Shape> characterShape =
            new JPH::RotatedTranslatedShape(
            JPH::Vec3(0.0f, 0.0f, halfCylinder + radius),
            JPH::Quat::sRotation(JPH::Vec3::sAxisX(), JPH::DegreesToRadians(90.0f)),
            capsule.GetPtr());

        JPH::CharacterVirtualSettings characterSettings;
        characterSettings.mUp = JPH::Vec3::sAxisZ();
        characterSettings.mSupportingVolume = JPH::Plane(JPH::Vec3::sAxisZ(), -radius);
        characterSettings.mMaxSlopeAngle = JPH::DegreesToRadians(46.0f);
        characterSettings.mEnhancedInternalEdgeRemoval = true;
        characterSettings.mShape = characterShape;
        characterSettings.mCharacterPadding = 0.02f;
        characterSettings.mMaxNumHits = 32;

        JPH::RVec3 start(0.0, 0.0, 128.0);
        if (spawn && spawn->valid)
        {
            start = JPH::RVec3(spawn->origin[0], spawn->origin[1], spawn->origin[2] + 1.0f);
            pitch = spawn->angles[0];
            yaw = spawn->angles[1];
        }
        character = new JPH::CharacterVirtual(
            &characterSettings, start, JPH::Quat::sIdentity(), physics.get());
        character->RefreshContacts(worldBroadPhaseFilter, worldObjectFilter,
            bodyFilter, shapeFilter, *allocator);
        std::printf("[StandaloneMovementBridge] player character ready\n");
        std::fflush(stdout);
        return true;
    }

    void Simulate(const BlueInputSnapshot& input)
    {
        const float dt = std::clamp(input.frameDeltaSeconds, 1.0f / 240.0f, 0.05f);
        if (input.sequence != lastInputSequence)
        {
            // 当前玩家使用经过 Bridge 转换后的 Engine 坐标。
            // 左手视图下鼠标右移应增加 yaw。
            // Player state uses Bridge-converted Engine coordinates.
            // In the left-handed view, moving the mouse right increases yaw.
            yaw += input.lookDelta[0] * 0.1f;
            pitch = std::clamp(pitch + input.lookDelta[1] * 0.1f, -89.0f, 89.0f);
            lastInputSequence = input.sequence;
        }

        float forward = input.active ? input.forwardMove : 0.0f;
        float side = input.active ? input.sideMove : 0.0f;
        const float inputLength = std::sqrt(forward * forward + side * side);
        if (inputLength > 1.0f)
        {
            forward /= inputLength;
            side /= inputLength;
        }

        const float yawRadians = yaw * 3.14159265358979323846f / 180.0f;
        const float forwardX = std::cos(yawRadians);
        const float forwardY = std::sin(yawRadians);
        // Engine 的 Z-up 左手视图：水平右方向为 (-sin(yaw), cos(yaw), 0)。
        // yaw 为零时，D 沿 +Y 移动，与屏幕右方向一致。
        // Engine Z-up left-handed view: right = (-sin(yaw), cos(yaw), 0).
        // At zero yaw, D moves along +Y, matching screen right.
        const float rightX = -forwardY;
        const float rightY = forwardX;
        float maxSpeed = 240.0f;
        if ((input.buttons & BLUE_INPUT_SPEED) != 0) maxSpeed = 320.0f;
        if ((input.buttons & BLUE_INPUT_WALK) != 0) maxSpeed = 100.0f;
        const float targetX = (forwardX * forward + rightX * side) * maxSpeed;
        const float targetY = (forwardY * forward + rightY * side) * maxSpeed;

        const bool supported = character->GetGroundState() ==
            JPH::CharacterBase::EGroundState::OnGround;
        const float acceleration = supported ? 1800.0f : 240.0f;
        horizontalX = Approach(targetX, horizontalX, acceleration * dt);
        horizontalY = Approach(targetY, horizontalY, acceleration * dt);

        JPH::Vec3 velocity = character->GetLinearVelocity();
        velocity.SetX(horizontalX);
        velocity.SetY(horizontalY);
        // Source-style ground handling does not accumulate downward velocity
        // while the hull is supported. Keeping a tiny one-step gravity impulse
        // lets Jolt maintain contact without producing an unbounded negative Z.
        // Source 风格地面处理不会在 hull 受支撑时累计向下速度；先清零再施加
        // 单步重力，既保持 Jolt 地面接触，也避免 Z 速度无限变负。
        if (supported && velocity.GetZ() < 0.0f)
            velocity.SetZ(0.0f);
        velocity.SetZ(velocity.GetZ() - 800.0f * dt);

        const bool jumpDown = input.active && (input.buttons & BLUE_INPUT_JUMP) != 0;
        if (jumpDown && !jumpWasDown && supported)
            velocity.SetZ(268.0f);
        jumpWasDown = jumpDown;
        character->SetLinearVelocity(velocity);

        JPH::CharacterVirtual::ExtendedUpdateSettings updateSettings;
        updateSettings.mStickToFloorStepDown = JPH::Vec3(0.0f, 0.0f, -18.0f);
        updateSettings.mWalkStairsStepUp = JPH::Vec3(0.0f, 0.0f, 18.0f);
        updateSettings.mWalkStairsStepDownExtra = JPH::Vec3(0.0f, 0.0f, -2.0f);
        character->ExtendedUpdate(dt, JPH::Vec3(0.0f, 0.0f, -800.0f),
            updateSettings, worldBroadPhaseFilter, worldObjectFilter,
            bodyFilter, shapeFilter, *allocator);

        const JPH::RVec3 feet = character->GetPosition();
        const JPH::Vec3 finalVelocity = character->GetLinearVelocity();
        BluePlayerStateData state{};
        state.size = sizeof(state);
        state.origin[0] = static_cast<float>(feet.GetX());
        state.origin[1] = static_cast<float>(feet.GetY());
        state.origin[2] = static_cast<float>(feet.GetZ()) + 64.0f;
        state.velocity[0] = finalVelocity.GetX();
        state.velocity[1] = finalVelocity.GetY();
        state.velocity[2] = finalVelocity.GetZ();
        state.viewAngles[0] = pitch;
        state.viewAngles[1] = yaw;
        state.viewAngles[2] = 0.0f;
        state.fov = 90.0f;
        state.nearZ = 1.0f;
        state.farZ = 32768.0f;
        state.simulationTick = ++simulationTick;
        state.flags = character->GetGroundState() ==
            JPH::CharacterBase::EGroundState::OnGround ? 1u : 0u;
        state.valid = 1;
        setPlayerState(&state);

        // Periodic module-side telemetry proves that the independent frame pump
        // is advancing without requiring Source console output.
        // 周期性物理模块遥测用于证明独立帧泵持续推进，不依赖 Source 控制台。
        if (simulationTick == 1u || (simulationTick % 300u) == 0u)
        {
            std::printf(
                "[StandaloneMovementBridge] tick=%llu eye=(%.1f, %.1f, %.1f) "
                "velocity=(%.1f, %.1f, %.1f) grounded=%u\n",
                static_cast<unsigned long long>(simulationTick),
                state.origin[0], state.origin[1], state.origin[2],
                state.velocity[0], state.velocity[1], state.velocity[2],
                state.flags & 1u);
            std::fflush(stdout);
        }
    }
};

StandaloneMovementBridge::StandaloneMovementBridge() = default;
StandaloneMovementBridge::~StandaloneMovementBridge() { Shutdown(); }

bool StandaloneMovementBridge::Initialize(const BlueWorldMeshData& mesh,
    const BluePlayerSpawnData* spawn, GetInputFn getInput,
    SetPlayerStateFn setPlayerState)
{
    Shutdown();
    if (!mesh.vertices || !mesh.indices || mesh.indexCount < 3 ||
        !getInput || !setPlayerState)
        return false;

    m_impl = std::make_unique<Impl>();
    m_impl->getInput = getInput;
    m_impl->setPlayerState = setPlayerState;
    if (!m_impl->InitializeJolt(mesh, spawn))
    {
        Shutdown();
        return false;
    }
    m_impl->initialized = true;
    std::printf("[StandaloneMovementBridge] Jolt world ready: %u triangles\n",
        mesh.indexCount / 3);
    std::fflush(stdout);
    return true;
}

void StandaloneMovementBridge::Tick()
{
    if (!m_impl || !m_impl->initialized) return;
    BlueInputSnapshot input{};
    input.size = sizeof(input);
    if (!m_impl->getInput(&input))
    {
        input.frameDeltaSeconds = 1.0f / 60.0f;
        input.active = 0;
    }
    m_impl->Simulate(input);
}

void StandaloneMovementBridge::Shutdown()
{
    if (!m_impl) return;
    m_impl->character = nullptr;
    if (m_impl->physics && !m_impl->worldBody.IsInvalid())
        m_impl->physics->GetBodyInterface().RemoveBody(m_impl->worldBody);
    m_impl.reset();
}

bool StandaloneMovementBridge::IsInitialized() const
{
    return m_impl && m_impl->initialized;
}

BluePhysicsQueryResult StandaloneMovementBridge::TraceWorldRay(
    const BlueWorldRay* input,
    BlueWorldRayHit* output) const
{
    if (!input ||
        input->size != sizeof(BlueWorldRay) ||
        !output ||
        output->size != sizeof(BlueWorldRayHit))
    {
        return BluePhysicsQueryResult::InvalidArgument;
    }

    const BlueWorldRay query = *input;

    float direction[3]{};
    bool nonZero = false;

    const double maximum =
        static_cast<double>((std::numeric_limits<float>::max)());

    for (int axis = 0; axis < 3; ++axis)
    {
        if (!std::isfinite(query.start[axis]) ||
            !std::isfinite(query.end[axis]))
        {
            return BluePhysicsQueryResult::InvalidArgument;
        }

        const double delta =
            static_cast<double>(query.end[axis]) -
            static_cast<double>(query.start[axis]);

        if (delta < -maximum || delta > maximum)
            return BluePhysicsQueryResult::InvalidArgument;

        direction[axis] = static_cast<float>(delta);

        if (direction[axis] != 0.0f)
            nonZero = true;
    }

    // 点重叠查询应使用独立入口，不把零长度射线伪装成有效检测。
    // Point overlap queries require a separate operation.
    if (!nonZero)
        return BluePhysicsQueryResult::InvalidArgument;

    if (!m_impl ||
        !m_impl->initialized ||
        !m_impl->physics)
    {
        return BluePhysicsQueryResult::NotReady;
    }

    BlueWorldRayHit result{};
    result.size = static_cast<uint32_t>(sizeof(result));
    result.fraction = 1.0f;

    for (int axis = 0; axis < 3; ++axis)
        result.position[axis] = query.end[axis];

    const JPH::RRayCast ray(
        JPH::RVec3(
            query.start[0],
            query.start[1],
            query.start[2]),
        JPH::Vec3(
            direction[0],
            direction[1],
            direction[2]));

    JPH::RayCastResult hit;

    // 只查询现有静态地图层，排除玩家层。
    // Query the existing static-world layer, excluding the player layer.
    const bool found =
        m_impl->physics->GetNarrowPhaseQuery().CastRay(
            ray,
            hit,
            m_impl->worldBroadPhaseFilter,
            m_impl->worldObjectFilter,
            m_impl->bodyFilter);

    if (!found)
    {
        *output = result;
        return BluePhysicsQueryResult::Ok;
    }

    if (!std::isfinite(hit.mFraction) ||
        hit.mFraction < 0.0f ||
        hit.mFraction > 1.0f)
    {
        return BluePhysicsQueryResult::Failed;
    }

    const JPH::RVec3 point =
        ray.GetPointOnRay(hit.mFraction);

    JPH::Vec3 normal;

    {
        // 读取形状表面法线时使用 Jolt 的 Body 锁。
        // Lock the body while reading the shape surface normal.
        JPH::BodyLockRead lock(
            m_impl->physics->GetBodyLockInterface(),
            hit.mBodyID);

        if (!lock.Succeeded())
            return BluePhysicsQueryResult::Failed;

        normal = lock.GetBody().GetWorldSpaceSurfaceNormal(
            hit.mSubShapeID2,
            point);
    }

    if (!std::isfinite(normal.GetX()) ||
        !std::isfinite(normal.GetY()) ||
        !std::isfinite(normal.GetZ()))
    {
        return BluePhysicsQueryResult::Failed;
    }

    result.hit = 1;
    result.fraction = hit.mFraction;

    result.position[0] = static_cast<float>(point.GetX());
    result.position[1] = static_cast<float>(point.GetY());
    result.position[2] = static_cast<float>(point.GetZ());

    result.normal[0] = normal.GetX();
    result.normal[1] = normal.GetY();
    result.normal[2] = normal.GetZ();

    *output = result;
    return BluePhysicsQueryResult::Ok;
}

BluePhysicsQueryResult StandaloneMovementBridge::TraceWorldBox(
    const BlueWorldBoxCast* input,
    BlueWorldBoxHit* output) const
{
    if (!input ||
        input->size != sizeof(BlueWorldBoxCast) ||
        !output ||
        output->size != sizeof(BlueWorldBoxHit))
    {
        return BluePhysicsQueryResult::InvalidArgument;
    }

    const BlueWorldBoxCast query = *input;

    float direction[3]{};
    bool moving = false;

    const double maximum =
        static_cast<double>((std::numeric_limits<float>::max)());

    for (int axis = 0; axis < 3; ++axis)
    {
        if (!std::isfinite(query.start[axis]) ||
            !std::isfinite(query.end[axis]) ||
            !std::isfinite(query.halfExtents[axis]) ||
            query.halfExtents[axis] <= 0.0f)
        {
            return BluePhysicsQueryResult::InvalidArgument;
        }

        const double start = query.start[axis];
        const double end = query.end[axis];
        const double extent = query.halfExtents[axis];
        const double delta = end - start;

        if (delta < -maximum || delta > maximum ||
            start - extent < -maximum ||
            start + extent > maximum ||
            end - extent < -maximum ||
            end + extent > maximum)
        {
            return BluePhysicsQueryResult::InvalidArgument;
        }

        direction[axis] = static_cast<float>(delta);
        moving = moving || direction[axis] != 0.0f;
    }

    // 静止盒体应走单独的重叠查询，不依赖零方向 CastShape。
    // Stationary boxes require a separate overlap query.
    if (!moving)
    {
        BlueWorldBoxOverlap overlap{};
        overlap.size =
            static_cast<uint32_t>(sizeof(overlap));

        for (int axis = 0; axis < 3; ++axis)
        {
            overlap.center[axis] = query.start[axis];
            overlap.halfExtents[axis] = query.halfExtents[axis];
        }

        overlap.penetrationThreshold = 0.0f;

        BlueWorldBoxOverlapHit overlapHit{};
        overlapHit.size =
            static_cast<uint32_t>(sizeof(overlapHit));

        const BluePhysicsQueryResult status =
            OverlapWorldBox(&overlap, &overlapHit);

        if (status != BluePhysicsQueryResult::Ok)
            return status;

        BlueWorldBoxHit result{};
        result.size = static_cast<uint32_t>(sizeof(result));

        result.hit = overlapHit.contact;
        result.fraction = overlapHit.contact ? 0.0f : 1.0f;
        result.penetrationDepth = overlapHit.penetrationDepth;

        for (int axis = 0; axis < 3; ++axis)
        {
            result.center[axis] = query.start[axis];
            result.normal[axis] = overlapHit.normal[axis];
        }

        if (overlapHit.flags & BLUE_BOX_HAS_NORMAL)
            result.flags |= BLUE_BOX_HAS_NORMAL;

        if (overlapHit.penetrating)
            result.flags |= BLUE_BOX_INITIAL_PENETRATION;

        *output = result;
        return BluePhysicsQueryResult::Ok;
    }

    if (!m_impl ||
        !m_impl->initialized ||
        !m_impl->physics)
    {
        return BluePhysicsQueryResult::NotReady;
    }

    JPH::BoxShapeSettings boxSettings(
        JPH::Vec3(
            query.halfExtents[0],
            query.halfExtents[1],
            query.halfExtents[2]),
        0.0f);

    const auto shapeResult = boxSettings.Create();

    if (shapeResult.HasError())
        return BluePhysicsQueryResult::Failed;

    const JPH::RVec3 start(
        query.start[0],
        query.start[1],
        query.start[2]);

    const JPH::Vec3 displacement(
        direction[0],
        direction[1],
        direction[2]);

    const JPH::RShapeCast cast(
        shapeResult.Get().GetPtr(),
        JPH::Vec3::sReplicate(1.0f),
        JPH::RMat44::sTranslation(start),
        displacement);

    JPH::ShapeCastSettings settings;
    settings.mReturnDeepestPoint = true;
    settings.mUseShrunkenShapeAndConvexRadius = false;

    // 与当前射线查询一致，接受地图三角形两侧的命中。
    // Match the current ray query's two-sided triangle policy.
    settings.mBackFaceModeTriangles =
        JPH::EBackFaceMode::CollideWithBackFaces;

    JPH::ClosestHitCollisionCollector<JPH::CastShapeCollector>
        collector;

    m_impl->physics->GetNarrowPhaseQuery().CastShape(
        cast,
        settings,
        start,
        collector,
        m_impl->worldBroadPhaseFilter,
        m_impl->worldObjectFilter,
        m_impl->bodyFilter);

    BlueWorldBoxHit result{};
    result.size = static_cast<uint32_t>(sizeof(result));
    result.fraction = 1.0f;

    for (int axis = 0; axis < 3; ++axis)
        result.center[axis] = query.end[axis];

    if (!collector.HadHit())
    {
        *output = result;
        return BluePhysicsQueryResult::Ok;
    }

    const JPH::ShapeCastResult& hit = collector.mHit;

    if (!std::isfinite(hit.mFraction) ||
        !std::isfinite(hit.mPenetrationDepth) ||
        hit.mFraction < 0.0f ||
        hit.mFraction > 1.0f)
    {
        return BluePhysicsQueryResult::Failed;
    }

    result.hit = 1;
    result.fraction = hit.mFraction;

    const JPH::RVec3 center =
        start + hit.mFraction * displacement;

    result.center[0] = static_cast<float>(center.GetX());
    result.center[1] = static_cast<float>(center.GetY());
    result.center[2] = static_cast<float>(center.GetZ());

    // Jolt 的 penetration axis 指向移动形状到目标形状，
    // 对外返回相反方向的分离法线。
    // Return the separating normal opposite Jolt's penetration axis.
    const double nx = -static_cast<double>(
        hit.mPenetrationAxis.GetX());

    const double ny = -static_cast<double>(
        hit.mPenetrationAxis.GetY());

    const double nz = -static_cast<double>(
        hit.mPenetrationAxis.GetZ());

    const double normalLengthSquared =
        nx * nx + ny * ny + nz * nz;

    if (std::isfinite(normalLengthSquared) &&
        normalLengthSquared > 1.0e-12)
    {
        const double inverseLength =
            1.0 / std::sqrt(normalLengthSquared);

        result.normal[0] =
            static_cast<float>(nx * inverseLength);
        result.normal[1] =
            static_cast<float>(ny * inverseLength);
        result.normal[2] =
            static_cast<float>(nz * inverseLength);

        result.flags |= BLUE_BOX_HAS_NORMAL;
    }

    result.penetrationDepth =
        hit.mPenetrationDepth > 0.0f
            ? hit.mPenetrationDepth
            : 0.0f;

    if (hit.mFraction == 0.0f &&
        hit.mPenetrationDepth > 0.0f)
    {
        result.flags |= BLUE_BOX_INITIAL_PENETRATION;
    }

    *output = result;
    return BluePhysicsQueryResult::Ok;
}

BluePhysicsQueryResult StandaloneMovementBridge::OverlapWorldBox(
    const BlueWorldBoxOverlap* input,
    BlueWorldBoxOverlapHit* output) const
{
    if (!input ||
        input->size != sizeof(BlueWorldBoxOverlap) ||
        !output ||
        output->size != sizeof(BlueWorldBoxOverlapHit))
    {
        return BluePhysicsQueryResult::InvalidArgument;
    }

    const BlueWorldBoxOverlap query = *input;

    if (!std::isfinite(query.penetrationThreshold) ||
        query.penetrationThreshold < 0.0f)
    {
        return BluePhysicsQueryResult::InvalidArgument;
    }

    const double maximum =
        static_cast<double>((std::numeric_limits<float>::max)());

    for (int axis = 0; axis < 3; ++axis)
    {
        if (!std::isfinite(query.center[axis]) ||
            !std::isfinite(query.halfExtents[axis]) ||
            query.halfExtents[axis] <= 0.0f)
        {
            return BluePhysicsQueryResult::InvalidArgument;
        }

        const double center = query.center[axis];
        const double extent = query.halfExtents[axis];

        if (center - extent < -maximum ||
            center + extent > maximum)
        {
            return BluePhysicsQueryResult::InvalidArgument;
        }
    }

    if (!m_impl ||
        !m_impl->initialized ||
        !m_impl->physics)
    {
        return BluePhysicsQueryResult::NotReady;
    }

    JPH::BoxShapeSettings shapeSettings(
        JPH::Vec3(
            query.halfExtents[0],
            query.halfExtents[1],
            query.halfExtents[2]),
        0.0f);

    const auto shapeResult = shapeSettings.Create();

    if (shapeResult.HasError())
        return BluePhysicsQueryResult::Failed;

    const JPH::RVec3 center(
        query.center[0],
        query.center[1],
        query.center[2]);

    JPH::CollideShapeSettings settings;
    settings.mMaxSeparationDistance = 0.0f;
    settings.mBackFaceMode =
        JPH::EBackFaceMode::CollideWithBackFaces;

    // CollideShape 的 closest collector 会选择最深穿透结果。
    // For overlap results this collector selects the deepest penetration.
    JPH::ClosestHitCollisionCollector<JPH::CollideShapeCollector>
        collector;

    m_impl->physics->GetNarrowPhaseQuery().CollideShape(
        shapeResult.Get().GetPtr(),
        JPH::Vec3::sReplicate(1.0f),
        JPH::RMat44::sTranslation(center),
        settings,
        center,
        collector,
        m_impl->worldBroadPhaseFilter,
        m_impl->worldObjectFilter,
        m_impl->bodyFilter);

    BlueWorldBoxOverlapHit result{};
    result.size = static_cast<uint32_t>(sizeof(result));

    if (!collector.HadHit())
    {
        *output = result;
        return BluePhysicsQueryResult::Ok;
    }

    const JPH::CollideShapeResult& hit = collector.mHit;

    if (!std::isfinite(hit.mPenetrationDepth))
        return BluePhysicsQueryResult::Failed;

    result.contact = 1;

    result.penetrationDepth =
        hit.mPenetrationDepth > 0.0f
            ? hit.mPenetrationDepth
            : 0.0f;

    result.penetrating =
        result.penetrationDepth > query.penetrationThreshold
            ? 1u : 0u;

    const double nx =
        -static_cast<double>(hit.mPenetrationAxis.GetX());
    const double ny =
        -static_cast<double>(hit.mPenetrationAxis.GetY());
    const double nz =
        -static_cast<double>(hit.mPenetrationAxis.GetZ());

    const double lengthSquared =
        nx * nx + ny * ny + nz * nz;

    if (std::isfinite(lengthSquared) &&
        lengthSquared > 1.0e-12)
    {
        const double inverseLength =
            1.0 / std::sqrt(lengthSquared);

        result.normal[0] =
            static_cast<float>(nx * inverseLength);
        result.normal[1] =
            static_cast<float>(ny * inverseLength);
        result.normal[2] =
            static_cast<float>(nz * inverseLength);

        result.flags |= BLUE_BOX_HAS_NORMAL;
    }

    *output = result;
    return BluePhysicsQueryResult::Ok;
}

BluePhysicsQueryResult StandaloneMovementBridge::QueryWorldPoint(
    const BlueWorldPointQuery* input,
    BlueWorldPointHit* output) const
{
    if (!input ||
        input->size != sizeof(BlueWorldPointQuery) ||
        !output ||
        output->size != sizeof(BlueWorldPointHit))
    {
        return BluePhysicsQueryResult::InvalidArgument;
    }

    const BlueWorldPointQuery query = *input;

    for (int axis = 0; axis < 3; ++axis)
    {
        if (!std::isfinite(query.position[axis]))
            return BluePhysicsQueryResult::InvalidArgument;
    }

    if (!m_impl ||
        !m_impl->initialized ||
        !m_impl->physics)
    {
        return BluePhysicsQueryResult::NotReady;
    }

    JPH::AnyHitCollisionCollector<JPH::CollidePointCollector>
        collector;

    m_impl->physics->GetNarrowPhaseQuery().CollidePoint(
        JPH::RVec3(
            query.position[0],
            query.position[1],
            query.position[2]),
        collector,
        m_impl->worldBroadPhaseFilter,
        m_impl->worldObjectFilter,
        m_impl->bodyFilter);

    BlueWorldPointHit result{};
    result.size = static_cast<uint32_t>(sizeof(result));
    result.hit = collector.HadHit() ? 1u : 0u;

    // 当前世界使用 MeshShape，没有证明它构成闭合实体体积。
    // Do not claim reliable solid-volume classification for this mesh.
    result.flags = BLUE_POINT_UNVERIFIED_MESH_VOLUME;

    *output = result;
    return BluePhysicsQueryResult::Ok;
}
