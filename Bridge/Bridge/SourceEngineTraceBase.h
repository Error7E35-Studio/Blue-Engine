// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once

// 从已配置 Source SDK 编译宏的 Bridge 编译单元包含。
// Include from a Bridge translation unit configured for the Source SDK.
#include "BlueTier0Binding.h"
#include "SourceEdictStore.h"
#include "SourceWorldBrushInfo.h"
#include "SourceEntityBoxTrace.h"
#include "SourceWorldTraceAdapter.h"

#include "const.h"
#include "gametrace.h"
#include "iserverunknown.h"
#include "engine/ICollideable.h"
#include "engine/IEngineTrace.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <atomic>
#include <cstring>
#include <limits>
#include <thread>
#include <vector>

namespace BlueSource
{
    // 降级路径只提示一次，避免每帧刷日志。
    // Degraded paths warn once instead of every frame.
    inline void WarnTraceOnce(const char* text)
    {
        static std::atomic<bool> reported{false};

        if (reported.exchange(true))
            return;

        BlueTier0Binding::Get().WriteText(BlueTier0LogLevel::Warning,
                                          "EngineTrace", text);
    }

    // 尚未完成的 SDK 方法继续保持纯虚，不能提前注册到接口工厂。
    // Unimplemented SDK methods remain pure virtual; do not register yet.
    class EngineTraceBase : public IEngineTrace
    {
    private:
        struct Candidate
        {
            int index = -1;
            int serial = 0;
            BlueEntityHandle blueHandle = 0;
            IServerUnknown* unknown = nullptr;
            Vector mins;
            Vector maxs;
        };

        // 查询期间禁止绑定或解绑，允许主线程嵌套查询。
        // Prevent rebinding during queries; allow owner-thread nesting.
        struct QueryGuard
        {
            EngineTraceBase& owner;

            explicit QueryGuard(EngineTraceBase& value)
                : owner(value)
            {
                owner.RequireOwner();
                ++owner.m_queryDepth;
            }

            ~QueryGuard()
            {
                --owner.m_queryDepth;
            }

            QueryGuard(const QueryGuard&) = delete;
            QueryGuard& operator=(const QueryGuard&) = delete;
        };

    public:
        EngineTraceBase() = default;

        EngineTraceBase(const EngineTraceBase&) = delete;
        EngineTraceBase& operator=(const EngineTraceBase&) = delete;

        // 借用现有 Server 实体表，不创建第二套实体。
        // Borrow the existing Server edict store.
        bool BindEdicts(EdictStore& store)
        {
            RequireOwner();

            if (m_queryDepth != 0 ||
                !store.At(0) ||
                (m_edicts && m_edicts != &store))
            {
                return false;
            }

            m_edicts = &store;
            return true;
        }

        // 必须在实体表销毁之前调用。
        // Call before destroying the edict store.
        bool UnbindEdicts()
        {
            RequireOwner();

            if (m_queryDepth != 0)
                return false;

            m_edicts = nullptr;
            return true;
        }

        bool GetBrushInfo(
            int brushIndex,
            CUtlVector<Vector4D>* planesOutput,
            int* contentsOutput) override
        {
            QueryGuard guard(*this);

            return GetWorldBrushInfo(
                brushIndex,
                planesOutput,
                contentsOutput);
        }

        void GetBrushesInAABB(
            const Vector& mins,
            const Vector& maxs,
            CUtlVector<int>* output,
            int contentsMask = -1) override
        {
            QueryGuard guard(*this);

            uint32_t mask = 0;

            static_assert(
                sizeof(mask) == sizeof(contentsMask),
                "Source contents must be 32-bit.");

            std::memcpy(&mask, &contentsMask, sizeof(mask));

            if (!GetWorldBrushesInAABB(mins, maxs, output, mask))
            {
                BlueTier0Binding::Fail(
                    "GetBrushesInAABB: world query failed.");
            }
        }

        int GetLeafContainingPoint(
            const Vector& position) override
        {
            QueryGuard guard(*this);

            int leaf = -1;

            if (!QueryWorldLeaf(position, &leaf, nullptr))
            {
                BlueTier0Binding::Fail(
                    "GetLeafContainingPoint: world query failed.");
            }

            return leaf;
        }

