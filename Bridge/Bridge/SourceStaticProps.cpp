// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

// Source 接口使用窄字符 ABI。
// Source interfaces use the narrow-character ABI.
#ifdef UNICODE
#undef UNICODE
#endif
#ifdef _UNICODE
#undef _UNICODE
#endif
#ifndef COMPILER_MSVC
#define COMPILER_MSVC 1
#endif
#ifndef COMPILER_MSVC64
#define COMPILER_MSVC64 1
#endif
#ifndef PLATFORM_64BITS
#define PLATFORM_64BITS 1
#endif

#include "BridgeExport.h"
#include "SourceEngineServerBase.h"
#include "SourceEntityBoxTrace.h"
#include "SourceStaticPropLoader.h"
#include "BlueFrustumAPI.h"
#include "BlueMaterialCatalogAPI.h"
#include "BlueClientHostAPI.h"
#include "engine/ICollideable.h"
#include "engine/IStaticPropMgr.h"
#include "ihandleentity.h"
#include <cassert>

#include <cfloat>
#include <cstdio>
#include <memory>
#include <type_traits>
#include <unordered_map>

extern "C" BLUE_BRIDGE_API uint32_t __cdecl BlueBridge_RegisterSourceTestInterface(const char *, void *);
void BlueBridge_UnregisterSourceTestInterface(const char *, void *);
BlueSource::EngineServerBase *BlueBridge_GetConfiguredEngineServer();
const model_t *BlueBridge_GetModelIdentityByName(const char *, int *);
BlueClientHost BlueBridge_GetNativeClientHost();

void BlueBridge_ClearClientPropShadows();
void BlueBridge_CreateStaticPropPhysics(IPhysicsEnvironment*,void*,const float*,uint32_t,
    const uint32_t*,uint32_t);
#include "BlueSourceModelPacket.h"
uint32_t __cdecl BlueBridge_SubmitModelPacket(const BlueSourceModelPacket*);
namespace
{
using Result = BlueEntityResult;

const BlueStaticPropAPI &SceneAPI()
{
    const auto &api = BlueWorldServiceBinding::Acquire<BlueStaticPropAPI>("BlueEngine_GetStaticPropAPI", 1);
    if (!api.Create || !api.Destroy || !api.Import || !api.Status || !api.ReadProp || !api.QueryBox ||
        !api.Cast || !api.ReadCollision || !api.SetPhysicsReady || !api.Clear)
    {
        throw std::runtime_error("Engine static-prop API is incomplete.");
    }
    return api;
}

const BlueModelAssetAPI &ModelAPI()
{
    return BlueWorldServiceBinding::Acquire<BlueModelAssetAPI>("BlueEngine_GetModelAssetAPI", 1);
}

void RequireResult(Result result, const char *operation)
{
    if (result != Result::Ok)
        throw std::runtime_error(std::string(operation) +
                                 ": Engine status=" + std::to_string(uint32_t(result)));
}

void ReportError(const char *text)
{
    BlueTier0Binding::Get().WriteText(BlueTier0LogLevel::Error, "StaticProps", text);
}

class StaticPropManager;

// 这里只保存 SDK 返回引用所需的 ABI 外壳，几何和查询状态由 Engine 持有。
// These shadows provide SDK reference lifetimes; Engine owns scene geometry.
class PropShadow final : public ICollideable, public IHandleEntity
{
  public:
    PropShadow(StaticPropManager &owner, uint32_t index, const BlueStaticProp &info, uint32_t epoch,
               const std::string &name);

