// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

// 碰撞几何由 Core 计算；客户端只回传真正的客户端实体和独立静态道具 ABI 外壳。
// Core computes collision geometry; client queries return real client entities and separate prop ABI
// wrappers.
#ifdef UNICODE
#undef UNICODE
#endif
#ifdef _UNICODE
#undef _UNICODE
#endif
#define COMPILER_MSVC 1
#define COMPILER_MSVC64 1
#define PLATFORM_64BITS 1
#include <cassert>
#include "Color.h"
#include "cdll_int.h"
#include "BlueWorldServiceBinding.h"
#include "SourceEntityBoxTrace.h"
#include "SourceWorldTraceAdapter.h"
#include "SourceWorldBrushInfo.h"
#include "engine/IEngineTrace.h"
#include "engine/IStaticPropMgr.h"
#include "engine/ICollideable.h"
#include "engine/ivmodelinfo.h"
#include "vphysics_interface.h"
#include "vcollide.h"
#include "icliententitylist.h"
#include "icliententity.h"
#include "iclientunknown.h"
#include "const.h"
#include "tier0/icommandline.h"
#include <algorithm>
#include <map>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>
#include <unordered_map>
#include <unordered_set>
extern "C" uint32_t __cdecl BlueBridge_RegisterSourceTestInterface(const char *, void *);
void BlueBridge_UnregisterSourceTestInterface(const char *, void *);
IStaticPropMgrServer *BlueBridge_GetStaticPropManager();
IEngineTrace *BlueBridge_GetServerEngineTrace();
IVModelInfoClient *BlueBridge_GetClientModelInfo();
IPhysicsCollision *BlueBridge_GetPhysicsCollision();
IVEngineClient *BlueBridge_GetEngineClient();
bool BlueBridge_SampleSurface(const char*,const float*,const float*,const float*,const float*,float*,char*,uint32_t);
uint64_t BlueBridge_StaticPropRenderInstance(uint32_t);
const char *BlueBridge_GetDecalName(int);
void BlueBridge_ProjectSurfaceDecal(uint64_t,const char*,const float*,const float*,const float*,uint32_t,uint32_t,const float*);
namespace
{
IClientEntityList *entities = nullptr;
int activeQueries = 0;
struct QueryGuard
{
    QueryGuard()
    {
        ++activeQueries;
    }
    ~QueryGuard()
    {
        --activeQueries;
    }
};
[[noreturn]] void Unsupported(const char *name)
{
    throw std::runtime_error(std::string("Client collision: ") + name);
}
CBaseEntity *World()
{
    auto *e = entities ? entities->GetClientEntity(0) : nullptr;
    return e ? reinterpret_cast<CBaseEntity *>(e->GetBaseEntity()) : nullptr;
}
class Prop final : public ICollideable, public IClientUnknown
{
  public:
    ICollideable *source = nullptr;
    int index = -1;
    CBaseHandle handle;
    Prop(ICollideable *p, int i) : source(p), index(i), handle(p->GetEntityHandle()->GetRefEHandle()) {}
    void SetRefEHandle(const CBaseHandle &value) override
    {
        handle = value;
    }
    const CBaseHandle &GetRefEHandle() const override
    {
        return handle;
    }
    ICollideable *GetCollideable() override
    {
        return this;
    }
    IClientNetworkable *GetClientNetworkable() override
    {
        return nullptr;
    }
    IClientRenderable *GetClientRenderable() override
    {
        return nullptr;
    }
    IClientEntity *GetIClientEntity() override
    {
        return nullptr;
    }
    C_BaseEntity *GetBaseEntity() override
    {
        return nullptr;
    }
    IClientThinkable *GetClientThinkable() override
    {
        return nullptr;
    }
    IHandleEntity *GetEntityHandle() override
    {
        return static_cast<IClientUnknown *>(this);
    }
    const Vector &OBBMinsPreScaled() const override
    {
        return source->OBBMinsPreScaled();
    }
    const Vector &OBBMaxsPreScaled() const override
    {
        return source->OBBMaxsPreScaled();
    }
    const Vector &OBBMins() const override
    {
        return source->OBBMins();
    }
    const Vector &OBBMaxs() const override
    {
        return source->OBBMaxs();
    }
    void WorldSpaceTriggerBounds(Vector *a, Vector *b) const override
    {
        source->WorldSpaceTriggerBounds(a, b);
    }
    bool TestCollision(const Ray_t &ray, unsigned mask, trace_t &hit) override
    {
        const bool result = source->TestCollision(ray, mask, hit);
        if (result && hit.DidHit())
        {
            hit.m_pEnt = World();
            hit.hitbox = index + 1;
        }
        return result;
    }
    bool TestHitboxes(const Ray_t &ray, unsigned mask, trace_t &hit) override
    {
        const bool result = source->TestHitboxes(ray, mask, hit);
        if (result && hit.DidHit())
        {
            hit.m_pEnt = World();
            hit.hitbox = index + 1;
        }
        return result;
    }
    int GetCollisionModelIndex() override
    {
        return source->GetCollisionModelIndex();
    }
    const model_t *GetCollisionModel() override
    {
        return source->GetCollisionModel();
    }
    const Vector &GetCollisionOrigin() const override
    {
        return source->GetCollisionOrigin();
    }
    const QAngle &GetCollisionAngles() const override
    {
        return source->GetCollisionAngles();
    }
    const matrix3x4_t &CollisionToWorldTransform() const override
    {
        return source->CollisionToWorldTransform();
    }
    SolidType_t GetSolid() const override
    {
        return source->GetSolid();
    }
    int GetSolidFlags() const override
    {
        return source->GetSolidFlags();
    }
    IClientUnknown *GetIClientUnknown() override
    {
        return this;
    }
    int GetCollisionGroup() const override
    {
        return source->GetCollisionGroup();
    }
    void WorldSpaceSurroundingBounds(Vector *a, Vector *b) override
    {
        source->WorldSpaceSurroundingBounds(a, b);
    }
    bool ShouldTouchTrigger(int flags) const override
    {
        return source->ShouldTouchTrigger(flags);
    }
    const matrix3x4_t *GetRootParentToWorldTransform() const override
    {
        return source->GetRootParentToWorldTransform();
    }
};
std::map<int, std::unique_ptr<Prop>> props;
std::unordered_map<ICollideable*,int> propIndices;
std::unordered_set<IHandleEntity*> propHandles;
IStaticPropMgrServer &ServerProps()
{
    auto *p = BlueBridge_GetStaticPropManager();
    if (!p)
        Unsupported("static scene is not initialized");
    return *p;
}
Prop *Wrap(ICollideable *p)
{
    if (!p)
        return nullptr;
    auto known=propIndices.find(p);
    if(known==propIndices.end()){
        CUtlVector<ICollideable*> all;ServerProps().GetAllStaticProps(&all);
        for(int i=0;i<all.Count();++i)propIndices.emplace(all[i],i);
        known=propIndices.find(p);
    }
    if(known!=propIndices.end()){
        const int index=known->second;auto& slot=props[index];
        if(!slot || slot->source!=p){
            if(slot)propHandles.erase(slot->GetEntityHandle());
            slot=std::make_unique<Prop>(p,index);propHandles.insert(slot->GetEntityHandle());
        }
        return slot.get();
    }
    return nullptr;
}
class Props final : public IStaticPropMgrClient
{
    static void Convert(const CUtlVector<ICollideable *> &input, CUtlVector<ICollideable *> *output)
    {
        if (!output)
            throw std::invalid_argument("Missing client prop output.");
        output->RemoveAll();output->EnsureCapacity(input.Count());
        for (int i = 0; i < input.Count(); ++i)
            if (auto *p = Wrap(input[i]))
                output->AddToTail(p);
    }

