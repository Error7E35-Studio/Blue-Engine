// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

#ifdef UNICODE
#undef UNICODE
#endif
#ifdef _UNICODE
#undef _UNICODE
#endif
#define COMPILER_MSVC 1
#define COMPILER_MSVC64 1
#define PLATFORM_64BITS 1
#include "BridgeExport.h"
#include "SourceEngineServerBase.h"
#include "SourceEngineTraceBase.h"
#include "coordsize.h"
#include "engine/IStaticPropMgr.h"
#include "engine/ivmodelinfo.h"
#include "vcollide.h"
#include "BlueShapeSweepAPI.h"
#include "BlueWorldServiceBinding.h"
#include "mathlib/mathlib.h"
#include <memory>
#include <stdexcept>
#include <type_traits>

extern "C" BLUE_BRIDGE_API uint32_t __cdecl BlueBridge_RegisterSourceTestInterface(const char *, void *);
void BlueBridge_UnregisterSourceTestInterface(const char *, void *);
BlueSource::EngineServerBase *BlueBridge_GetConfiguredEngineServer();
IStaticPropMgrServer *BlueBridge_GetStaticPropManager();
IVModelInfoClient *BlueBridge_GetClientModelInfo();
uint64_t BlueBridge_GetPhysicsTraceShape(const CPhysCollide *);

#include "SourceCollideableSweep.inl"

namespace
{
class EngineTrace final : public BlueSource::EngineTraceBase
{
    BlueSource::EdictStore &m_entities;
    int m_traces = 0, m_propTests = 0, m_pointTests = 0;
    ICollideable *Prop(IHandleEntity *entity)
    {
        auto *manager = BlueBridge_GetStaticPropManager();
        if (!manager || !entity || !manager->IsStaticProp(entity))
            return nullptr;
        CUtlVector<ICollideable *> props;
        manager->GetAllStaticProps(&props);
        for (int i = 0; i < props.Count(); ++i)
            if (props[i]->GetEntityHandle() == entity)
                return props[i];
        return nullptr;
    }
    bool IsProp(ICollideable *collideable)
    {
        auto *manager = BlueBridge_GetStaticPropManager();
        return collideable && manager && manager->IsStaticProp(collideable->GetEntityHandle());
    }
    static void Merge(trace_t &destination, const trace_t &incoming)
    {
        const bool start = destination.startsolid || incoming.startsolid;
        const bool all = destination.allsolid || incoming.allsolid;
        const float exit = (std::max)(destination.startsolid ? destination.fractionleftsolid : 0.f,
                                      incoming.startsolid ? incoming.fractionleftsolid : 0.f);
        if ((incoming.allsolid && !destination.allsolid) || incoming.fraction < destination.fraction ||
            (!destination.DidHit() && incoming.startsolid))
            destination = incoming;
        destination.startsolid = start;
        destination.allsolid = all;
        destination.fractionleftsolid = all ? 1.f : exit;
        if (all)
        {
            destination.fraction = 0;
            destination.endpos = destination.startpos;
            destination.plane.normal.Init();
            destination.plane.dist = 0;
            destination.plane.type = 3;
            destination.plane.signbits = 0;
        }
    }