    const char* ModelName() const{return m_modelName.c_str();}
    IHandleEntity *GetEntityHandle() override
    {
        return this;
    }
    void SetRefEHandle(const CBaseHandle &handle) override
    {
        if (handle != m_handle)
            throw std::runtime_error("Static-prop handles are immutable.");
    }
    const CBaseHandle &GetRefEHandle() const override
    {
        return m_handle;
    }
    const Vector &OBBMinsPreScaled() const override
    {
        return m_mins;
    }
    const Vector &OBBMaxsPreScaled() const override
    {
        return m_maxs;
    }
    const Vector &OBBMins() const override
    {
        return m_mins;
    }
    const Vector &OBBMaxs() const override
    {
        return m_maxs;
    }
    void WorldSpaceTriggerBounds(Vector *minimum, Vector *maximum) const override;
    bool TestCollision(const Ray_t &ray, unsigned int mask, trace_t &trace) override;
    bool TestHitboxes(const Ray_t &, unsigned int, trace_t &) override
    {
        return false;
    }
    // 每次从当前服务器目录解析，切图后不复用旧关卡的模型编号。
    // Resolve against the current catalog rather than retain a retired level index.
    int GetCollisionModelIndex() override
    {
        int index = -1;
        BlueBridge_GetModelIdentityByName(m_modelName.c_str(), &index);
        return index;
    }
    const model_t *GetCollisionModel() override
    {
        return BlueBridge_GetModelIdentityByName(m_modelName.c_str(), nullptr);
    }
    const Vector &GetCollisionOrigin() const override
    {
        return m_origin;
    }
    const QAngle &GetCollisionAngles() const override
    {
        return m_angles;
    }
    const matrix3x4_t &CollisionToWorldTransform() const override
    {
        return m_matrix;
    }
    SolidType_t GetSolid() const override
    {
        return static_cast<SolidType_t>(m_solid);
    }
    int GetSolidFlags() const override
    {
        return m_solid ? 0 : FSOLID_NOT_SOLID;
    }
    // 当前为服务端提供者，没有客户端渲染对象。
    // This server-side provider has no client rendering object.
    IClientUnknown *GetIClientUnknown() override
    {
        return nullptr;
    }
    int GetCollisionGroup() const override
    {
        return COLLISION_GROUP_NONE;
    }
    void WorldSpaceSurroundingBounds(Vector *minimum, Vector *maximum) override
    {
        WorldSpaceTriggerBounds(minimum, maximum);
    }
    bool ShouldTouchTrigger(int flags) const override
    {
        return m_solid != SOLID_NONE && (flags & FSOLID_TRIGGER) != 0;
    }
    const matrix3x4_t *GetRootParentToWorldTransform() const override
    {
        return nullptr;
    }

  private:
    StaticPropManager &m_owner;
    uint32_t m_index;
    uint32_t m_solid;
    std::string m_modelName;
    CBaseHandle m_handle;
    Vector m_mins, m_maxs, m_origin, m_worldMins, m_worldMaxs;
    QAngle m_angles;
    matrix3x4_t m_matrix;
};

class StaticPropManager final : public IStaticPropMgrServer
{
  public:
    bool Initialize(const wchar_t *gameDirectory)
    {
        std::wstring executable = L"BlueBridge";
        std::wstring option = L"-game";
        std::wstring directory = gameDirectory;
        wchar_t *arguments[]{executable.data(), option.data(), directory.data()};
        std::string error;
        if (!m_content.Initialize(3, arguments, error))
            throw std::runtime_error(error);
        RequireResult(SceneAPI().Create(&m_scene), "Create static scene");
        return true;
    }

    ~StaticPropManager()
    {
        if (m_scene)
            SceneAPI().Destroy(m_scene);
        if (m_models)
            ModelAPI().Destroy(m_models);
    }