  public:
    void CreateVPhysicsRepresentations(IPhysicsEnvironment *e, IVPhysicsKeyHandler *h, void *data) override
    {
        ServerProps().CreateVPhysicsRepresentations(e, h, data);
    }
    void TraceRayAgainstStaticProp(const Ray_t &ray, int index, trace_t &hit) override
    {
        BlueSource::EntityBoxTrace::Clear(ray, hit);
        auto *p = GetStaticPropByIndex(index);
        if (p)
            p->TestCollision(ray, 0xffffffffu, hit);
    }
    bool IsStaticProp(IHandleEntity *p) const override
    {
        return propHandles.find(p)!=propHandles.end();
    }
    bool IsStaticProp(CBaseHandle h) const override
    {
        return ServerProps().IsStaticProp(h);
    }
    ICollideable *GetStaticPropByIndex(int index) override
    {
        return Wrap(ServerProps().GetStaticPropByIndex(index));
    }
    void ComputePropOpacity(const Vector &, float) override
    {
        Unsupported("static-prop render opacity is not connected");
    }
    void AddDecalToStaticProp(const Vector &start, const Vector &end, int index, int decal, bool doTrace, trace_t &trace) override
    {
        Ray_t ray;ray.Init(start,end);
        if(doTrace)TraceRayAgainstStaticProp(ray,index,trace);
        const auto target=BlueBridge_StaticPropRenderInstance(uint32_t(index));
        const auto *name=BlueBridge_GetDecalName(decal);if(!target||!name)return;
        const float up[]{0,0,1},white[]{1,1,1,1};const Vector delta=end-start;
        BlueBridge_ProjectSurfaceDecal(target,name,start.Base(),delta.Base(),up,0,1,white);
    }
    void AddShadowToStaticProp(unsigned short, IClientRenderable *) override
    {
        Unsupported("static-prop shadow attachment");
    }
    void RemoveAllShadowsFromStaticProp(IClientRenderable *) override
    {
        Unsupported("static-prop shadow removal");
    }
    void GetStaticPropMaterialColorAndLighting(trace_t *trace, int index, Vector &lighting, Vector &color) override
    {
        if(!trace)throw std::invalid_argument("Missing static-prop surface trace");
        lighting=BlueBridge_GetEngineClient()->GetLightForPoint(trace->endpos,true);color.Init(1,1,1);
        auto *prop=GetStaticPropByIndex(index);if(!prop)return;
        const auto *model=prop->GetCollisionModel();if(!model)return;
        const char *name=BlueBridge_GetClientModelInfo()->GetModelName(model);char material[260];
        Vector end=trace->endpos+(trace->endpos-trace->startpos)*.001f;
        BlueBridge_SampleSurface(name,prop->GetCollisionOrigin().Base(),prop->GetCollisionAngles().Base(),
            trace->startpos.Base(),end.Base(),color.Base(),material,sizeof(material));
    }
    void GetAllStaticProps(CUtlVector<ICollideable *> *output) override
    {
        CUtlVector<ICollideable *> all;
        ServerProps().GetAllStaticProps(&all);
        Convert(all, output);
    }
    void GetAllStaticPropsInAABB(const Vector &a, const Vector &b,
                                 CUtlVector<ICollideable *> *output) override
    {
        CUtlVector<ICollideable *> all;
        ServerProps().GetAllStaticPropsInAABB(a, b, &all);
        Convert(all, output);
    }
    void GetAllStaticPropsInOBB(const Vector &p, const Vector &a, const Vector &b, const Vector &c,
                                CUtlVector<ICollideable *> *output) override
    {
        CUtlVector<ICollideable *> all;
        ServerProps().GetAllStaticPropsInOBB(p, a, b, c, &all);
        Convert(all, output);
    }
    void DrawStaticProps(IClientRenderable **, int, bool, bool) override
    {
        Unsupported("static-prop GPU submission");
    }
    void AddColorDecalToStaticProp(const Vector &, const Vector &, int, int, bool, trace_t &, bool,
                                   Color) override
    {
        Unsupported("colored static-prop decals");
    }
} propProvider;
IClientUnknown *Valid(CBaseHandle h)
{
    return entities ? entities->GetClientUnknownFromHandle(h) : nullptr;
}
std::vector<CBaseHandle> EntitySnapshot()
{
    std::vector<CBaseHandle> result;
    if (!entities)
        return result;
    const int highest = entities->GetHighestEntityIndex();
    if (highest > 65535)
        throw std::runtime_error("Client entity limit exceeded.");
    result.reserve(size_t(highest));
    for (int i = 1; i <= highest; ++i)
        if (auto *e = entities->GetClientEntity(i))
            result.push_back(e->GetRefEHandle());
    return result;
}
void Merge(trace_t &result, const trace_t &hit)
{
    const bool start = result.startsolid || hit.startsolid, all = result.allsolid || hit.allsolid;
    const float exit = (std::max)(result.startsolid ? result.fractionleftsolid : 0.f,
                                  hit.startsolid ? hit.fractionleftsolid : 0.f);
    if (hit.fraction < result.fraction || (!result.DidHit() && hit.startsolid) ||
        (!result.allsolid && hit.allsolid))
        result = hit;
    result.startsolid = start;
    result.allsolid = all;
    result.fractionleftsolid = all ? 1.f : exit;
    if (all)
    {
        result.fraction = 0;
        result.endpos = result.startpos;
    }
}
// Source performs coarse spatial rejection before ShouldHitEntity. This is a
// conservative swept AABB only; all accepted candidates still use exact Core
// collision, SDK filters and custom hitboxes. No props or fragments are removed.
struct SweptQueryBounds {
    float minimum[3],maximum[3];
    explicit SweptQueryBounds(const Ray_t& ray){
        for(int axis=0;axis<3;++axis){
            const float end=ray.m_Start[axis]+ray.m_Delta[axis];
            const float extent=ray.m_IsRay?0.f:ray.m_Extents[axis];
            minimum[axis]=(std::min)(ray.m_Start[axis],end)-extent-0.03125f;
            maximum[axis]=(std::max)(ray.m_Start[axis],end)+extent+0.03125f;
        }
    }
    bool Overlaps(ICollideable* entity)const{
        Vector minimumEntity,maximumEntity;entity->WorldSpaceSurroundingBounds(&minimumEntity,&maximumEntity);
        for(int axis=0;axis<3;++axis)
            if(minimumEntity[axis]>maximum[axis] || maximumEntity[axis]<minimum[axis])return false;
        return true;
    }
};
class Trace final : public IEngineTrace
{
    int queries = 0;
    static IEngineTrace &WorldTrace()
    {
        auto *p = BlueBridge_GetServerEngineTrace();
        if (!p)
            Unsupported("world trace provider is not ready");
        return *p;
    }