  public:
    explicit EngineTrace(BlueSource::EdictStore &entities) : m_entities(entities)
    {
        if (!BindEdicts(entities))
            throw std::runtime_error("Cannot bind shared server edicts to EngineTrace.");
    }
    ~EngineTrace()
    {
        UnbindEdicts();
    }
    ICollideable *GetCollideable(IHandleEntity *entity) override
    {
        if (auto *prop = Prop(entity))
            return prop;
        return EngineTraceBase::GetCollideable(entity);
    }
    void ClipRayToEntity(const Ray_t &ray, unsigned mask, IHandleEntity *entity, trace_t *output) override
    {
        if (auto *prop = Prop(entity))
        {
            ClipRayToCollideable(ray, mask, prop, output);
            return;
        }
        EngineTraceBase::ClipRayToEntity(ray, mask, entity, output);
    }
    void ClipRayToCollideable(const Ray_t &ray, unsigned mask, ICollideable *object, trace_t *output) override
    {
        if (!output || !object)
            throw std::invalid_argument("Null ClipRayToCollideable argument.");
        if (IsProp(object))
        {
            BlueSource::EntityBoxTrace::Clear(ray, *output);
            ++m_propTests;
            if (!object->TestCollision(ray, mask, *output))
                BlueSource::EntityBoxTrace::Clear(ray, *output);
            return;
        }
        EngineTraceBase::ClipRayToCollideable(ray, mask, object, output);
    }
    int GetPointContents(const Vector &position, IHandleEntity **entity) override
    {
        ++m_pointTests;
        if (entity)
            *entity = nullptr;
        int leaf = -1, contents = CONTENTS_EMPTY;
        if (!BlueSource::QueryWorldLeaf(position, &leaf, &contents))
            throw std::runtime_error("GetPointContents: BSP leaf data is unavailable.");
        if (contents && entity)
            if (auto *world = m_entities.At(0))
                if (auto *unknown = world->GetUnknown())
                    *entity = unknown;
        auto *manager = BlueBridge_GetStaticPropManager();
        if (!manager)
            return contents;
        CUtlVector<ICollideable *> props;
        manager->GetAllStaticPropsInAABB(position, position, &props);
        for (int i = 0; i < props.Count(); ++i)
        {
            int propContents = GetPointContents_Collideable(props[i], position);
            if (propContents)
            {
                contents |= propContents;
                if (entity)
                    *entity = props[i]->GetEntityHandle();
            }
        }
        // 非世界 brush 实体必须通过真实碰撞形状测试，不拿包围盒当实际几何。
        // Only actual brush collision contributes; bounds are broad-phase candidates.
        for (int i = 1; i < m_entities.Capacity(); ++i)
        {
            auto *edict = m_entities.At(i);
            if (!edict || edict->IsFree())
                continue;
            auto *unknown = edict->GetUnknown();
            if (!unknown)
                continue;
            auto *collide = unknown->GetCollideable();
            if (!collide || collide->GetSolid() != SOLID_BSP)
                continue;
            Vector minimum, maximum;
            collide->WorldSpaceSurroundingBounds(&minimum, &maximum);
            bool inside = true;
            for (int axis = 0; axis < 3; ++axis)
                if (position[axis] < minimum[axis] || position[axis] > maximum[axis])
                    inside = false;
            if (!inside)
                continue;
            int extra = GetPointContents_Collideable(collide, position);
            if (extra)
            {
                contents |= extra;
                if (entity)
                    *entity = unknown;
            }
        }
        return contents;
    }
    int GetPointContents_Collideable(ICollideable *object, const Vector &position) override
    {
        if (!object)
            return CONTENTS_EMPTY;
        auto *world = m_entities.At(0);
        if (world && world->GetUnknown() && world->GetUnknown()->GetCollideable() == object)
        {
            int contents = 0;
            if (!BlueSource::QueryWorldLeaf(position, nullptr, &contents))
                throw std::runtime_error("BSP point query failed.");
            return contents;
        }
        // SDK 仅定义静态道具/brush 的点内容，不把 NPC OBB 变成固体内容。
        // The SDK point-content contract covers props/brushes, not NPC bounding boxes.
        if (!IsProp(object) && object->GetSolid() != SOLID_BSP)
            return CONTENTS_EMPTY;
        Ray_t point;
        point.Init(position, position);
        trace_t result;
        ClipRayToCollideable(point, 0xffffffffu, object, &result);
        return result.startsolid || result.allsolid ? result.contents : CONTENTS_EMPTY;
    }
    void TraceRay(const Ray_t &ray, unsigned mask, ITraceFilter *filter, trace_t *output) override
    {
        ++m_traces;
        EngineTraceBase::TraceRay(ray, mask, filter, output);
    }
    void TraceRayAgainstLeafAndEntityList(const Ray_t &ray, CTraceListData &list, unsigned mask,
                                          ITraceFilter *filter, trace_t *output) override
    {
        ++m_traces;
        EngineTraceBase::TraceRayAgainstLeafAndEntityList(ray, list, mask, filter, output);
    }
    void SweepCollideable(ICollideable *object, const Vector &start, const Vector &end, const QAngle &angles,
                          unsigned mask, ITraceFilter *filter, trace_t *output) override
    {
        if (!object || !output)
            throw std::invalid_argument("Null SweepCollideable argument.");
        const auto solid = object->GetSolid();
        const int flags = object->GetSolidFlags();
        const bool aligned = solid == SOLID_BBOX || (flags & FSOLID_FORCE_WORLD_ALIGNED);
        if ((!aligned && (angles.x != 0 || angles.y != 0 || angles.z != 0)) || solid == SOLID_VPHYSICS ||
            solid == SOLID_CUSTOM || solid == SOLID_BSP)
        {
            BlueSourceSweep::Run(m_entities,object,start,end,angles,mask,filter,*output);
            return;
        }
        Ray_t hull;
        // 非实体状态也可查询自身边界（例如物品落地）；SOLID_NONE 不等于查询形状为空。
        // Non-solid items can still sweep their own bounds when finding the floor.
        hull.Init(start, end, object->OBBMins(), object->OBBMaxs());
        TraceRay(hull, mask, filter, output);
    }
    int GetStatByIndex(int index, bool clear) override
    {
        int *value = index == 0   ? &m_traces
                     : index == 1 ? &m_propTests
                     : index == 2 ? &m_pointTests
                                  : nullptr;
        if (!value)
            return 0;
        int result = *value;
        if (clear)
            *value = 0;
        return result;
    }
    CPhysCollide *GetCollidableFromDisplacementsInAABB(const Vector &, const Vector &) override
    {
        // CPhysCollide 属于尚未接通的 SDK VPhysics ABI，不能返回伪造对象。
        // A native physics shape cannot impersonate a Source CPhysCollide object.
        BlueTier0Binding::Get().WriteText(
            BlueTier0LogLevel::Warning, "EngineTrace",
            "Displacement CPhysCollide construction is not connected to the Source physics ABI.");
        return nullptr;
    }
    bool PointOutsideWorld(const Vector &position) override
    {
        for (int axis = 0; axis < 3; ++axis)
            if (!std::isfinite(position[axis]) || position[axis] < MIN_COORD_INTEGER ||
                position[axis] > MAX_COORD_INTEGER)
                return true;
        int leaf = -1, contents = 0;
        if (!BlueSource::QueryWorldLeaf(position, &leaf, &contents))
            return true;
        return leaf < 0 || (contents & CONTENTS_SOLID) != 0;
    }