    void Load(const std::vector<uint8_t> &bsp)
    {
        std::string error;
        if (!m_content.MountMapPak(bsp.data(), bsp.size(), "static-prop-map", error))
            throw std::runtime_error(error);
        const auto instances = BlueSource::StaticProps::ReadInstances(bsp);
        if (m_epoch >= 2047)
            throw std::runtime_error("Static-prop SDK handle epoch exhausted; restart the process.");
        const uint32_t nextEpoch = m_epoch + 1;

        BlueModelCatalog catalog = 0;
        RequireResult(ModelAPI().Create(&catalog), "Create static-prop model catalog");
        struct CatalogGuard
        {
            BlueModelCatalog value;
            ~CatalogGuard()
            {
                if (value)
                    ModelAPI().Destroy(value);
            }
        } guard{catalog};

        BlueSource::StaticProps::DecodedScene decoded;
        struct ModelRecord
        {
            uint32_t index;
            BlueEntityBounds bounds;
            bool fallback;
        };
        struct HullSpan
        {
            uint32_t first;
            uint32_t count;
        };
        std::map<std::string, ModelRecord> models;
        std::map<std::pair<std::string, uint32_t>, HullSpan> hulls;

        for (const auto &instance : instances)
        {
            auto found = models.find(instance.model);
            if (found == models.end())
            {
                BlueSource::DecodedModel model;
                bool fallback = false;
                try { model = BlueSource::MdlLoader::Load(m_content, instance.model); }
                catch (const std::runtime_error &error)
                {
                    BlueTier0Binding::Get().WriteText(BlueTier0LogLevel::Warning, "StaticProps",
                        ("Using error model without fabricated physics for " + instance.model + ": " + error.what()).c_str());
                    model = BlueSource::MdlLoader::Load(m_content, "models/error.mdl");
                    model.name = instance.model;
                    fallback = true;
                }
                const auto definition = model.Definition();
                uint32_t modelIndex = 0;
                RequireResult(ModelAPI().Add(catalog, &definition, &modelIndex), "Import static-prop model");
                found = models.emplace(instance.model, ModelRecord{modelIndex, model.hull, fallback}).first;
            }

            BlueStaticProp prop = instance.prop;
            prop.model = found->second.index;
            if (found->second.fallback)
                prop.solid = SOLID_NONE;
            for (int axis = 0; axis < 3; ++axis)
            {
                prop.localMins[axis] = found->second.bounds.mins[axis];
                prop.localMaxs[axis] = found->second.bounds.maxs[axis];
            }

            const auto key = std::make_pair(instance.model, prop.solid);
            auto span = hulls.find(key);
            if (span == hulls.end())
            {
                const uint32_t first = uint32_t(decoded.hulls.size());
                if (prop.solid == SOLID_BBOX)
                    BlueSource::StaticProps::AddBoxHull(prop, decoded);
                else if (prop.solid == SOLID_VPHYSICS)
                {
                    const auto vertexCount = decoded.vertices.size(), indexCount = decoded.indices.size();
                    try
                    {
                        const auto mdl = BlueSource::StaticProps::ReadFile(m_content, instance.model);
                        const auto phy = BlueSource::StaticProps::ReadFile(
                            m_content, instance.model.substr(0, instance.model.size() - 4) + ".phy");
                        const uint32_t checksum = BlueSource::StaticProps::Bytes(mdl).Read<uint32_t>(8);
                        BlueSource::StaticProps::ReadPhysics(phy, checksum, decoded);
                    }
                    catch (const std::runtime_error &error)
                    {
                        decoded.hulls.resize(first);
                        decoded.vertices.resize(vertexCount);
                        decoded.indices.resize(indexCount);
                        BlueTier0Binding::Get().WriteText(BlueTier0LogLevel::Warning, "StaticProps",
                            ("Collision unavailable for " + instance.model + ": " + error.what()).c_str());
                    }
                }
                span = hulls.emplace(key, HullSpan{first, uint32_t(decoded.hulls.size()) - first}).first;
            }
            prop.firstHull = span->second.first;
            prop.hullCount = span->second.count;
            if (prop.solid == SOLID_VPHYSICS && !prop.hullCount)
                prop.solid = SOLID_NONE;
            // PHY 的凸体可能超出 MDL 头部包围盒，查询范围必须覆盖真实碰撞几何。
            // Include every decoded collision point in the SDK/native bounds.
            for (uint32_t hullIndex = 0; hullIndex < prop.hullCount; ++hullIndex)
            {
                const auto &hull = decoded.hulls[prop.firstHull + hullIndex];
                for (uint32_t vertexIndex = 0; vertexIndex < hull.vertexCount; ++vertexIndex)
                {
                    const auto &vertex = decoded.vertices[hull.firstVertex + vertexIndex];
                    for (int axis = 0; axis < 3; ++axis)
                    {
                        prop.localMins[axis] = (std::min)(prop.localMins[axis], vertex.position[axis]);
                        prop.localMaxs[axis] = (std::max)(prop.localMaxs[axis], vertex.position[axis]);
                    }
                }
            }
            decoded.props.push_back(prop);
        }

        std::vector<std::unique_ptr<PropShadow>> shadows;
        std::unordered_map<const IHandleEntity *, uint32_t> pointers;
        std::unordered_map<int, uint32_t> handles;
        for (uint32_t index = 0; index < decoded.props.size(); ++index)
        {
            auto shadow = std::make_unique<PropShadow>(*this, index, decoded.props[index], nextEpoch,
                                                       instances[index].model);
            pointers.emplace(shadow.get(), index);
            handles.emplace(shadow->GetRefEHandle().ToInt(), index);
            shadows.push_back(std::move(shadow));
        }

        const auto definition = decoded.Definition();
        RequireResult(SceneAPI().Import(m_scene, &definition), "Commit static-prop scene");
        if (m_models)
            RequireResult(ModelAPI().Destroy(m_models), "Release old static-prop models");
        m_models = catalog;
        guard.value = 0;
        m_shadows.swap(shadows);
        m_pointers.swap(pointers);
        m_handles.swap(handles);
        m_epoch = nextEpoch;

        const auto status = Status();
        char message[256]{};
        std::snprintf(
            message, sizeof(message),
            "Loaded %u static props; %u convex pieces, %u collision triangles. Awaiting Jolt cooking.",
            status.propCount, status.hullCount, status.indexCount / 3);
        BlueTier0Binding::Get().WriteText(BlueTier0LogLevel::Info, "StaticProps", message);
    }