        ICollideable* GetCollideable(
            IHandleEntity* entity) override
        {
            QueryGuard guard(*this);
            RequireEdicts();

            Candidate identity;

            if (!FindIdentity(entity, identity))
                return nullptr;

            ICollideable* result =
                identity.unknown->GetCollideable();

            return StillValid(identity) ? result : nullptr;
        }

        void EnumerateEntities(
            const Vector& mins,
            const Vector& maxs,
            IEntityEnumerator* enumerator) override
        {
            QueryGuard guard(*this);

            if (!enumerator)
                BlueTier0Binding::Fail("Null entity enumerator.");

            const auto candidates = Collect(mins, maxs, -1);

            for (const Candidate& candidate : candidates)
            {
                if (!StillValid(candidate))
                    continue;

                if (!enumerator->EnumEntity(
                    static_cast<IHandleEntity*>(candidate.unknown)))
                {
                    break;
                }
            }
        }

        void EnumerateEntities(
            const Ray_t& ray,
            bool triggers,
            IEntityEnumerator* enumerator) override
        {
            QueryGuard guard(*this);

            if (!enumerator)
                BlueTier0Binding::Fail("Null entity enumerator.");

            Vector mins;
            Vector maxs;
            RayBounds(ray, mins, maxs);

            const auto candidates =
                Collect(mins, maxs, triggers ? 1 : 0);

            for (const Candidate& candidate : candidates)
            {
                if (!RayOverlaps(ray, candidate) ||
                    !StillValid(candidate))
                {
                    continue;
                }

                if (!enumerator->EnumEntity(
                    static_cast<IHandleEntity*>(candidate.unknown)))
                {
                    break;
                }
            }
        }

        void SetupLeafAndEntityListBox(
            const Vector& mins,
            const Vector& maxs,
            CTraceListData& traceData) override
        {
            QueryGuard guard(*this);

            CUtlVector<int> leaves;

            if (!GetWorldLeavesInAABB(mins, maxs, &leaves))
            {
                BlueTier0Binding::Fail(
                    "SetupLeafAndEntityListBox: leaf query failed.");
            }

            const auto candidates = Collect(mins, maxs, -1);

            traceData.Reset();

            for (int i = 0; i < leaves.Count(); ++i)
                traceData.AddLeaf(leaves[i]);

            for (const Candidate& candidate : candidates)
            {
                if (StillValid(candidate))
                {
                    traceData.EnumElement(
                        static_cast<IHandleEntity*>(candidate.unknown));
                }
            }
        }

        void SetupLeafAndEntityListRay(
            const Ray_t& ray,
            CTraceListData& traceData) override
        {
            QueryGuard guard(*this);

            Vector mins;
            Vector maxs;
            RayBounds(ray, mins, maxs);

            CUtlVector<int> leaves;

            // 叶子为保守候选，最终 trace 再执行精确测试。
            // Leaves are conservative candidates for the final trace.
            if (!GetWorldLeavesInAABB(mins, maxs, &leaves))
            {
                BlueTier0Binding::Fail(
                    "SetupLeafAndEntityListRay: leaf query failed.");
            }

            const auto candidates = Collect(mins, maxs, -1);

            traceData.Reset();

            for (int i = 0; i < leaves.Count(); ++i)
                traceData.AddLeaf(leaves[i]);

            for (const Candidate& candidate : candidates)
            {
                if (RayOverlaps(ray, candidate) &&
                    StillValid(candidate))
                {
                    traceData.EnumElement(
                        static_cast<IHandleEntity*>(candidate.unknown));
                }
            }
        }

        void ClipRayToEntity(
            const Ray_t& ray,
            unsigned int contentsMask,
            IHandleEntity* entity,
            trace_t* output) override
        {
            QueryGuard guard(*this);
            RequireEdicts();

            if (!output)
                BlueTier0Binding::Fail("ClipRayToEntity: null output.");

            Candidate identity;

            if (!FindIdentity(entity, identity))
            {
                BlueTier0Binding::Fail(
                    "ClipRayToEntity: entity is not in the edict store.");
            }

            ClipOwnedEntity(
                ray, contentsMask, identity, nullptr, *output);
        }

