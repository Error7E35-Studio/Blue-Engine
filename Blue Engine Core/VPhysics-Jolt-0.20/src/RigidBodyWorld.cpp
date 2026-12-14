// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

// Jolt 实现全部留在物理 DLL；服务端环境与编辑器/独立移动世界分开计时。
// Jolt stays in this DLL; server environments step independently of standalone movement.
#include "BlueRigidBodyAPI.h"
#include "BlueRigidContactQueryAPI.h"
#include "BlueRigidJointAPI.h"
#include "BlueShapeSweepAPI.h"
#include <Jolt/Jolt.h>

#include <Jolt/Core/Factory.h>
#include <Jolt/Core/JobSystemSingleThreaded.h>
#include <Jolt/Core/TempAllocator.h>
#include <Jolt/Physics/Body/BodyCreationSettings.h>
#include <Jolt/Physics/Body/BodyLock.h>
#include <Jolt/Physics/Body/BodyLockMulti.h>
#include <Jolt/Physics/Collision/ContactListener.h>
#include <Jolt/Physics/Collision/CastResult.h>
#include <Jolt/Physics/Collision/CollisionCollectorImpl.h>
#include <Jolt/Physics/Collision/CollidePointResult.h>
#include <Jolt/Physics/Collision/CollideShape.h>
#include <Jolt/Physics/Collision/RayCast.h>
#include <Jolt/Physics/Collision/ShapeCast.h>
#include <Jolt/Physics/Collision/TransformedShape.h>
#include <Jolt/Physics/Collision/Shape/BoxShape.h>
#include <Jolt/Physics/Collision/Shape/ConvexHullShape.h>
#include <Jolt/Physics/Collision/Shape/MeshShape.h>
#include <Jolt/Physics/Collision/Shape/RotatedTranslatedShape.h>
#include <Jolt/Physics/Collision/Shape/SphereShape.h>
#include <Jolt/Physics/Collision/Shape/StaticCompoundShape.h>
#include <Jolt/Physics/PhysicsSystem.h>
#include <Jolt/Physics/Constraints/SixDOFConstraint.h>
#include <Jolt/Physics/Vehicle/VehicleCollisionTester.h>
#include <Jolt/Physics/Vehicle/VehicleConstraint.h>
#include <Jolt/Physics/Vehicle/WheeledVehicleController.h>
#include <Jolt/RegisterTypes.h>
#include <algorithm>
#include <cmath>
#include <map>
#include <memory>
#include <mutex>
#include <vector>