    BlueStaticSceneStatus Status() const
    {
        BlueStaticSceneStatus status{};
        status.size = sizeof(status);
        RequireResult(SceneAPI().Status(m_scene, &status), "Read static scene status");
        return status;
    }

    uint64_t RenderInstance(uint32_t index)const{return (uint64_t(1)<<63)|(uint64_t(m_epoch)<<32)|(index+1);}
    void DrawModels()
    {
        const auto &clients=BlueWorldServiceBinding::Acquire<BlueClientHostAPI>("BlueEngine_GetClientHostAPI",1);
        const auto &frustum=BlueWorldServiceBinding::Acquire<BlueFrustumAPI>("BlueEngine_GetFrustumAPI",1);
        const auto &catalog=BlueWorldServiceBinding::Acquire<BlueMaterialCatalogAPI>("BlueEngine_GetMaterialCatalogAPI",1);
        float view[16],projection[16];RequireResult(clients.Matrices(BlueBridge_GetNativeClientHost(),view,projection),"Read static-prop view");
        BlueRenderDeviceInfo device{sizeof(device)};RequireResult(catalog.Device(&device),"Read clip convention");
        for(uint32_t i=0;i<m_shadows.size();++i)
        {
            Vector mins,maxs;m_shadows[i]->WorldSpaceTriggerBounds(&mins,&maxs);
            BlueEntityBounds bounds{sizeof(bounds),{mins.x,-maxs.y,mins.z},{maxs.x,-mins.y,maxs.z}};
            uint32_t visible=0;RequireResult(frustum.BoxVisible(projection,&bounds,device.homogeneousDepth,&visible),"Cull static-prop bounds");
            if(!visible)continue;
            BlueStaticProp info{sizeof(info)};RequireResult(SceneAPI().ReadProp(m_scene,i,&info),"Read static model pose");
            BlueSourceModelPacket packet{};packet.size=sizeof(packet);packet.name=m_shadows[i]->ModelName();
            packet.instance=(uint64_t(1)<<63)|(uint64_t(m_epoch)<<32)|(i+1);
            std::copy_n(m_shadows[i]->CollisionToWorldTransform().Base(),12,packet.transform);
            packet.skin=info.skin;packet.viewModelFov=54;std::fill_n(packet.color,4,1.f);
            BlueBridge_SubmitModelPacket(&packet);
        }
    }
    void SetPhysicsReady(bool ready)
    {
        RequireResult(SceneAPI().SetPhysicsReady(m_scene, ready ? 1u : 0u), "Set static-prop physics state");
    }