        void ClipRayToCollideable(
            const Ray_t& ray,
            unsigned int contentsMask,
            ICollideable* collideable,
            trace_t* output) override
        {
            QueryGuard guard(*this);
            RequireEdicts();

            if (!collideable || !output)
            {
                BlueTier0Binding::Fail(
                    "ClipRayToCollideable: null argument.");
            }

            for (int index = 0; index < m_edicts->Capacity(); ++index)
            {
                edict_t* edict = m_edicts->At(index);

                if (!edict || edict->IsFree())
                    continue;

                IServerUnknown* unknown = edict->GetUnknown();

                if (!unknown)
                    continue;

                Candidate identity;
                identity.index = index;
                identity.serial = edict->m_NetworkSerialNumber;
                identity.blueHandle = m_edicts->BlueHandleOf(edict);
                identity.unknown = unknown;

                ICollideable* current = unknown->GetCollideable();

                if (!StillValid(identity))
                    continue;

                if (current == collideable)
                {
                    ClipOwnedEntity(
                        ray,
                        contentsMask,
                        identity,
                        collideable,
                        *output);

                    return;
                }
            }

            BlueTier0Binding::Fail(
                "ClipRayToCollideable: static-prop/non-edict "
                "collision is not connected.");
        }

        void TraceRay(
            const Ray_t& ray,
            unsigned int contentsMask,
            ITraceFilter* filter,
            trace_t* output) override
        {
            QueryGuard guard(*this);

            RunTrace(
                ray, contentsMask, filter, nullptr, output);
        }

        void TraceRayAgainstLeafAndEntityList(
            const Ray_t& ray,
            CTraceListData& traceData,
            unsigned int contentsMask,
            ITraceFilter* filter,
            trace_t* output) override
        {
            QueryGuard guard(*this);

            if (traceData.EntityCount() < 0 ||
                traceData.EntityCount() > traceData.EntityCountMax())
            {
                BlueTier0Binding::Fail(
                    "Invalid entity count in Source trace list.");
            }

            RunTrace(
                ray, contentsMask, filter, &traceData, output);
        }

    protected:
        // 静态 prop 由独立模型碰撞后端提供。
        // Static props require their own model collision backend.
        //
        // 实现必须初始化 output；nullptr filter 表示不逐 prop 过滤。
        // Initialize output; a null filter means no per-prop filtering.
        virtual void TraceStaticProps(
            const Ray_t& ray,
            unsigned int contentsMask,
            ITraceFilter* filter,
            trace_t& output) = 0;

    private:
        void RequireOwner() const
        {
            if (std::this_thread::get_id() != m_ownerThread)
            {
                BlueTier0Binding::Fail(
                    "Source engine trace called from the wrong thread.");
            }
        }

        void RequireEdicts() const
        {
            if (!m_edicts)
            {
                BlueTier0Binding::Fail(
                    "Source engine trace has no bound edict store.");
            }
        }

        static void ValidateBounds(
            const Vector& mins,
            const Vector& maxs)
        {
            for (int axis = 0; axis < 3; ++axis)
            {
                if (!std::isfinite(mins[axis]) ||
                    !std::isfinite(maxs[axis]) ||
                    mins[axis] > maxs[axis])
                {
                    BlueTier0Binding::Fail(
                        "Invalid Source trace bounds.");
                }
            }
        }

        bool StillValid(const Candidate& candidate) const
        {
            if (!m_edicts)
                return false;

            // SDK 的 GetUnknown() 没有 const 重载。
            // The SDK has no const overload of GetUnknown().
            edict_t* edict = m_edicts->At(candidate.index);

            return edict &&
                !edict->IsFree() &&
                edict->m_NetworkSerialNumber == candidate.serial &&
                edict->GetUnknown() == candidate.unknown &&
                m_edicts->BlueHandleOf(edict) == candidate.blueHandle;
        }