  public:
    ICollideable *GetCollideable(IHandleEntity *handle) override
    {
        if (!handle)
            return nullptr;
        for (auto &[id, p] : props)
            if (p->GetEntityHandle() == handle)
                return p.get();
        auto *u = Valid(handle->GetRefEHandle());
        return u ? u->GetCollideable() : nullptr;
    }
    void ClipRayToEntity(const Ray_t &ray, unsigned mask, IHandleEntity *handle, trace_t *output) override
    {
        auto *c = GetCollideable(handle);
        if (!c || !output)
            throw std::invalid_argument("Unknown client collision entity.");
        ClipRayToCollideable(ray, mask, c, output);
    }
    void ClipRayToCollideable(const Ray_t &ray, unsigned mask, ICollideable *c, trace_t *output) override
    {
        QueryGuard query;
        if (!c || !output)
            throw std::invalid_argument("Missing client collideable.");
        BlueSource::EntityBoxTrace::Clear(ray, *output);
        if (propProvider.IsStaticProp(c->GetEntityHandle()))
        {
            c->TestCollision(ray, mask, *output);
            return;
        }
        auto *u = c->GetIClientUnknown();
        const auto handle = u ? u->GetRefEHandle() : CBaseHandle();
        const auto check = [&]() {
            if (u && Valid(handle) != u)
                throw std::runtime_error("Client entity changed during collision callback.");
        };
        const auto solid = c->GetSolid();
        check();
        const int flags = c->GetSolidFlags();
        check();
        if (solid == SOLID_NONE || (flags & FSOLID_NOT_SOLID))
            return;
        // 先做包围盒宽阶段；不相交的实体不能触发昂贵的骨骼/形状窄阶段。
        // Broad-phase bounds first: disjoint entities must not trigger expensive bone/shape tests.
        Vector surroundingMins, surroundingMaxs;
        c->WorldSpaceSurroundingBounds(&surroundingMins, &surroundingMaxs);
        check();
        trace_t bounds;
        BlueSource::EntityBoxTrace::Clear(ray, bounds);
        BlueSource::EntityBoxTrace::Cast(ray, surroundingMins, surroundingMaxs, ~0u, ~0u, bounds);
        if (!bounds.DidHit())
            return;
        bool handled = false;
        if (solid == SOLID_CUSTOM || (flags & (ray.m_IsRay ? FSOLID_CUSTOMRAYTEST : FSOLID_CUSTOMBOXTEST)))
        {
            handled = c->TestCollision(ray, mask, *output);
            check();
        }
        if (!handled && (mask & CONTENTS_HITBOX))
        {
            handled = c->TestHitboxes(ray, mask, *output);
            check();
        }
        if (!handled && solid == SOLID_VPHYSICS)
        {
            auto *models = BlueBridge_GetClientModelInfo();
            auto *physics = BlueBridge_GetPhysicsCollision();
            const auto *model = c->GetCollisionModel();
            check();
            auto *geometry = models && model ? models->GetVCollide(model) : nullptr;
            if (!physics || !geometry)
                throw std::runtime_error("Client physics model has no decoded collision geometry");
            const Vector origin = c->GetCollisionOrigin();
            const QAngle angles = c->GetCollisionAngles();
            check();
            for (int i = 0; i < geometry->solidCount; ++i)
            {
                trace_t hit;
                physics->TraceBox(ray, mask, nullptr, geometry->solids[i], origin, angles, &hit);
                Merge(*output, hit);
            }
            handled = true;
        }
        if (!handled)
        {
            if (solid != SOLID_BBOX && solid != SOLID_OBB && solid != SOLID_OBB_YAW)
                Unsupported(("client shape backend: solid=" + std::to_string(int(solid)) +
                             " model=" + std::to_string(c->GetCollisionModelIndex())).c_str());
            const Vector mins = c->OBBMins();
            check();
            const Vector maxs = c->OBBMaxs();
            check();
            matrix3x4_t transform;
            if (solid == SOLID_BBOX || (flags & FSOLID_FORCE_WORLD_ALIGNED))
            {
                const Vector p = c->GetCollisionOrigin();
                check();
                for (int r = 0; r < 3; ++r)
                {
                    for (int k = 0; k < 3; ++k)
                        transform[r][k] = r == k ? 1.f : 0.f;
                    transform[r][3] = p[r];
                }
            }
            else
            {
                const auto matrix = c->CollisionToWorldTransform();
                check();
                std::memcpy(transform.Base(), matrix.Base(), sizeof(transform));
            }
            BlueSource::EntityBoxTrace::CastOriented(ray, mins, maxs, transform, CONTENTS_MONSTER, mask,
                                                     *output);
        }
        if (output->DidHit() && u)
        {
            check();
            output->m_pEnt = reinterpret_cast<CBaseEntity *>(u->GetBaseEntity());
        }
    }
    void TraceRay(const Ray_t &ray, unsigned mask, ITraceFilter *filter, trace_t *output) override
    {
        QueryGuard query;
        ++queries;
        if (!output)
            throw std::invalid_argument("Missing client trace output.");
        const SweptQueryBounds queryBounds(ray);
        const bool coarse=!CommandLine()->CheckParm("-blue_full_client_trace");
        const auto kind = filter ? filter->GetTraceType() : TRACE_EVERYTHING;
        BlueSource::EntityBoxTrace::Clear(ray, *output);
        if (kind != TRACE_ENTITIES_ONLY)
            BlueWorldServiceBinding::Require(
                BlueSource::WorldTrace::TraceBrushes(ray, mask, World(), *output),
                "Trace actual client world");
        if (kind == TRACE_WORLD_ONLY)
            return;
        if (kind != TRACE_ENTITIES_ONLY)
        {
            CUtlVector<ICollideable *> list;
            propProvider.GetAllStaticProps(&list);
            for (int i = 0; i < list.Count(); ++i)
            {
                auto *p = list[i];
                if(coarse && !queryBounds.Overlaps(p))continue;
                if (kind == TRACE_EVERYTHING_FILTER_PROPS && filter &&
                    !filter->ShouldHitEntity(p->GetEntityHandle(), mask))
                    continue;
                trace_t hit;
                ClipRayToCollideable(ray, mask, p, &hit);
                Merge(*output, hit);
            }
        }
        for (auto h : EntitySnapshot())
        {
            auto *u = Valid(h);
            if (!u)
                continue;
            auto* candidate=u->GetCollideable();
            if(Valid(h)!=u || !candidate || (coarse && !queryBounds.Overlaps(candidate)) || Valid(h)!=u)continue;
            if (filter && !filter->ShouldHitEntity(u, mask))
                continue;
            if (Valid(h) != u)
                continue;
            auto *c = u->GetCollideable();
            if (Valid(h) != u || !c)
                continue;
            trace_t hit;
            ClipRayToCollideable(ray, mask, c, &hit);
            Merge(*output, hit);
        }
        if(CommandLine()->CheckParm("-blue_surface_trace")&&ray.m_IsRay&&(mask&CONTENTS_HITBOX)&&ray.m_Delta.LengthSqr()>10000){
            char text[384];std::snprintf(text,sizeof(text),"[ClientShotTrace] start=(%.2f %.2f %.2f) delta=(%.2f %.2f %.2f) fraction=%.6f entity=%p contents=%x",ray.m_Start.x,ray.m_Start.y,ray.m_Start.z,ray.m_Delta.x,ray.m_Delta.y,ray.m_Delta.z,output->fraction,output->m_pEnt,output->contents);
            BlueTier0Binding::Get().WriteText(BlueTier0LogLevel::Info,"ClientTrace",text);
        }
    }
    int GetPointContents(const Vector &p, IHandleEntity **output) override
    {
        QueryGuard query;
        if (output)
            *output = nullptr;
        int contents = 0;
        if (!BlueSource::QueryWorldLeaf(p, nullptr, &contents))
            Unsupported("world contents are not prepared");
        if (contents && output)
        {
            auto *e = entities ? entities->GetClientEntity(0) : nullptr;
            *output = e ? static_cast<IClientUnknown *>(e) : nullptr;
        }
        CUtlVector<ICollideable *> nearby;
        propProvider.GetAllStaticPropsInAABB(p, p, &nearby);
        for (int i = 0; i < nearby.Count(); ++i)
        {
            const int extra = GetPointContents_Collideable(nearby[i], p);
            if (extra)
            {
                contents |= extra;
                if (output)
                    *output = nearby[i]->GetEntityHandle();
            }
        }
        for (auto h : EntitySnapshot())
        {
            auto *u = Valid(h);
            if (!u)
                continue;
            auto *c = u->GetCollideable();
            if (Valid(h) != u || !c || c->GetSolid() != SOLID_BSP)
                continue;
            const int extra = GetPointContents_Collideable(c, p);
            if (extra)
            {
                contents |= extra;
                if (output)
                    *output = u;
            }
        }
        return contents;
    }
    int GetPointContents_Collideable(ICollideable *c, const Vector &p) override
    {
        if (!c)
            return CONTENTS_EMPTY;
        if (!propProvider.IsStaticProp(c->GetEntityHandle()) && c->GetSolid() != SOLID_BSP)
            return CONTENTS_EMPTY;
        Ray_t ray;
        ray.Init(p, p);
        trace_t t;
        ClipRayToCollideable(ray, 0xffffffffu, c, &t);
        return t.startsolid || t.allsolid ? t.contents : CONTENTS_EMPTY;
    }
    void SetupLeafAndEntityListBox(const Vector &a, const Vector &b, CTraceListData &data) override
    {
        QueryGuard query;
        data.Reset();
        CUtlVector<int> leaves;
        if (!BlueSource::GetWorldLeavesInAABB(a, b, &leaves))
            Unsupported("leaf data unavailable");
        for (int i = 0; i < leaves.Count(); ++i)
            data.AddLeaf(leaves[i]);
        for (auto h : EntitySnapshot())
        {
            auto *u = Valid(h);
            if (!u)
                continue;
            auto *c = u->GetCollideable();
            if (Valid(h) != u || !c)
                continue;
            Vector mins, maxs;
            c->WorldSpaceSurroundingBounds(&mins, &maxs);
            if (Valid(h) != u)
                continue;
            bool overlap = true;
            for (int k = 0; k < 3; ++k)
                if (mins[k] > b[k] || maxs[k] < a[k])
                    overlap = false;
            if (overlap)
                data.EnumElement(u);
        }
    }
    void SetupLeafAndEntityListRay(const Ray_t &ray, CTraceListData &data) override
    {
        Vector a, b;
        for (int i = 0; i < 3; ++i)
        {
            a[i] = (std::min)(ray.m_Start[i], ray.m_Start[i] + ray.m_Delta[i]) - ray.m_Extents[i];
            b[i] = (std::max)(ray.m_Start[i], ray.m_Start[i] + ray.m_Delta[i]) + ray.m_Extents[i];
        }
        SetupLeafAndEntityListBox(a, b, data);
    }
    void TraceRayAgainstLeafAndEntityList(const Ray_t &ray, CTraceListData &, unsigned mask, ITraceFilter *f,
                                          trace_t *output) override
    {
        TraceRay(ray, mask, f, output);
    } // 完整追踪保证正确性；列表优化后续接入。 / Full tracing preserves correctness without relying on stale
      // lists.
    void SweepCollideable(ICollideable *c, const Vector &a, const Vector &b, const QAngle &angles,
                          unsigned mask, ITraceFilter *f, trace_t *output) override
    {
        if (!c)
            throw std::invalid_argument("Missing sweep shape.");
        if (c->GetSolid() != SOLID_BBOX || angles != QAngle(0, 0, 0))
            Unsupported("non-axis-aligned moving shape sweep");
        Ray_t ray;
        ray.Init(a, b, c->OBBMins(), c->OBBMaxs());
        TraceRay(ray, mask, f, output);
    }
    void EnumerateEntities(const Vector &a, const Vector &b, IEntityEnumerator *e) override
    {
        QueryGuard query;
        if (!e)
            throw std::invalid_argument("Missing client enumerator.");
        CTraceListData list;
        SetupLeafAndEntityListBox(a, b, list);
        std::vector<CBaseHandle> handles;
        for (int i = 0; i < list.EntityCount(); ++i)
            handles.push_back(list.m_aEntityList[i]->GetRefEHandle());
        for (auto h : handles)
            if (auto *u = Valid(h))
                if (!e->EnumEntity(u))
                    break;
    }
    void EnumerateEntities(const Ray_t &ray, bool triggers, IEntityEnumerator *e) override
    {
        QueryGuard query;
        if (!e)
            throw std::invalid_argument("Missing client enumerator.");
        CTraceListData list;
        SetupLeafAndEntityListRay(ray, list);
        std::vector<CBaseHandle> handles;
        for (int i = 0; i < list.EntityCount(); ++i)
            handles.push_back(list.m_aEntityList[i]->GetRefEHandle());
        for (auto h : handles)
        {
            auto *u = Valid(h);
            if (!u)
                continue;
            auto *c = u->GetCollideable();
            if (Valid(h) != u || !c)
                continue;
            const int flags = c->GetSolidFlags();
            if (Valid(h) != u)
                continue;
            if (bool(flags & FSOLID_TRIGGER) != triggers)
                continue;
            Vector mins, maxs;
            if (triggers && (flags & FSOLID_USE_TRIGGER_BOUNDS))
                c->WorldSpaceTriggerBounds(&mins, &maxs);
            else
                c->WorldSpaceSurroundingBounds(&mins, &maxs);
            if (Valid(h) != u)
                continue;
            trace_t t;
            BlueSource::EntityBoxTrace::Cast(ray, mins, maxs, CONTENTS_SOLID, 0xffffffffu, t);
            if (t.DidHit() && !e->EnumEntity(u))
                break;
        }
    }
    int GetStatByIndex(int index, bool clear) override
    {
        if (index)
            return 0;
        int n = queries;
        if (clear)
            queries = 0;
        return n;
    }
    void GetBrushesInAABB(const Vector &a, const Vector &b, CUtlVector<int> *output, int mask) override
    {
        WorldTrace().GetBrushesInAABB(a, b, output, mask);
    }
    CPhysCollide *GetCollidableFromDisplacementsInAABB(const Vector &a, const Vector &b) override
    {
        return WorldTrace().GetCollidableFromDisplacementsInAABB(a, b);
    }
    bool GetBrushInfo(int i, CUtlVector<Vector4D> *planes, int *contents) override
    {
        return WorldTrace().GetBrushInfo(i, planes, contents);
    }
    bool PointOutsideWorld(const Vector &p) override
    {
        return WorldTrace().PointOutsideWorld(p);
    }
    int GetLeafContainingPoint(const Vector &p) override
    {
        return WorldTrace().GetLeafContainingPoint(p);
    }
} traceProvider;
} // namespace
bool BlueBridge_InitializeClientCollision()
{
    HMODULE module = GetModuleHandleW(L"client.dll");
    auto factory =
        module ? reinterpret_cast<CreateInterfaceFn>(GetProcAddress(module, "CreateInterface")) : nullptr;
    entities = factory
                   ? static_cast<IClientEntityList *>(factory(VCLIENTENTITYLIST_INTERFACE_VERSION, nullptr))
                   : nullptr;
    if (!entities || !BlueBridge_GetStaticPropManager() || !BlueBridge_GetServerEngineTrace())
        return false;
    if (BlueBridge_RegisterSourceTestInterface(INTERFACEVERSION_ENGINETRACE_CLIENT, &traceProvider) != 1u)
        return false;
    if (BlueBridge_RegisterSourceTestInterface(INTERFACEVERSION_STATICPROPMGR_CLIENT, &propProvider) != 1u)
    {
        BlueBridge_UnregisterSourceTestInterface(INTERFACEVERSION_ENGINETRACE_CLIENT, &traceProvider);
        return false;
    }
    return true;
}
void BlueBridge_ClearClientPropShadows()
{
    if (activeQueries)
        throw std::runtime_error("Cannot replace static scene inside a client collision callback.");
    propHandles.clear();propIndices.clear();props.clear();
}
void BlueBridge_ShutdownClientCollision()
{
    BlueBridge_UnregisterSourceTestInterface(INTERFACEVERSION_ENGINETRACE_CLIENT, &traceProvider);
    BlueBridge_UnregisterSourceTestInterface(INTERFACEVERSION_STATICPROPMGR_CLIENT, &propProvider);
    propHandles.clear();propIndices.clear();props.clear();
    entities = nullptr;
}