    Result ReadCollision(BlueStaticVertex *vertices, uint32_t vertexCapacity, uint32_t *indices,
                         uint32_t indexCapacity, uint32_t *vertexCount, uint32_t *indexCount)
    {
        return SceneAPI().ReadCollision(m_scene, vertices, vertexCapacity, indices, indexCapacity,
                                        vertexCount, indexCount);
    }

    void Clear()
    {
        RequireResult(SceneAPI().Clear(m_scene), "Clear static scene");
        m_pointers.clear();
        m_handles.clear();
        m_shadows.clear();
        if (m_models)
            RequireResult(ModelAPI().Destroy(m_models), "Destroy static-prop model catalog");
        m_models = 0;
        m_content.UnmountMapPak();
    }

    void CreateVPhysicsRepresentations(IPhysicsEnvironment *environment, IVPhysicsKeyHandler *, void *gameData) override
    {
        if (!Status().physicsReady)
            throw std::runtime_error("Static props have not been cooked into the standalone Jolt world.");
        uint32_t vertexCount=0,indexCount=0;
        const auto result=ReadCollision(nullptr,0,nullptr,0,&vertexCount,&indexCount);
        if(result!=Result::Ok && result!=Result::BufferTooSmall)
            RequireResult(result,"Count static-prop collision mesh");
        // 无碰撞道具的地图不需要空形状；有几何时同步复制到真实 Jolt 刚体。
        // Maps without solid props need no shape; otherwise Jolt synchronously cooks the mesh.
        if(!vertexCount || !indexCount)return;
        std::vector<BlueStaticVertex> vertices(vertexCount);
        std::vector<uint32_t> indices(indexCount);
        RequireResult(ReadCollision(vertices.data(),vertexCount,indices.data(),indexCount,
            &vertexCount,&indexCount),"Read static-prop collision mesh");
        BlueBridge_CreateStaticPropPhysics(environment,gameData,vertices.front().position,
            vertexCount,indices.data(),indexCount);
    }

    bool IsStaticProp(IHandleEntity *entity) const override
    {
        return m_pointers.find(entity) != m_pointers.end();
    }

    bool IsStaticProp(CBaseHandle handle) const override
    {
        return m_handles.find(handle.ToInt()) != m_handles.end();
    }

    ICollideable *GetStaticPropByIndex(int index) override
    {
        return index >= 0 && size_t(index) < m_shadows.size() ? m_shadows[size_t(index)].get() : nullptr;
    }

    void TraceRayAgainstStaticProp(const Ray_t &ray, int index, trace_t &trace) override
    {
        BlueSource::EntityBoxTrace::Clear(ray, trace);
        if (index >= 0 && size_t(index) < m_shadows.size())
            Trace(ray, uint32_t(index), 0xffffffffu, trace);
    }