        bool FindIdentity(
            IHandleEntity* entity,
            Candidate& output)
        {
            if (!entity)
                return false;

            for (int index = 0; index < m_edicts->Capacity(); ++index)
            {
                edict_t* edict = m_edicts->At(index);

                if (!edict || edict->IsFree())
                    continue;

                IServerUnknown* unknown = edict->GetUnknown();

                if (!unknown ||
                    static_cast<IHandleEntity*>(unknown) != entity)
                {
                    continue;
                }

                output.index = index;
                output.serial = edict->m_NetworkSerialNumber;
                output.blueHandle = m_edicts->BlueHandleOf(edict);
                output.unknown = unknown;

                return output.blueHandle != 0;
            }

            return false;
        }

        std::vector<Candidate> Collect(
            const Vector& mins,
            const Vector& maxs,
            int mode)
        {
            RequireEdicts();
            ValidateBounds(mins, maxs);

            std::vector<Candidate> identities;
            std::vector<Candidate> result;

            // 先记录身份，再调用游戏对象虚函数。
            // Snapshot identities before invoking game-object methods.
            for (int index = 1; index < m_edicts->Capacity(); ++index)
            {
                edict_t* edict = m_edicts->At(index);

                if (!edict || edict->IsFree())
                    continue;

                IServerUnknown* unknown = edict->GetUnknown();

                if (!unknown)
                    continue;

                Candidate candidate;
                candidate.index = index;
                candidate.serial = edict->m_NetworkSerialNumber;
                candidate.blueHandle = m_edicts->BlueHandleOf(edict);
                candidate.unknown = unknown;

                if (candidate.blueHandle != 0)
                    identities.push_back(candidate);
            }

            for (Candidate& candidate : identities)
            {
                if (!StillValid(candidate))
                    continue;

                ICollideable* collideable =
                    candidate.unknown->GetCollideable();

                if (!StillValid(candidate) || !collideable)
                    continue;

                const int flags = collideable->GetSolidFlags();

                if (!StillValid(candidate))
                    continue;

                if (mode == 1)
                {
                    if (!(flags & FSOLID_TRIGGER))
                        continue;
                }
                else if (mode == 0)
                {
                    if (flags & (FSOLID_TRIGGER | FSOLID_NOT_SOLID))
                        continue;

                    const SolidType_t solid = collideable->GetSolid();

                    if (!StillValid(candidate) || solid == SOLID_NONE)
                        continue;
                }

                collideable->WorldSpaceSurroundingBounds(
                    &candidate.mins, &candidate.maxs);

                if (!StillValid(candidate))
                    continue;

                ValidateBounds(candidate.mins, candidate.maxs);

                if ((flags & FSOLID_TRIGGER) &&
                    (flags & FSOLID_USE_TRIGGER_BOUNDS))
                {
                    Vector triggerMins;
                    Vector triggerMaxs;

                    collideable->WorldSpaceTriggerBounds(
                        &triggerMins, &triggerMaxs);

                    if (!StillValid(candidate))
                        continue;

                    ValidateBounds(triggerMins, triggerMaxs);

                    for (int axis = 0; axis < 3; ++axis)
                    {
                        candidate.mins[axis] = (std::min)(
                            candidate.mins[axis], triggerMins[axis]);

                        candidate.maxs[axis] = (std::max)(
                            candidate.maxs[axis], triggerMaxs[axis]);
                    }
                }

                bool overlaps = true;

                for (int axis = 0; axis < 3; ++axis)
                {
                    if (candidate.maxs[axis] < mins[axis] ||
                        candidate.mins[axis] > maxs[axis])
                    {
                        overlaps = false;
                        break;
                    }
                }

                if (overlaps)
                    result.push_back(candidate);
            }

            return result;
        }

        static float BoundFloat(double value, bool lower)
        {
            const double limit =
                (std::numeric_limits<float>::max)();

            if (!std::isfinite(value) ||
                value < -limit || value > limit)
            {
                BlueTier0Binding::Fail(
                    "Source ray bounds exceed float range.");
            }

            float result = static_cast<float>(value);

            // 向外舍入，避免候选范围缩小。
            // Round outward to preserve conservative bounds.
            if ((lower && static_cast<double>(result) > value) ||
                (!lower && static_cast<double>(result) < value))
            {
                result = std::nextafter(
                    result,
                    lower
                    ? -(std::numeric_limits<float>::infinity)()
                    : (std::numeric_limits<float>::infinity)());
            }

            return result;
        }