namespace
{
using R = BlueEntityResult;
class Layers final : public JPH::BroadPhaseLayerInterface
{
  public:
    JPH::uint GetNumBroadPhaseLayers() const override
    {
        return 2;
    }
    JPH::BroadPhaseLayer GetBroadPhaseLayer(JPH::ObjectLayer layer) const override
    {
        return JPH::BroadPhaseLayer(layer);
    }
};
class Pairs final : public JPH::ObjectLayerPairFilter
{
  public:
    bool ShouldCollide(JPH::ObjectLayer a, JPH::ObjectLayer b) const override
    {
        return a || b;
    }
};
class BroadPairs final : public JPH::ObjectVsBroadPhaseLayerFilter
{
  public:
    bool ShouldCollide(JPH::ObjectLayer a, JPH::BroadPhaseLayer b) const override
    {
        return a || b.GetValue();
    }
};
JPH::Vec3 Vector(const float *p)
{
    return {p[0], p[1], p[2]};
}
void Vector(JPH::Vec3Arg p, float *out)
{
    out[0] = p.GetX();
    out[1] = p.GetY();
    out[2] = p.GetZ();
}
bool Finite(const float *values, size_t count)
{
    for (size_t n = 0; n < count; ++n)
        if (!std::isfinite(values[n]))
            return false;
    return true;
}
JPH::Quat Rotation(const float *p)
{
    return JPH::Quat(p[0], p[1], p[2], p[3]).Normalized();
}
struct Body
{
    JPH::BodyID native;
    BlueRigidBodyState state{};
};
struct Vehicle
{
    uint64_t body = 0;
    JPH::Ref<JPH::VehicleConstraint> constraint;
    JPH::Ref<JPH::VehicleCollisionTester> tester;
};
struct JointGroup { BlueRigidJointGroup policy{}; uint32_t badTicks=0; };
struct Joint {
    BlueRigidJointDefinition definition{};
    JPH::Ref<JPH::SixDOFConstraint> constraint;
};
struct World final : public JPH::ContactListener
{
    std::recursive_mutex mutex;
    Layers layers;
    Pairs pairs;
    BroadPairs broad;
    JPH::TempAllocatorImpl allocator{32 * 1024 * 1024};
    JPH::JobSystemSingleThreaded jobs{1024};
    JPH::PhysicsSystem physics;
    JPH::RefConst<JPH::Shape> worldShape;
    std::map<uint64_t, Body> bodies;
    std::map<uint64_t, Vehicle> vehicles;
    std::map<uint64_t, JointGroup> jointGroups;
    std::map<uint64_t, Joint> joints;
    uint64_t nextJoint=1, nextJointGroup=1;
    uint64_t nextVehicle = 1;
    std::vector<BlueRigidContact> contacts;
    std::map<JPH::SubShapeIDPair, std::vector<BlueRigidContact>> cachedContacts;
    std::vector<std::pair<JPH::SubShapeIDPair, uint32_t>> contactKeys;
    uint64_t contactGeneration = 0;
    uint64_t next = 1;
    BlueRigidCollisionFilter filter = nullptr;
    void *user = nullptr;
    World()
    {
        physics.Init(8192, 0, 32768, 16384, layers, broad, pairs);
        // This ABI keeps Source distances/velocities in inches. Convert Jolt's
        // meter-based sleep and contact-cache thresholds to the same units;
        // otherwise resting stacks keep simulating and rebuilding contacts.
        // Keep the existing geometric contact/slop tolerances: changing them
        // would also change the visible gaps and penetration of Source props.
        constexpr float inchesPerMeter = 1.f / 0.0254f;
        constexpr float squareInchesPerSquareMeter = inchesPerMeter * inchesPerMeter;
        auto settings = physics.GetPhysicsSettings();
        settings.mPointVelocitySleepThreshold *= inchesPerMeter;
        settings.mBodyPairCacheMaxDeltaPositionSq *= squareInchesPerSquareMeter;
        settings.mContactPointPreserveLambdaMaxDistSq *= squareInchesPerSquareMeter;
        physics.SetPhysicsSettings(settings);
        physics.SetContactListener(this);
        physics.SetGravity({0, 0, -600});
    }
    ~World()
    {
        for (auto &entry : joints) physics.RemoveConstraint(entry.second.constraint);
        joints.clear();
        for (auto &entry : vehicles)
        {
            physics.RemoveStepListener(entry.second.constraint);
            physics.RemoveConstraint(entry.second.constraint);
        }
        vehicles.clear();
        auto &api = physics.GetBodyInterface();
        for (const auto &entry : bodies)
        {
            api.RemoveBody(entry.second.native);
            api.DestroyBody(entry.second.native);
        }
    }
    JPH::ValidateResult OnContactValidate(const JPH::Body &a, const JPH::Body &b, JPH::RVec3Arg,
                                          const JPH::CollideShapeResult &) override
    {
        const auto ia = bodies.find(a.GetUserData()), ib = bodies.find(b.GetUserData());
        if (ia == bodies.end() || ib == bodies.end() || !(ia->second.state.flags & BlueRigidCollision) ||
            !(ib->second.state.flags & BlueRigidCollision))
            return JPH::ValidateResult::RejectAllContactsForThisBodyPair;
        if (filter && !filter(user, a.GetUserData(), b.GetUserData()))
            return JPH::ValidateResult::RejectAllContactsForThisBodyPair;
        return JPH::ValidateResult::AcceptAllContactsForThisBodyPair;
    }
    void Record(const JPH::Body &a, const JPH::Body &b, const JPH::ContactManifold &manifold)
    {
        const JPH::SubShapeIDPair key(a.GetID(), manifold.mSubShapeID1, b.GetID(), manifold.mSubShapeID2);
        auto &points = cachedContacts[key];
        points.clear();
        for (JPH::uint i = 0; i < manifold.mRelativeContactPointsOn1.size(); ++i)
        {
            BlueRigidContact contact{};
            contact.first = a.GetUserData();
            contact.second = b.GetUserData();
            const auto point = manifold.GetWorldSpaceContactPointOn1(i);
            Vector(JPH::Vec3(point), contact.position);
            Vector(manifold.mWorldSpaceNormal, contact.normal);
            Vector(a.GetPointVelocity(point) - b.GetPointVelocity(point), contact.relativeVelocity);
            contact.friction = std::sqrt((std::max)(0.f, a.GetFriction() * b.GetFriction()));
            points.push_back(contact);
        }
    }
    void OnContactAdded(const JPH::Body &a, const JPH::Body &b, const JPH::ContactManifold &m,
                        JPH::ContactSettings &) override
    {
        Record(a, b, m);
    }
    void OnContactPersisted(const JPH::Body &a, const JPH::Body &b, const JPH::ContactManifold &m,
                            JPH::ContactSettings &) override
    {
        Record(a, b, m);
    }
    void OnContactRemoved(const JPH::SubShapeIDPair &pair) override
    {
        cachedContacts.erase(pair);
    }
    void PublishContacts(float seconds)
    {
        contacts.clear();
        contactKeys.clear();
        ++contactGeneration;
        for (auto &manifold : cachedContacts)
            for (uint32_t i = 0; i < manifold.second.size(); ++i)
            {
                auto contact = manifold.second[i];
                JPH::Float3 impulse(0, 0, 0);
                physics.ReadAppliedContactImpulse(manifold.first, i, impulse);
                contact.normalForce = seconds > 0 ? impulse.x / seconds : 0;
                const auto normal = Vector(contact.normal), velocity = Vector(contact.relativeVelocity);
                const auto tangent = normal.GetNormalizedPerpendicular();
                contact.energy = std::abs(impulse.y * velocity.Dot(tangent) +
                                          impulse.z * velocity.Dot(normal.Cross(tangent)));
                contact.token = (contactGeneration << 32) | uint64_t(contacts.size() + 1);
                contacts.push_back(contact);
                contactKeys.emplace_back(manifold.first, i);
            }
    }
};
template <class Function> R Use(void *value, Function function)
{
    if (!value)
        return R::InvalidHandle;
    try
    {
        auto &world = *static_cast<World *>(value);
        std::lock_guard<std::recursive_mutex> lock(world.mutex);
        return function(world);
    }
    catch (...)
    {
        return R::InternalError;
    }
}
JPH::RefConst<JPH::Shape> Mesh(const float *vertices, uint32_t count, const uint32_t *indices, uint32_t n)
{
    if (!vertices || !indices || !count || n < 3 || n % 3)
        return nullptr;
    JPH::TriangleList triangles;
    triangles.reserve(n / 3);
    for (uint32_t i = 0; i < n; i += 3)
    {
        if (indices[i] >= count || indices[i + 1] >= count || indices[i + 2] >= count)
            return nullptr;
        const auto a = Vector(vertices + 3 * indices[i]), b = Vector(vertices + 3 * indices[i + 1]),
                   c = Vector(vertices + 3 * indices[i + 2]);
        if ((b - a).Cross(c - a).LengthSq() > 1e-10f)
            triangles.emplace_back(a, b, c);
    }
    auto result = JPH::MeshShapeSettings(triangles).Create();
    return result.IsValid() ? result.Get() : nullptr;
}
R __cdecl Create(const BlueWorldMeshData *mesh, void **output)
{
    if (!output)
        return R::InvalidArgument;
    *output = nullptr;
    try
    {
        JPH::RegisterDefaultAllocator();
        if (!JPH::Factory::sInstance)
        {
            JPH::Factory::sInstance = new JPH::Factory();
            JPH::RegisterTypes();
        }
        auto world = std::make_unique<World>();
        if (mesh)
        {
            if (mesh->size != sizeof(*mesh) || !mesh->vertices || !mesh->indices)
                return R::InvalidArgument;
            std::vector<float> vertices;
            vertices.reserve(size_t(mesh->vertexCount) * 3);
            for (uint32_t i = 0; i < mesh->vertexCount; ++i)
                vertices.insert(vertices.end(), mesh->vertices[i].pos, mesh->vertices[i].pos + 3);
            world->worldShape = Mesh(vertices.data(), mesh->vertexCount, mesh->indices, mesh->indexCount);
            if (!world->worldShape)
                return R::InvalidArgument;
        }
        *output = world.release();
        return R::Ok;
    }
    catch (...)
    {
        return R::InternalError;
    }
}
R __cdecl Destroy(void *world)
{
    if (!world)
        return R::InvalidHandle;
    delete static_cast<World *>(world);
    return R::Ok;
}
R __cdecl Gravity(void *value, const float *gravity)
{
    if (!gravity || !Finite(gravity, 3))
        return R::InvalidArgument;
    return Use(value, [&](World &w) {
        w.physics.SetGravity(Vector(gravity));
        return R::Ok;
    });
}
void UpdateJoints(World &, float);
R __cdecl Step(void *value, float seconds)
{
    if (!std::isfinite(seconds) || seconds < 0 || seconds > 1)
        return R::InvalidArgument;
    return Use(value, [&](World &w) {
        const int steps = (std::max)(1, int(std::ceil(seconds / .015f)));
        if (seconds > 0 &&
            w.physics.Update(seconds, steps, &w.allocator, &w.jobs) != JPH::EPhysicsUpdateError::None)
            return R::InternalError;
        w.PublishContacts(seconds / steps);
        UpdateJoints(w, seconds);
        return R::Ok;
    });
}
JPH::RefConst<JPH::Shape> MakeShape(World *w, const BlueRigidShape *shape, unsigned depth = 0)
{
    if (!shape || shape->size != sizeof(*shape) || depth > 8)
        return nullptr;
    JPH::RefConst<JPH::Shape> native;
    if (shape->kind == BlueRigidWorld)
        native = w ? w->worldShape : nullptr;
    else if (shape->kind == BlueRigidBox)
    {
        auto half = (Vector(shape->maxs) - Vector(shape->mins)) * .5f;
        if (half.GetX() <= 0 || half.GetY() <= 0 || half.GetZ() <= 0)
            return nullptr;
        auto box = JPH::BoxShapeSettings(
                       half, (std::min)({.05f, half.GetX() * .1f, half.GetY() * .1f, half.GetZ() * .1f}))
                       .Create();
        if (!box.IsValid())
            return nullptr;
        auto centered = JPH::RotatedTranslatedShapeSettings((Vector(shape->mins) + Vector(shape->maxs)) * .5f,
                                                            JPH::Quat::sIdentity(), box.Get())
                            .Create();
        if (centered.IsValid())
            native = centered.Get();
    }
    else if (shape->kind == BlueRigidSphere && shape->radius > 0)
        native = new JPH::SphereShape(shape->radius);
    else if (shape->kind == BlueRigidHull && shape->vertices && shape->vertexCount >= 4)
    {
        JPH::Array<JPH::Vec3> vertices;
        for (uint32_t i = 0; i < shape->vertexCount; ++i)
            vertices.push_back(Vector(shape->vertices + i * 3));
        auto hull = JPH::ConvexHullShapeSettings(vertices).Create();
        if (hull.IsValid())
            native = hull.Get();
    }
    else if (shape->kind == BlueRigidMesh)
        native = Mesh(shape->vertices, shape->vertexCount, shape->indices, shape->indexCount);
    else if (shape->kind == BlueRigidCompound && shape->children && shape->childCount &&
             shape->childCount < 8192)
    {
        JPH::StaticCompoundShapeSettings compound;
        for (uint32_t i = 0; i < shape->childCount; ++i)
        {
            auto child = MakeShape(w, shape->children + i, depth + 1);
            if (!child)
                return nullptr;
            compound.AddShape(JPH::Vec3::sZero(), JPH::Quat::sIdentity(), child);
        }
        auto result = compound.Create();
        if (result.IsValid())
            native = result.Get();
    }
    return native;
}
R __cdecl CreateBody(void *value, const BlueRigidShape *shape, const BlueRigidBodyState *state,
                     uint64_t *output)
{
    if (!shape || shape->size != sizeof(*shape) || !state || state->size != sizeof(*state) || !output ||
        !Finite(state->position, 3) || !Finite(state->rotation, 4) || !Finite(state->velocity, 3) ||
        !Finite(state->angularVelocity, 3) || !std::isfinite(state->mass) || state->mass < 0)
        return R::InvalidArgument;
    *output = 0;
    return Use(value, [&](World &w) {
        auto native = MakeShape(&w, shape);
        if (!native)
            return R::InvalidArgument;
        const auto motion = state->flags & BlueRigidStatic      ? JPH::EMotionType::Static
                            : state->flags & BlueRigidKinematic ? JPH::EMotionType::Kinematic
                                                                : JPH::EMotionType::Dynamic;
        if (native->MustBeStatic() && motion != JPH::EMotionType::Static)
            return R::InvalidArgument;
        JPH::BodyCreationSettings settings(native, JPH::RVec3(Vector(state->position)),
                                           Rotation(state->rotation), motion,
                                           motion == JPH::EMotionType::Static ? 0 : 1);
        settings.mAllowDynamicOrKinematic = motion != JPH::EMotionType::Static;
        settings.mLinearVelocity = Vector(state->velocity);
        settings.mAngularVelocity = Vector(state->angularVelocity);
        settings.mLinearDamping = state->linearDamping;
        settings.mAngularDamping = state->angularDamping;
        settings.mFriction = state->friction;
        settings.mRestitution = state->restitution;
        settings.mGravityFactor = state->flags & BlueRigidGravity ? 1.f : 0.f;
        settings.mIsSensor = (state->flags & BlueRigidSensor) != 0;
        settings.mUserData = w.next;
        settings.mMaxLinearVelocity = 10000;
        settings.mMaxAngularVelocity = 200;
        if (motion != JPH::EMotionType::Static)
        {
            if (state->mass <= 0)
                return R::InvalidArgument;
            settings.mOverrideMassProperties = JPH::EOverrideMassProperties::CalculateInertia;
            settings.mMassPropertiesOverride.mMass = state->mass;
        }
        auto id = w.physics.GetBodyInterface().CreateAndAddBody(
            settings, state->active ? JPH::EActivation::Activate : JPH::EActivation::DontActivate);
        if (id.IsInvalid())
            return R::InternalError;
        const auto handle = w.next++;
        w.bodies.emplace(handle, Body{id, *state});
        *output = handle;
        return R::Ok;
    });
}
R __cdecl DestroyBody(void *value, uint64_t handle)
{
    return Use(value, [&](World &w) {
        auto it = w.bodies.find(handle);
        if (it == w.bodies.end())
            return R::InvalidHandle;
        for (const auto &vehicle : w.vehicles)
            if (vehicle.second.body == handle)
                return R::InvalidArgument;
        auto &api = w.physics.GetBodyInterface();
        for(auto joint=w.joints.begin();joint!=w.joints.end();)
            if(joint->second.definition.first==handle||joint->second.definition.second==handle){
                w.physics.RemoveConstraint(joint->second.constraint);joint=w.joints.erase(joint);
            }else ++joint;
        api.RemoveBody(it->second.native);
        api.DestroyBody(it->second.native);
        w.bodies.erase(it);
        return R::Ok;
    });
}
R __cdecl ReadBody(void *value, uint64_t handle, BlueRigidBodyState *output)
{
    if (!output || output->size != sizeof(*output))
        return R::InvalidArgument;
    return Use(value, [&](World &w) {
        auto it = w.bodies.find(handle);
        if (it == w.bodies.end())
            return R::InvalidHandle;
        auto state = it->second.state;
        // Read one coherent body snapshot under one lock instead of locking
        // position, both velocities, activity and inertia independently.
        JPH::BodyLockRead lock(w.physics.GetBodyLockInterface(), it->second.native);
        if (!lock.Succeeded())
            return R::InvalidHandle;
        const auto &body = lock.GetBody();
        const auto rotation = body.GetRotation();
        Vector(JPH::Vec3(body.GetPosition()), state.position);
        state.rotation[0] = rotation.GetX();
        state.rotation[1] = rotation.GetY();
        state.rotation[2] = rotation.GetZ();
        state.rotation[3] = rotation.GetW();
        Vector(body.GetLinearVelocity(), state.velocity);
        Vector(body.GetAngularVelocity(), state.angularVelocity);
        state.active = body.IsActive();
        Vector(body.GetShape()->GetCenterOfMass(), state.center);
        if (!(state.flags & BlueRigidStatic))
        {
            const auto inverse = body.GetMotionPropertiesUnchecked()->GetInverseInertiaDiagonal();
            for (int i = 0; i < 3; ++i)
                state.inertia[i] = inverse[i] > 0 ? 1.f / inverse[i] : 0;
        }
        *output = state;
        return R::Ok;
    });
}
R __cdecl WriteBody(void *value, uint64_t handle, uint32_t fields, const BlueRigidBodyState *state)
{
    if (!state || state->size != sizeof(*state))
        return R::InvalidArgument;
    return Use(value, [&](World &w) {
        auto it = w.bodies.find(handle);
        if (it == w.bodies.end())
            return R::InvalidHandle;
        auto &stored = it->second;
        auto &api = w.physics.GetBodyInterface();
        auto id = stored.native;
        if (fields & BlueRigidPose)
            api.SetPositionAndRotation(id, JPH::RVec3(Vector(state->position)), Rotation(state->rotation),
                                       JPH::EActivation::DontActivate);
        if (fields & BlueRigidVelocity)
        {
            api.SetLinearVelocity(id, Vector(state->velocity));
            api.SetAngularVelocity(id, Vector(state->angularVelocity));
        }
        if (fields & BlueRigidProperties)
        {
            api.SetFriction(id, state->friction);
            api.SetRestitution(id, state->restitution);
            JPH::BodyLockWrite lock(w.physics.GetBodyLockInterface(), id);
            if (lock.Succeeded() && lock.GetBody().GetMotionProperties())
            {
                auto *motion = lock.GetBody().GetMotionProperties();
                motion->SetLinearDamping(state->linearDamping);
                motion->SetAngularDamping(state->angularDamping);
                if (state->mass > 0 && state->mass != stored.state.mass)
                {
                    // Property updates must preserve an explicitly authored inertia tensor.
                    // A mass change scales it uniformly, keeping its principal frame.
                    const float ratio = stored.state.mass / state->mass;
                    motion->SetInverseMass(1.f / state->mass);
                    motion->SetInverseInertia(motion->GetInverseInertiaDiagonal() * ratio,
                                              motion->GetInertiaRotation());
                }
            }
            stored.state.mass = state->mass;
            stored.state.friction = state->friction;
            stored.state.restitution = state->restitution;
            stored.state.linearDamping = state->linearDamping;
            stored.state.angularDamping = state->angularDamping;
        }
        if (fields & BlueRigidOptions)
        {
            if (!(state->flags & BlueRigidStatic))
            {
                const bool frozen = !(state->flags & BlueRigidMotion);
                api.SetMotionType(id,
                                  frozen || (state->flags & BlueRigidKinematic) ? JPH::EMotionType::Kinematic
                                                                                : JPH::EMotionType::Dynamic,
                                  JPH::EActivation::DontActivate);
                if (frozen)
                {
                    api.SetLinearVelocity(id, JPH::Vec3::sZero());
                    api.SetAngularVelocity(id, JPH::Vec3::sZero());
                }
                api.SetGravityFactor(id, state->flags & BlueRigidGravity ? 1.f : 0.f);
            }
            api.InvalidateContactCache(id);
            stored.state.flags = state->flags;
            stored.state.contents = state->contents;
            JPH::BodyLockWrite lock(w.physics.GetBodyLockInterface(), id);
            if (lock.Succeeded())
                lock.GetBody().SetIsSensor((state->flags & BlueRigidSensor) != 0);
        }
        if (fields & BlueRigidInertia)
        {
            if (!Finite(state->inertia, 3) || state->inertia[0] < 0 || state->inertia[1] < 0 ||
                state->inertia[2] < 0)
                return R::InvalidArgument;
            JPH::BodyLockWrite lock(w.physics.GetBodyLockInterface(), id);
            if (lock.Succeeded() && lock.GetBody().GetMotionPropertiesUnchecked())
            {
                float inverse[3];
                for (int i = 0; i < 3; ++i)
                    inverse[i] = state->inertia[i] > 0 ? 1.f / state->inertia[i] : 0;
                auto *motion = lock.GetBody().GetMotionPropertiesUnchecked();
                motion->SetInverseInertia(Vector(inverse), motion->GetInertiaRotation());
            }
        }
        if (fields & BlueRigidWake)
            api.ActivateBody(id);
        if (fields & BlueRigidSleep)
            api.DeactivateBody(id);
        return R::Ok;
    });
}
R __cdecl Impulse(void *value, uint64_t handle, const float *linear, const float *angular, const float *point)
{
    if ((linear && !Finite(linear, 3)) || (angular && !Finite(angular, 3)) || (point && !Finite(point, 3)))
        return R::InvalidArgument;
    return Use(value, [&](World &w) {
        auto it = w.bodies.find(handle);
        if (it == w.bodies.end())
            return R::InvalidHandle;
        auto &api = w.physics.GetBodyInterface();
        if (linear)
        {
            if (point)
                api.AddImpulse(it->second.native, Vector(linear), JPH::RVec3(Vector(point)));
            else
                api.AddImpulse(it->second.native, Vector(linear));
        }
        if (angular)
            api.AddAngularImpulse(it->second.native, Vector(angular));
        return R::Ok;
    });
}
R __cdecl Contacts(void *value, BlueRigidContact *output, uint32_t capacity, uint32_t *count)
{
    if (!count || (capacity && !output))
        return R::InvalidArgument;
    return Use(value, [&](World &w) {
        *count = uint32_t(w.contacts.size());
        if (capacity < w.contacts.size())
            return R::BufferTooSmall;
        std::copy(w.contacts.begin(), w.contacts.end(), output);
        return R::Ok;
    });
}
R __cdecl ContactsForBody(void *value, uint64_t body, BlueRigidContact *output,
                          uint32_t capacity, uint32_t *count)
{
    if (!count || (capacity && !output))
        return R::InvalidArgument;
    *count = 0;
    return Use(value, [&](World &w) {
        const auto found = w.bodies.find(body);
        if (found == w.bodies.end())
            return R::InvalidHandle;
        for (const auto &contact : w.contacts)
            if (contact.first == body || contact.second == body)
            {
                if (*count < capacity)
                    output[*count] = contact;
                ++*count;
            }
        return *count > capacity ? R::BufferTooSmall : R::Ok;
    });
}
R __cdecl Filter(void *value, BlueRigidCollisionFilter filter, void *user)
{
    return Use(value, [&](World &w) {
        w.filter = filter;
        w.user = user;
        return R::Ok;
    });
}
R __cdecl Buoyancy(void *value, uint64_t handle, const float *plane, const float *flow, float ratio,
                   float damping, float seconds)
{
    if (!plane || !flow || !Finite(plane, 4) || !Finite(flow, 3) || !std::isfinite(ratio) || ratio < 0 ||
        !std::isfinite(damping) || damping < 0 || !std::isfinite(seconds) || seconds <= 0)
        return R::InvalidArgument;
    return Use(value, [&](World &w) {
        auto it = w.bodies.find(handle);
        if (it == w.bodies.end())
            return R::InvalidHandle;
        const auto normal = Vector(plane);
        const float length = normal.Length();
        if (length < 1e-5f)
            return R::InvalidArgument;
        auto &api = w.physics.GetBodyInterface();
        api.ActivateBody(it->second.native);
        JPH::BodyLockWrite lock(w.physics.GetBodyLockInterface(), it->second.native);
        if (!lock.Succeeded())
            return R::InvalidHandle;
        auto &body = lock.GetBody();
        if (body.GetMotionType() != JPH::EMotionType::Dynamic)
            return R::Ok;
        body.ApplyBuoyancyImpulse(JPH::RVec3(normal * (plane[3] / (length * length))), normal / length, ratio,
                                  damping, damping, Vector(flow), w.physics.GetGravity(), seconds);
        return R::Ok;
    });
}
R __cdecl Move(void *value, uint64_t handle, const BlueRigidBodyState *target, float seconds)
{
    if (!target || target->size != sizeof(*target) || !Finite(target->position, 3) ||
        !Finite(target->rotation, 4) || !std::isfinite(seconds) || seconds <= 0)
        return R::InvalidArgument;
    return Use(value, [&](World &w) {
        auto it = w.bodies.find(handle);
        if (it == w.bodies.end())
            return R::InvalidHandle;
        auto &api = w.physics.GetBodyInterface();
        if (!(it->second.state.flags & BlueRigidKinematic))
            return R::InvalidArgument;
        api.MoveKinematic(it->second.native, JPH::RVec3(Vector(target->position)), Rotation(target->rotation),
                          seconds);
        return R::Ok;
    });
}
#include "RigidVehicleWorld.inl"
R __cdecl ContactEdit(void *value, uint64_t token, uint32_t action)
{
    return Use(value, [&](World &w) {
        const uint64_t index = (token & 0xffffffffu) - 1;
        if ((token >> 32) != w.contactGeneration || index >= w.contactKeys.size())
            return R::InvalidHandle;
        const auto &key = w.contactKeys[size_t(index)];
        if (action == 0)
        {
            w.physics.ClearAppliedContactFriction(key.first, key.second);
            return R::Ok;
        }
        if (action != 1)
            return R::InvalidArgument;
        auto &api = w.physics.GetBodyInterface();
        api.InvalidateContactCache(key.first.GetBody1ID());
        api.InvalidateContactCache(key.first.GetBody2ID());
        return R::Ok;
    });
}
#include "RigidJointControl.inl"
const BlueRigidBodyAPI api{sizeof(api),
                           1,
                           Create,
                           Destroy,
                           Gravity,
                           Step,
                           CreateBody,
                           DestroyBody,
                           ReadBody,
                           WriteBody,
                           Impulse,
                           Contacts,
                           Filter,
                           Buoyancy,
                           Move,
                           VehicleCreate,
                           VehicleDestroy,
                           VehicleInput,
                           VehicleRead,
                           VehicleWheel,
                           VehicleTuneWheel,
                           ContactEdit};
// 保留凸包叶子以合并精确的进出区间；不把复合形状压成包围盒。
// Keep convex leaves to merge exact entry/exit intervals, never collapse compounds to bounds.
std::mutex shapeQueryMutex;
using QueryLeaves = std::vector<JPH::RefConst<JPH::Shape>>;
std::map<uint64_t, QueryLeaves> queryShapes;
uint64_t nextQueryShape = 1;
bool CollectQueryShapes(const BlueRigidShape *shape, QueryLeaves &leaves, unsigned depth = 0)
{
    if (!shape || shape->size != sizeof(*shape) || depth > 8) return false;
    if (shape->kind == BlueRigidCompound)
    {
        if (!shape->children || !shape->childCount || shape->childCount > 8192) return false;
        for (uint32_t i = 0; i < shape->childCount; ++i)
            if (!CollectQueryShapes(shape->children + i, leaves, depth + 1)) return false;
        return true;
    }
    if (shape->kind != BlueRigidBox && shape->kind != BlueRigidSphere && shape->kind != BlueRigidHull)
        return false;
    auto native = MakeShape(nullptr, shape);
    if (!native) return false;
    leaves.push_back(native);
    return true;
}
R __cdecl CreateQueryShape(const BlueRigidShape *shape, uint64_t *output)
{
    if (!output) return R::InvalidArgument;
    if (!JPH::Factory::sInstance) return R::NotReady;
    try
    {
        QueryLeaves leaves;
        if (!CollectQueryShapes(shape, leaves) || leaves.empty()) return R::InvalidArgument;
        std::lock_guard lock(shapeQueryMutex);
        const auto key = nextQueryShape++;
        queryShapes.emplace(key, std::move(leaves));
        *output = key;
        return R::Ok;
    }
    catch (...) { return R::InternalError; }
}
R __cdecl DestroyQueryShape(uint64_t shape)
{
    std::lock_guard lock(shapeQueryMutex);
    return queryShapes.erase(shape) ? R::Ok : R::NotReady;
}
R __cdecl CastQueryShape(const BlueShapeTraceQuery *query, BlueShapeTraceHit *output)
{
    if (!query || query->size != sizeof(*query) || !output || output->size != sizeof(*output) ||
        !Finite(query->start, 3) || !Finite(query->delta, 3) || !Finite(query->halfExtents, 3) ||
        !Finite(query->position, 3) || !Finite(query->rotation, 4)) return R::InvalidArgument;
    for (float value : query->halfExtents) if (value < 0) return R::InvalidArgument;
    const auto quaternion = JPH::Quat(query->rotation[0], query->rotation[1], query->rotation[2], query->rotation[3]);
    if (quaternion.LengthSq() < 1e-12f) return R::InvalidArgument;
    try
    {
        QueryLeaves leaves;
        {
            std::lock_guard lock(shapeQueryMutex);
            const auto found = queryShapes.find(query->shape);
            if (found == queryShapes.end()) return R::NotReady;
            leaves = found->second;
        }
        const auto start = JPH::RVec3(Vector(query->start));
        const auto delta = Vector(query->delta);
        const auto end = start + delta;
        const auto rotation = quaternion.Normalized();
        const bool ray = query->halfExtents[0] == 0 && query->halfExtents[1] == 0 && query->halfExtents[2] == 0;
        JPH::RefConst<JPH::Shape> box;
        if (!ray)
        {
            auto half = JPH::Vec3::sMax(Vector(query->halfExtents), JPH::Vec3::sReplicate(1e-4f));
            box = new JPH::BoxShape(half, 0.f);
        }
        BlueShapeTraceHit result{};
        result.size = sizeof(result);
        result.fraction = 1;
        struct Interval { float entry, exit; };
        std::vector<Interval> intervals;
        for (const auto &shape : leaves)
        {
            const auto center = JPH::RVec3(Vector(query->position) + rotation * shape->GetCenterOfMass());
            const JPH::TransformedShape target(center, rotation, shape, JPH::BodyID());
            auto inside = [&](JPH::RVec3Arg point) {
                if (ray)
                {
                    JPH::AnyHitCollisionCollector<JPH::CollidePointCollector> hits;
                    target.CollidePoint(point, hits);
                    return hits.HadHit();
                }
                JPH::ClosestHitCollisionCollector<JPH::CollideShapeCollector> hits;
                JPH::CollideShapeSettings settings;
                settings.mMaxSeparationDistance = 0;
                target.CollideShape(box, JPH::Vec3::sReplicate(1), JPH::RMat44::sTranslation(point),
                                    settings, point, hits);
                return hits.HadHit() && hits.mHit.mPenetrationDepth > 1e-5f;
            };
            auto cast = [&](JPH::RVec3Arg origin, JPH::Vec3Arg direction, float &fraction,
                            JPH::Vec3 &normal, JPH::RVec3 &point) {
                if (ray)
                {
                    const JPH::RRayCast rayCast(origin, direction);
                    JPH::RayCastResult hit;
                    if (!target.CastRay(rayCast, hit)) return false;
                    fraction = hit.mFraction;
                    point = rayCast.GetPointOnRay(fraction);
                    if (fraction > 0) normal = target.GetWorldSpaceSurfaceNormal(hit.mSubShapeID2, point);
                    return true;
                }
                JPH::ClosestHitCollisionCollector<JPH::CastShapeCollector> hits;
                JPH::ShapeCastSettings settings;
                settings.mBackFaceModeConvex = JPH::EBackFaceMode::CollideWithBackFaces;
                settings.mReturnDeepestPoint = true;
                const JPH::RShapeCast sweep(box, JPH::Vec3::sReplicate(1), JPH::RMat44::sTranslation(origin), direction);
                target.CastShape(sweep, settings, origin, hits);
                if (!hits.HadHit()) return false;
                fraction = hits.mHit.mFraction;
                normal = -hits.mHit.mPenetrationAxis.NormalizedOr(JPH::Vec3::sZero());
                point = origin + hits.mHit.mContactPointOn2;
                return true;
            };
            const bool beginInside = inside(start), endInside = inside(end);
            float entry = 0, reverse = 0;
            JPH::Vec3 normal = JPH::Vec3::sZero();
            JPH::RVec3 point = start;
            if (!beginInside && !cast(start, delta, entry, normal, point)) continue;
            float exit = 1;
            if (!endInside)
            {
                JPH::Vec3 ignoredNormal = JPH::Vec3::sZero();
                JPH::RVec3 ignoredPoint = end;
                if (cast(end, -delta, reverse, ignoredNormal, ignoredPoint)) exit = 1.f - reverse;
                else if (beginInside) exit = 0;
            }
            intervals.push_back({entry, exit});
            if (!result.hit || entry < result.fraction)
            {
                result.hit = 1;
                result.fraction = entry;
                Vector(normal, result.normal);
                Vector(JPH::Vec3(point), result.point);
            }
            result.startInside |= beginInside ? 1u : 0u;
        }
        if (result.startInside)
        {
            std::sort(intervals.begin(), intervals.end(), [](const auto &a, const auto &b) { return a.entry < b.entry; });
            float reached = 0;
            for (const auto &interval : intervals)
            {
                if (interval.entry > reached + 1e-6f) break;
                reached = (std::max)(reached, interval.exit);
            }
            result.exitFraction = reached;
            result.allInside = reached >= 1.f ? 1u : 0u;
        }
        *output = result;
        return R::Ok;
    }
    catch (...) { return R::InternalError; }
}
const BlueShapeTraceAPI shapeTraceAPI{sizeof(BlueShapeTraceAPI), 1, CreateQueryShape, DestroyQueryShape, CastQueryShape};
#include "RigidShapeSweep.inl"
} // namespace
extern "C" __declspec(dllexport)
const BlueRigidBodyAPI *__cdecl VPhysicsJolt_GetRigidAPI(uint32_t version, uint32_t size)
{
    return version == api.version && size == api.size ? &api : nullptr;
}
extern "C" __declspec(dllexport)
const BlueRigidContactQueryAPI *__cdecl VPhysicsJolt_GetContactQueryAPI(uint32_t version, uint32_t size)
{
    static const BlueRigidContactQueryAPI api{sizeof(api), 1, ContactsForBody};
    return version == 1 && size == sizeof(api) ? &api : nullptr;
}
extern "C" __declspec(dllexport)
const BlueShapeTraceAPI *__cdecl VPhysicsJolt_GetShapeTraceAPI(uint32_t version, uint32_t size)
{
    return version == 1 && size == sizeof(BlueShapeTraceAPI) ? &shapeTraceAPI : nullptr;
}

extern "C" __declspec(dllexport)
const BlueShapeSweepAPI *__cdecl VPhysicsJolt_GetShapeSweepAPI(uint32_t version,uint32_t size){
    static const BlueShapeSweepAPI api{sizeof(BlueShapeSweepAPI),1,CastShapePair};
    return version==1&&size==sizeof(api)?&api:nullptr;
}
extern "C" __declspec(dllexport)
const BlueRigidJointAPI *__cdecl VPhysicsJolt_GetJointAPI(uint32_t version, uint32_t size)
{
    return version == 1 && size == sizeof(jointAPI) ? &jointAPI : nullptr;
}
extern "C" __declspec(dllexport)
const BlueShapeSupportAPI *__cdecl VPhysicsJolt_GetShapeSupportAPI(uint32_t version,uint32_t size){
    return version==1&&size==sizeof(supportAPI)?&supportAPI:nullptr;
}