    bool Trace(const Ray_t &ray, uint32_t index, uint32_t mask, trace_t &trace)
    {
        // 本地 SDK 的 Ray_t 只表达射线或世界轴对齐的扫掠盒。
        // This SDK's Ray_t represents rays and world-aligned swept boxes.
        BlueStaticCast query{};
        query.size = sizeof(query);
        query.propIndex = index;
        query.collisionMask = mask;
        for (int axis = 0; axis < 3; ++axis)
        {
            const float sign = axis == 1 ? -1.f : 1.f;
            query.start[axis] = ray.m_Start[axis] * sign;
            query.end[axis] = (ray.m_Start[axis] + ray.m_Delta[axis]) * sign;
            query.halfExtents[axis] = ray.m_IsRay ? 0.f : ray.m_Extents[axis];
        }
        BlueStaticHit result{};
        result.size = sizeof(result);
        RequireResult(SceneAPI().Cast(m_scene, &query, &result), "Trace static prop");
        BlueSource::EntityBoxTrace::Clear(ray, trace);
        if (!result.hit)
            return false;
        trace.fraction = result.fraction;
        trace.startsolid = (result.flags & BLUE_STATIC_START_SOLID) != 0;
        trace.allsolid = (result.flags & BLUE_STATIC_ALL_SOLID) != 0;
        trace.fractionleftsolid = result.exitFraction;
        trace.contents = CONTENTS_SOLID;
        trace.hitbox = int(index) + 1;
        trace.surface.name = "**staticprop**";
        for (int axis = 0; axis < 3; ++axis)
        {
            trace.endpos[axis] = trace.startpos[axis] + ray.m_Delta[axis] * trace.fraction;
            trace.plane.normal[axis] = axis == 1 ? -result.normal[axis] : result.normal[axis];
            if (trace.plane.normal[axis] < 0)
                trace.plane.signbits |= uint8_t(1u << axis);
        }
        trace.plane.dist = result.planeDistance;
        trace.plane.type = 3;
        for (int axis = 0; axis < 3; ++axis)
            if (trace.plane.normal[axis] == 1 && trace.plane.normal[(axis + 1) % 3] == 0 &&
                trace.plane.normal[(axis + 2) % 3] == 0)
                trace.plane.type = uint8_t(axis);

        // Source 把静态道具命中归到 world，并用 hitbox 区分道具编号。
        // Never cast a prop shadow into a fake CBaseEntity.
        if (auto *server = BlueBridge_GetConfiguredEngineServer())
            if (auto *world = server->Entities().At(0))
                if (auto *unknown = world->GetUnknown())
                    trace.m_pEnt = unknown->GetBaseEntity();
        return true;
    }

    void GetAllStaticProps(CUtlVector<ICollideable *> *output) override
    {
        if (!output)
            return;
        output->RemoveAll();
        for (const auto &shadow : m_shadows)
            output->AddToTail(shadow.get());
    }

    void Query(const BlueStaticBoxQuery &query, CUtlVector<ICollideable *> *output)
    {
        if (!output)
            return;
        uint32_t count = 0;
        const auto result = SceneAPI().QueryBox(m_scene, &query, nullptr, 0, &count);
        if (result != Result::Ok && result != Result::BufferTooSmall)
            RequireResult(result, "Count static-prop box matches");
        std::vector<uint32_t> indices(count);
        RequireResult(SceneAPI().QueryBox(m_scene, &query, indices.data(), count, &count),
                      "Query static props");
        output->RemoveAll();
        for (uint32_t index : indices)
            output->AddToTail(m_shadows.at(index).get());
    }

    void GetAllStaticPropsInAABB(const Vector &minimum, const Vector &maximum,
                                 CUtlVector<ICollideable *> *output) override
    {
        BlueStaticBoxQuery query{};
        query.size = sizeof(query);
        for (int axis = 0; axis < 3; ++axis)
        {
            if (minimum[axis] > maximum[axis])
                throw std::runtime_error("Reversed static-prop query bounds.");
            query.center[axis] = (minimum[axis] + maximum[axis]) * 0.5f * (axis == 1 ? -1.f : 1.f);
            query.halfAxes[axis * 3 + axis] = (maximum[axis] - minimum[axis]) * 0.5f;
        }
        Query(query, output);
    }