        static void RayBounds(
            const Ray_t& ray,
            Vector& mins,
            Vector& maxs)
        {
            for (int axis = 0; axis < 3; ++axis)
            {
                const double start = ray.m_Start[axis];
                const double delta = ray.m_Delta[axis];
                const double extentValue = ray.m_Extents[axis];

                if (!std::isfinite(start) ||
                    !std::isfinite(delta) ||
                    !std::isfinite(extentValue) ||
                    !std::isfinite(ray.m_StartOffset[axis]) ||
                    extentValue < 0.0)
                {
                    BlueTier0Binding::Fail("Invalid Source ray.");
                }

                const double extent =
                    ray.m_IsRay ? 0.0 : extentValue;

                const double end = start + delta;

                mins[axis] = BoundFloat(
                    (std::min)(start, end) - extent, true);

                maxs[axis] = BoundFloat(
                    (std::max)(start, end) + extent, false);
            }
        }

        static bool RayOverlaps(
            const Ray_t& ray,
            const Candidate& candidate)
        {
            double enter = 0.0;
            double leave = 1.0;

            for (int axis = 0; axis < 3; ++axis)
            {
                const double start = ray.m_Start[axis];
                const double delta = ray.m_Delta[axis];
                const double extent =
                    ray.m_IsRay ? 0.0 : ray.m_Extents[axis];

                const double lower =
                    static_cast<double>(candidate.mins[axis]) - extent;

                const double upper =
                    static_cast<double>(candidate.maxs[axis]) + extent;

                if (delta == 0.0)
                {
                    if (start < lower || start > upper)
                        return false;

                    continue;
                }

                double first = (lower - start) / delta;
                double last = (upper - start) / delta;

                if (first > last)
                    std::swap(first, last);

                enter = (std::max)(enter, first);
                leave = (std::min)(leave, last);

                if (enter > leave)
                    return false;
            }

            return true;
        }

        static void ValidateEntityTrace(const trace_t& trace)
        {
            if (!std::isfinite(trace.fraction) ||
                trace.fraction < 0.0f ||
                trace.fraction > 1.0f ||
                !std::isfinite(trace.fractionleftsolid) ||
                trace.fractionleftsolid < 0.0f ||
                trace.fractionleftsolid > 1.0f)
            {
                BlueTier0Binding::Fail(
                    "Game entity returned an invalid trace fraction.");
            }

            for (int axis = 0; axis < 3; ++axis)
            {
                if (!std::isfinite(trace.startpos[axis]) ||
                    !std::isfinite(trace.endpos[axis]))
                {
                    BlueTier0Binding::Fail(
                        "Game entity returned invalid trace coordinates.");
                }
            }

            if (trace.DidHit() &&
                !trace.allsolid &&
                trace.fraction < 1.0f)
            {
                double lengthSquared = 0.0;

                for (int axis = 0; axis < 3; ++axis)
                {
                    const double normal = trace.plane.normal[axis];

                    if (!std::isfinite(normal))
                    {
                        BlueTier0Binding::Fail(
                            "Game entity returned a non-finite normal.");
                    }

                    lengthSquared += normal * normal;
                }

                if (!std::isfinite(trace.plane.dist) ||
                    std::fabs(lengthSquared - 1.0) > 0.01)
                {
                    BlueTier0Binding::Fail(
                        "Game entity returned an invalid collision plane.");
                }
            }
        }