  protected:
    void TraceStaticProps(const Ray_t &ray, unsigned mask, ITraceFilter *filter, trace_t &output) override
    {
        BlueSource::EntityBoxTrace::Clear(ray, output);
        auto *manager = BlueBridge_GetStaticPropManager();
        if (!manager)
            return;
        Vector minimum, maximum;
        for (int axis = 0; axis < 3; ++axis)
        {
            float extent = ray.m_IsRay ? 0.f : ray.m_Extents[axis];
            minimum[axis] = (std::min)(ray.m_Start[axis], ray.m_Start[axis] + ray.m_Delta[axis]) - extent;
            maximum[axis] = (std::max)(ray.m_Start[axis], ray.m_Start[axis] + ray.m_Delta[axis]) + extent;
        }
        CUtlVector<ICollideable *> candidates;
        manager->GetAllStaticPropsInAABB(minimum, maximum, &candidates);
        std::vector<std::pair<ICollideable *, IHandleEntity *>> snapshot;
        for (int i = 0; i < candidates.Count(); ++i)
            snapshot.emplace_back(candidates[i], candidates[i]->GetEntityHandle());
        for (const auto &candidate : snapshot)
        {
            auto *collide = candidate.first;
            auto *entity = candidate.second;
            if (!manager->IsStaticProp(entity))
                continue;
            if (filter && !filter->ShouldHitEntity(entity, int(mask)))
                continue;
            // 回调可能切图；确认旧 shadow 仍由当前静态道具管理器拥有。
            // A filter may change levels; never dereference a retired shadow.
            if (!manager->IsStaticProp(entity))
                continue;
            trace_t hit;
            ClipRayToCollideable(ray, mask, collide, &hit);
            Merge(output, hit);
            if (output.allsolid)
                break;
        }
    }
};
static_assert(!std::is_abstract_v<EngineTrace>, "EngineTraceServer003 must implement every SDK slot.");
std::unique_ptr<EngineTrace> g_provider;
} // namespace
bool BlueBridge_InitializeEngineTrace()
{
    if (g_provider)
        return true;
    try
    {
        auto *server = BlueBridge_GetConfiguredEngineServer();
        if (!server || !BlueBridge_GetStaticPropManager())
            return false;
        auto provider = std::make_unique<EngineTrace>(server->Entities());
        if (!BlueBridge_RegisterSourceTestInterface(INTERFACEVERSION_ENGINETRACE_SERVER,
                                                    static_cast<IEngineTrace *>(provider.get())))
            return false;
        g_provider = std::move(provider);
        BlueTier0Binding::Get().WriteText(BlueTier0LogLevel::Info, "EngineTrace",
                                          "EngineTraceServer003 registered; BSP brushes, shared edicts and "
                                          "native static-prop collision connected.");
        return true;
    }
    catch (const std::exception &e)
    {
        BlueTier0Binding::Get().WriteText(BlueTier0LogLevel::Error, "EngineTrace", e.what());
        return false;
    }
}
void BlueBridge_ShutdownEngineTrace()
{
    if (!g_provider)
        return;
    BlueBridge_UnregisterSourceTestInterface(INTERFACEVERSION_ENGINETRACE_SERVER,
                                             static_cast<IEngineTrace *>(g_provider.get()));
    g_provider.reset();
}

IEngineTrace *BlueBridge_GetServerEngineTrace()
{
    return g_provider.get();
}