    void GetAllStaticPropsInOBB(const Vector &center, const Vector &x, const Vector &y, const Vector &z,
                                CUtlVector<ICollideable *> *output) override
    {
        BlueStaticBoxQuery query{};
        query.size = sizeof(query);
        const Vector axes[]{x, y, z};
        for (int axis = 0; axis < 3; ++axis)
        {
            const float sign = axis == 1 ? -1.f : 1.f;
            query.center[axis] = center[axis] * sign;
            for (int basis = 0; basis < 3; ++basis)
                query.halfAxes[basis * 3 + axis] = axes[basis][axis] * sign;
        }
        Query(query, output);
    }

  private:
    ContentSystem m_content;
    BlueStaticScene m_scene = 0;
    BlueModelCatalog m_models = 0;
    uint32_t m_epoch = 0;
    std::vector<std::unique_ptr<PropShadow>> m_shadows;
    std::unordered_map<const IHandleEntity *, uint32_t> m_pointers;
    std::unordered_map<int, uint32_t> m_handles;
};

PropShadow::PropShadow(StaticPropManager &owner, uint32_t index, const BlueStaticProp &info, uint32_t epoch,
                       const std::string &name)
    : m_owner(owner), m_index(index), m_solid(info.solid), m_modelName(name)
{
    // 高序列位与 EdictStore 的 15 位序列范围分离；entry 始终不越界。
    // Keep prop handles distinct from edicts and within the SDK entry range.
    const uint32_t page = index / NUM_ENT_ENTRIES;
    const uint32_t serial = 0x8000u | (epoch << 4) | page;
    m_handle.Init(int(index % NUM_ENT_ENTRIES), int(serial));
    m_mins.Init(info.localMins[0], -info.localMaxs[1], info.localMins[2]);
    m_maxs.Init(info.localMaxs[0], -info.localMins[1], info.localMaxs[2]);
    m_origin.Init(info.localToWorld[3], -info.localToWorld[7], info.localToWorld[11]);
    m_angles.Init(info.angles[0], -info.angles[1], -info.angles[2]);
    for (int row = 0; row < 3; ++row)
        for (int column = 0; column < 4; ++column)
            m_matrix[row][column] =
                info.localToWorld[row * 4 + column] * (row == 1 ? -1.f : 1.f) * (column == 1 ? -1.f : 1.f);

    m_worldMins.Init(FLT_MAX, FLT_MAX, FLT_MAX);
    m_worldMaxs.Init(-FLT_MAX, -FLT_MAX, -FLT_MAX);
    for (int corner = 0; corner < 8; ++corner)
        for (int row = 0; row < 3; ++row)
        {
            float value = m_matrix[row][3];
            for (int axis = 0; axis < 3; ++axis)
                value += m_matrix[row][axis] * ((corner & (1 << axis)) ? m_maxs[axis] : m_mins[axis]);
            m_worldMins[row] = (std::min)(m_worldMins[row], value);
            m_worldMaxs[row] = (std::max)(m_worldMaxs[row], value);
        }
}

void PropShadow::WorldSpaceTriggerBounds(Vector *minimum, Vector *maximum) const
{
    if (minimum)
        *minimum = m_worldMins;
    if (maximum)
        *maximum = m_worldMaxs;
}

bool PropShadow::TestCollision(const Ray_t &ray, unsigned int mask, trace_t &trace)
{
    return m_owner.Trace(ray, m_index, mask, trace);
}

static_assert(!std::is_abstract_v<StaticPropManager>);
static_assert(!std::is_abstract_v<PropShadow>);
std::unique_ptr<StaticPropManager> g_manager;
} // namespace