        void ClipOwnedEntity(
            const Ray_t& ray,
            unsigned int contentsMask,
            const Candidate& identity,
            ICollideable* expectedCollideable,
            trace_t& output)
        {
            if (!StillValid(identity))
                BlueTier0Binding::Fail("Entity changed before collision query.");

            trace_t result;
            EntityBoxTrace::Clear(ray, result);

            if (contentsMask == 0)
            {
                output = result;
                return;
            }

            if (identity.index == 0)
            {
                CBaseEntity* world =
                    identity.unknown->GetBaseEntity();

                if (!StillValid(identity))
                    BlueTier0Binding::Fail("World changed during collision query.");

                const BlueEntityResult status =
                    WorldTrace::TraceBrushes(
                        ray, contentsMask, world, result);

                if (status != BlueEntityResult::Ok)
                    BlueTier0Binding::Fail("Core world collision query failed.");

                output = result;
                return;
            }

            ICollideable* collideable =
                identity.unknown->GetCollideable();

            if (!StillValid(identity) || !collideable ||
                (expectedCollideable &&
                    collideable != expectedCollideable))
            {
                BlueTier0Binding::Fail(
                    "Entity collideable changed during collision query.");
            }

            // 每次调用游戏虚函数后重新验证实体身份。
            // Revalidate identity after each game virtual call.
            const auto validate = [&]()
                {
                    if (!StillValid(identity))
                    {
                        BlueTier0Binding::Fail(
                            "Entity changed during collision callback.");
                    }
                };

            const int flags = collideable->GetSolidFlags();
            validate();

            const SolidType_t solid = collideable->GetSolid();
            validate();

            bool handled = false;

            const bool custom =
                solid == SOLID_CUSTOM ||
                (ray.m_IsRay
                    ? (flags & FSOLID_CUSTOMRAYTEST) != 0
                    : (flags & FSOLID_CUSTOMBOXTEST) != 0);

            if (custom)
            {
                const bool hit =
                    collideable->TestCollision(ray, contentsMask, result);

                validate();

                if (!hit)
                    EntityBoxTrace::Clear(ray, result);

                handled = true;
            }
            else if (ray.m_IsRay && (contentsMask & CONTENTS_HITBOX))
            {
                // true 表示执行过测试，不能将其当作命中布尔值。
                // True means the hitbox test ran, not necessarily that it hit.
                handled =
                    collideable->TestHitboxes(ray, contentsMask, result);

                validate();

                if (!handled)
                    EntityBoxTrace::Clear(ray, result);
            }

            if (!handled && solid != SOLID_NONE)
            {
                if (solid != SOLID_BBOX &&
                    solid != SOLID_OBB &&
                    solid != SOLID_OBB_YAW)
                {
                    // 还没有模型/物理凸包后端：用实体包围盒近似，
                    // 保证破箱碎片等实体仍可被击中，而不是终止进程。
                    // Without the model/Jolt hull backend, approximate with the
                    // entity bounds so debris stays hittable instead of exiting.
                    WarnTraceOnce(
                        "Entity shape used box approximation: model/Jolt hull "
                        "backend is not implemented yet.");
                }

                if (flags & FSOLID_ROOT_PARENT_ALIGNED)
                {
                    WarnTraceOnce(
                        "Root-parent-aligned collision used the box path.");
                }

                Vector localMins;
                Vector localMaxs;

                localMins = collideable->OBBMins();
                validate();

                localMaxs = collideable->OBBMaxs();
                validate();

                ValidateBounds(localMins, localMaxs);

                matrix3x4_t transform;

                if (solid == SOLID_BBOX ||
                    (flags & FSOLID_FORCE_WORLD_ALIGNED))
                {
                    Vector origin;
                    origin = collideable->GetCollisionOrigin();
                    validate();

                    // 世界轴对齐盒不继承实体旋转。
                    // A world-aligned box does not inherit entity rotation.
                    for (int row = 0; row < 3; ++row)
                    {
                        for (int column = 0; column < 3; ++column)
                        {
                            transform[row][column] =
                                row == column ? 1.0f : 0.0f;
                        }

                        transform[row][3] = origin[row];
                    }
                }
                else if (solid == SOLID_OBB_YAW)
                {
                    Vector origin;
                    QAngle angles;

                    origin = collideable->GetCollisionOrigin();
                    validate();

                    angles = collideable->GetCollisionAngles();
                    validate();

                    if (!std::isfinite(angles.y))
                        BlueTier0Binding::Fail("Invalid OBB yaw angle.");

                    const double radians =
                        static_cast<double>(angles.y) *
                        (3.14159265358979323846 / 180.0);

                    const float cosine =
                        static_cast<float>(std::cos(radians));
                    const float sine =
                        static_cast<float>(std::sin(radians));

                    // Source 坐标下的绕 Z 轴旋转。
                    // Rotation around Source's Z axis.
                    transform[0][0] = cosine;
                    transform[0][1] = -sine;
                    transform[0][2] = 0.0f;
                    transform[0][3] = origin.x;

                    transform[1][0] = sine;
                    transform[1][1] = cosine;
                    transform[1][2] = 0.0f;
                    transform[1][3] = origin.y;

                    transform[2][0] = 0.0f;
                    transform[2][1] = 0.0f;
                    transform[2][2] = 1.0f;
                    transform[2][3] = origin.z;
                }
                else
                {
                    // 返回值可能引用 SDK 的临时矩阵，立即复制。
                    // Copy immediately; the SDK may return a temporary matrix slot.
                    const matrix3x4_t& source =
                        collideable->CollisionToWorldTransform();

                    validate();

                    for (int row = 0; row < 3; ++row)
                    {
                        for (int column = 0; column < 4; ++column)
                            transform[row][column] = source[row][column];
                    }
                }

                // 此处继续使用当前实体盒的内容分类。
                // Retain the current entity-box contents classification.
                EntityBoxTrace::CastOriented(
                    ray,
                    localMins,
                    localMaxs,
                    transform,
                    CONTENTS_MONSTER,
                    contentsMask,
                    result);
            }

            ValidateEntityTrace(result);

            if (result.DidHit())
            {
                CBaseEntity* entity =
                    identity.unknown->GetBaseEntity();

                validate();
                result.m_pEnt = entity;
            }
            else
            {
                result.m_pEnt = nullptr;
            }

            output = result;
        }

        // 返回是否替换了主命中，供调用方跟踪实体生命周期。
        // Return whether the primary hit was replaced.
        static bool MergeTrace(
            trace_t& destination,
            const trace_t& incoming)
        {
            ValidateEntityTrace(incoming);

            const bool startSolid =
                destination.startsolid || incoming.startsolid;

            const bool allSolid =
                destination.allsolid || incoming.allsolid;

            float leftSolid = destination.startsolid
                ? destination.fractionleftsolid : 0.0f;

            if (incoming.startsolid)
            {
                leftSolid = (std::max)(
                    leftSolid, incoming.fractionleftsolid);
            }

            const bool replace =
                (!destination.allsolid && incoming.allsolid) ||
                (!destination.allsolid &&
                    incoming.fraction < destination.fraction) ||
                (!destination.DidHit() && incoming.startsolid);

            if (replace)
                destination = incoming;

            destination.startsolid = startSolid;
            destination.allsolid = allSolid;
            destination.fractionleftsolid =
                allSolid ? 1.0f : leftSolid;

            if (allSolid)
            {
                destination.fraction = 0.0f;

                for (int axis = 0; axis < 3; ++axis)
                {
                    destination.endpos[axis] =
                        destination.startpos[axis];

                    destination.plane.normal[axis] = 0.0f;
                }

                destination.plane.dist = 0.0f;
                destination.plane.type = 3;
                destination.plane.signbits = 0;
                destination.plane.pad[0] = 0;
                destination.plane.pad[1] = 0;
            }

            return replace;
        }

        static bool ListedEntity(
            IHandleEntity* entity,
            const CTraceListData* traceData)
        {
            if (!traceData)
                return true;

            for (int i = 0; i < traceData->EntityCount(); ++i)
            {
                if (traceData->m_aEntityList[i] == entity)
                    return true;
            }

            return false;
        }