bool BlueBridge_InitializeStaticProps(const wchar_t *directory)
{
    if (g_manager)
        return true;
    try
    {
        if (!directory || !directory[0])
            throw std::runtime_error("Missing static-prop game directory.");
        // 先诊断旧 Engine，再使用共享函数表绑定，避免把缺少导出变成主动终止。
        // Diagnose an outdated Engine before entering the shared API binding.
        const HMODULE engine = GetModuleHandleW(L"Engine.dll");
        using QueryAPI = const BlueStaticPropAPI *(__cdecl *)(uint32_t, uint32_t);
        const auto query =
            engine ? reinterpret_cast<QueryAPI>(GetProcAddress(engine, "BlueEngine_GetStaticPropAPI"))
                   : nullptr;
        if (!query || !query(1, sizeof(BlueStaticPropAPI)))
            throw std::runtime_error(
                "Rebuild and copy Engine.dll: static-prop API v1 is missing or incompatible.");
        auto manager = std::make_unique<StaticPropManager>();
        manager->Initialize(directory);
        if (BlueBridge_RegisterSourceTestInterface(INTERFACEVERSION_STATICPROPMGR_SERVER, manager.get()) !=
            1u)
            return false;
        g_manager = std::move(manager);
        BlueTier0Binding::Get().WriteText(
            BlueTier0LogLevel::Info, "StaticProps",
            "StaticPropMgrServer002 registered; geometry queries use Engine-owned static scenes.");
        return true;
    }
    catch (const std::exception &error)
    {
        ReportError(error.what());
        return false;
    }
    catch (...)
    {
        ReportError("Unexpected static-prop initialization error.");
        return false;
    }
}

void BlueBridge_ShutdownStaticProps()
{
    if (!g_manager)
        return;
    BlueBridge_UnregisterSourceTestInterface(INTERFACEVERSION_STATICPROPMGR_SERVER, g_manager.get());
    g_manager.reset();
}

extern "C" BLUE_BRIDGE_API uint32_t __cdecl BlueBridge_PrepareStaticProps(const wchar_t *directory,
                                                                          const void *data, size_t size)
{
    try
    {
        if (!directory || !data || !size || size > 512u * 1024u * 1024u)
            return 0;
        if (!BlueBridge_InitializeStaticProps(directory))
            return 0;
        const auto *first = static_cast<const uint8_t *>(data);
        BlueBridge_ClearClientPropShadows();
        g_manager->Load(std::vector<uint8_t>(first, first + size));
        return 1;
    }
    catch (const std::exception &error)
    {
        ReportError(error.what());
        return 0;
    }
    catch (...)
    {
        ReportError("Unexpected static-prop import error.");
        return 0;
    }
}

extern "C" BLUE_BRIDGE_API uint32_t __cdecl BlueBridge_ReadStaticPropCollision(
    BlueStaticVertex *vertices, uint32_t vertexCapacity, uint32_t *indices, uint32_t indexCapacity,
    uint32_t *vertexCount, uint32_t *indexCount)
{
    try
    {
        if (!g_manager)
            return 0;
        const Result result = g_manager->ReadCollision(vertices, vertexCapacity, indices, indexCapacity,
                                                       vertexCount, indexCount);
        if (result == Result::BufferTooSmall)
            return 2;
        RequireResult(result, "Read static-prop collision mesh");
        return 1;
    }
    catch (const std::exception &error)
    {
        ReportError(error.what());
        return 0;
    }
    catch (...)
    {
        ReportError("Unexpected static-prop mesh read error.");
        return 0;
    }
}

extern "C" BLUE_BRIDGE_API uint32_t __cdecl BlueBridge_SetStaticPropPhysicsReady(uint32_t ready)
{
    try
    {
        if (!g_manager || ready > 1)
            return 0;
        g_manager->SetPhysicsReady(ready != 0);
        return 1;
    }
    catch (const std::exception &error)
    {
        ReportError(error.what());
        return 0;
    }
    catch (...)
    {
        ReportError("Unexpected static-prop physics state error.");
        return 0;
    }
}

// 只借用现有管理器，不创建第二份静态道具状态。
// Borrow the existing manager; never create a second prop world.
IStaticPropMgrServer *BlueBridge_GetStaticPropManager()
{
    return g_manager.get();
}

void BlueBridge_DrawStaticModels(){if(g_manager)g_manager->DrawModels();}

uint64_t BlueBridge_StaticPropRenderInstance(uint32_t index){return g_manager?g_manager->RenderInstance(index):0;}