        void RunTrace(
            const Ray_t& ray,
            unsigned int contentsMask,
            ITraceFilter* filter,
            const CTraceListData* traceData,
            trace_t* output)
        {
            RequireEdicts();

            if (!output)
                BlueTier0Binding::Fail("TraceRay: null output.");

            Vector queryMins;
            Vector queryMaxs;
            RayBounds(ray, queryMins, queryMaxs);

            trace_t result;
            EntityBoxTrace::Clear(ray, result);

            if (contentsMask == 0)
            {
                *output = result;
                return;
            }

            const TraceType_t type =
                filter ? filter->GetTraceType() : TRACE_EVERYTHING;

            switch (type)
            {
            case TRACE_EVERYTHING:
            case TRACE_WORLD_ONLY:
            case TRACE_ENTITIES_ONLY:
            case TRACE_EVERYTHING_FILTER_PROPS:
                break;

            default:
                BlueTier0Binding::Fail("TraceRay: invalid trace type.");
            }

            int signedMask = 0;

            static_assert(
                sizeof(signedMask) == sizeof(contentsMask),
                "Source contents must be 32-bit.");

            std::memcpy(
                &signedMask, &contentsMask, sizeof(signedMask));

            Candidate worldIdentity;
            bool tracedWorld = false;

            if (type != TRACE_ENTITIES_ONLY)
            {
                edict_t* worldEdict = m_edicts->At(0);

                if (!worldEdict || worldEdict->IsFree() ||
                    !worldEdict->GetUnknown())
                {
                    BlueTier0Binding::Fail(
                        "TraceRay: world entity is not initialized.");
                }

                worldIdentity.index = 0;
                worldIdentity.serial =
                    worldEdict->m_NetworkSerialNumber;
                worldIdentity.blueHandle =
                    m_edicts->BlueHandleOf(worldEdict);
                worldIdentity.unknown =
                    worldEdict->GetUnknown();

                ClipOwnedEntity(
                    ray,
                    contentsMask,
                    worldIdentity,
                    nullptr,
                    result);

                tracedWorld = true;

                if (type == TRACE_WORLD_ONLY || result.allsolid)
                {
                    if (!StillValid(worldIdentity))
                        BlueTier0Binding::Fail("World changed during TraceRay.");

                    *output = result;
                    return;
                }
            }

            const auto candidates =
                Collect(queryMins, queryMaxs, 0);

            const Candidate* selectedEntity = nullptr;

            for (const Candidate& candidate : candidates)
            {
                if (!StillValid(candidate) ||
                    !RayOverlaps(ray, candidate))
                {
                    continue;
                }

                IHandleEntity* entity =
                    static_cast<IHandleEntity*>(candidate.unknown);

                if (!ListedEntity(entity, traceData))
                    continue;

                if (filter)
                {
                    const bool shouldHit =
                        filter->ShouldHitEntity(entity, signedMask);

                    // 游戏回调可能删除实体。
                    // Game callbacks may remove entities.
                    if (!StillValid(candidate) || !shouldHit)
                        continue;
                }

                trace_t entityTrace;

                ClipOwnedEntity(
                    ray,
                    contentsMask,
                    candidate,
                    nullptr,
                    entityTrace);

                if (!StillValid(candidate))
                {
                    BlueTier0Binding::Fail(
                        "Entity changed while committing TraceRay.");
                }

                if (MergeTrace(result, entityTrace))
                    selectedEntity = &candidate;

                if (result.allsolid)
                    break;
            }

            if (!result.allsolid &&
                (type == TRACE_EVERYTHING ||
                    type == TRACE_EVERYTHING_FILTER_PROPS))
            {
                trace_t propTrace;
                EntityBoxTrace::Clear(ray, propTrace);

                TraceStaticProps(
                    ray,
                    contentsMask,
                    type == TRACE_EVERYTHING_FILTER_PROPS
                    ? filter : nullptr,
                    propTrace);

                if (MergeTrace(result, propTrace))
                    selectedEntity = nullptr;
            }

            if (tracedWorld && !StillValid(worldIdentity))
            {
                BlueTier0Binding::Fail(
                    "World changed during TraceRay callbacks.");
            }

            // 防止后续过滤回调删除此前选中的命中实体。
            // Detect removal of an earlier selected hit by later callbacks.
            if (selectedEntity && !StillValid(*selectedEntity))
            {
                BlueTier0Binding::Fail(
                    "Selected hit entity was removed during TraceRay.");
            }

            ValidateEntityTrace(result);
            *output = result;
        }

        EdictStore* m_edicts = nullptr;
        std::thread::id m_ownerThread = std::this_thread::get_id();
        size_t m_queryDepth = 0;
    };
}