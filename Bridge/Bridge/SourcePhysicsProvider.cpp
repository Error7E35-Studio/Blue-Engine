// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

// SDK 布局和文本解析留在 Bridge，接触材质/规则/盒形真值由 Engine 持有。
// Bridge owns SDK layouts and text translation; Engine owns contact materials, rules and boxes.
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
#include "../../Blue Engine Core/Engine/BluePhysicsCatalogAPI.h"
#include "BlueWorldServiceBinding.h"
#include "SourceEntityBoxTrace.h"
#include "../../Blue Engine Core/Engine/BlueRigidBodyAPI.h"
#include "SourceStaticPropLoader.h"
#include "vcollide_parse.h"
#include "vphysics/performance.h"
#include "vphysics/stats.h"
#include "vphysics/vehicles.h"
#include "vphysics/friction.h"
#include "vphysics/player_controller.h"
#include "BridgeExport.h"
#include "cmodel.h"
#include "tier1/KeyValues.h"
#include "vphysics/collision_set.h"
#include "vphysics/object_hash.h"
#include "vphysics_interface.h"
#include "vphysics/constraints.h"
#include "BlueRigidJointAPI.h"
#include "BlueRigidContactQueryAPI.h"
#include "BlueShapeSweepAPI.h"
#include <algorithm>
#include <array>
#include <cassert>
#include <cctype>
#include <cmath>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <functional>
#include <map>
#include <memory>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

extern "C" uint32_t __cdecl BlueBridge_RegisterSourceTestInterface(const char *, void *);
void BlueBridge_UnregisterSourceTestInterface(const char *, void *);
namespace
{
using R = BlueEntityResult;
const BluePhysicsCatalogAPI &API()
{
    return BlueWorldServiceBinding::Acquire<BluePhysicsCatalogAPI>("BlueEngine_GetPhysicsCatalogAPI", 1);
}
void Need(R result, const char *operation)
{
    if (result != R::Ok)
        throw std::runtime_error(std::string(operation) +
                                 ": Engine status=" + std::to_string(uint32_t(result)));
}
[[noreturn]] void Unsupported(const char *method)
{
    auto message = std::string(method) + ": this Source rigid-body operation has not been implemented.";
    BlueTier0Binding::Get().WriteText(BlueTier0LogLevel::Error, "VPhysics", message.c_str());
    throw std::runtime_error(message);
}
std::string Lower(const char *raw)
{
    if (!raw)
        throw std::invalid_argument("Null property name.");
    std::string value = raw;
    for (char &c : value)
    {
        if (c >= 'A' && c <= 'Z')
            c += char('a' - 'A');
        if (c == '\\')
            c = '/';
    }
    return value;
}
std::string Sound(uint32_t id)
{
    uint32_t length = 0;
    const auto result = API().SoundName(id, nullptr, 0, &length);
    if (result != R::BufferTooSmall)
        Need(result, "Read contact sound size");
    std::string text(length, '\0');
    Need(API().SoundName(id, text.data(), length, &length), "Read contact sound");
    text.pop_back();
    return text;
}
struct SurfaceShadow
{
    surfacedata_t sdk{};
    BlueContactMaterial native{};
    bool valid = false;
};
class SurfaceProps final : public IPhysicsSurfaceProps
{
    std::map<int, SurfaceShadow> shadows;
    mutable std::map<uint32_t, std::string> sounds;
    mutable std::map<int, std::string> names;
    std::set<std::string> parsed;

  public:
    int ParseSurfaceData(const char *filename, const char *text) override
    {
        if (!filename || !*filename || !text)
            throw std::invalid_argument("Invalid surface input.");
        const auto file = Lower(filename);
        if (parsed.count(file))
            return SurfacePropCount();
        auto *root = new KeyValues("surfaces");
        KeyValues::AutoDelete cleanup(root);
        if (!root->LoadFromBuffer(filename, text))
            throw std::runtime_error("Surface KeyValues parse failed.");
        std::map<std::string, KeyValues *> definitions;
        std::vector<std::string> order;
        for (auto *block = root; block; block = block->GetNextKey())
        {
            auto key = Lower(block->GetName());
            if (key.empty() || key.size() > 127)
                throw std::runtime_error("Invalid surface name.");
            if (!definitions.count(key))
                order.push_back(key);
            definitions[key] = block;
        }
        struct Definition
        {
            BlueContactMaterial value{};
            std::array<std::string, 10> sounds;
        };
        std::map<std::string, Definition> resolved;
        std::set<std::string> active;
        static const char *soundKeys[]{"stepleft",     "stepright",   "impactsoft",   "impacthard",
                                       "scrapesmooth", "scraperough", "bulletimpact", "rolling",
                                       "break",        "strain"};
        std::function<Definition(const std::string &)> resolve = [&](const std::string &key) -> Definition {
            auto cached = resolved.find(key);
            if (cached != resolved.end())
                return cached->second;
            if (!active.insert(key).second)
                throw std::runtime_error("Surface inheritance cycle: " + key);
            auto found = definitions.find(key);
            Definition value;
            if (found == definitions.end())
            {
                int32_t index = -1;
                Need(API().FindSurface(key.c_str(), &index), "Resolve base contact material");
                value.value.size = sizeof(value.value);
                Need(API().ReadSurface(index, &value.value), "Read base contact material");
                for (int i = 0; i < 10; ++i)
                    value.sounds[i] = Sound(value.value.sounds[i]);
            }
            else
            {
                auto *block = found->second;
                const auto base = Lower(block->GetString("base", key == "default" ? "" : "default"));
                if (base.empty())
                {
                    value.value.size = sizeof(value.value);
                    Need(API().ReadSurface(0, &value.value), "Read default contact material");
                    for (int i = 0; i < 10; ++i)
                        value.sounds[i] = Sound(value.value.sounds[i]);
                }
                else
                    value = resolve(base);
                auto numeric = [&](const char *name, float &destination) {
                    if (auto *field = block->FindKey(name))
                        destination = field->GetFloat();
                };
                const char *physics[]{"friction", "elasticity", "density", "thickness", "dampening"};
                const char *audio[]{"audioreflectivity",    "audiohardnessfactor", "audioroughnessfactor",
                                    "scraperoughthreshold", "impacthardthreshold", "audiohardminvelocity"};
                for (int i = 0; i < 5; ++i)
                    numeric(physics[i], value.value.physics[i]);
                for (int i = 0; i < 6; ++i)
                    numeric(audio[i], value.value.audio[i]);
                numeric("maxspeedfactor", value.value.speedFactor);
                numeric("jumpfactor", value.value.jumpFactor);
                if (auto *field = block->FindKey("gamematerial"))
                {
                    const auto *material = field->GetString();
                    if (!material || !*material)
                        throw std::runtime_error("Empty game material code.");
                    value.value.gameMaterial =
                        std::isalpha(static_cast<unsigned char>(*material))
                            ? uint32_t(std::toupper(static_cast<unsigned char>(*material)))
                            : uint32_t(field->GetInt());
                }
                if (auto *field = block->FindKey("climbable"))
                    value.value.climbable = field->GetInt() != 0;
                for (int i = 0; i < 10; ++i)
                    if (auto *field = block->FindKey(soundKeys[i]))
                        value.sounds[i] = field->GetString();
                // Valve 脚本中使用的两个常见同义键。
                // Two aliases used by Valve surface scripts.
                if (auto *field = block->FindKey("bulletimpact"))
                    value.sounds[6] = field->GetString();
                if (auto *field = block->FindKey("strain"))
                    value.sounds[9] = field->GetString();
                strcpy_s(value.value.name, key.c_str());
            }
            active.erase(key);
            resolved[key] = value;
            return value;
        };
        for (const auto &key : order)
            resolve(key);
        std::vector<BlueContactMaterialInput> input;
        for (const auto &key : order)
        {
            auto &value = resolved.at(key);
            BlueContactMaterialInput entry{};
            entry.value = value.value;
            for (int i = 0; i < 10; ++i)
                entry.sounds[i] = value.sounds[i].c_str();
            input.push_back(entry);
        }
        if (input.empty())
            throw std::runtime_error("Surface file contains no definitions.");
        Need(API().CommitSurfaces(filename, input.data(), uint32_t(input.size())),
             "Commit contact material file");
        parsed.insert(file);
        const auto count = SurfacePropCount();
        char message[384];
        std::snprintf(message, sizeof(message), "Parsed %s: %zu definitions, %d total surfaces.", filename,
                      input.size(), count);
        BlueTier0Binding::Get().WriteText(BlueTier0LogLevel::Info, "VPhysics", message);
        return count;
    }
    int SurfacePropCount() const override
    {
        uint32_t count = 0;
        Need(API().SurfaceCount(&count), "Count contact materials");
        return int(count);
    }
    int GetSurfaceIndex(const char *name) const override
    {
        if (!name)
            return -1;
        int32_t index = -1;
        const auto result = API().FindSurface(name, &index);
        if (result != R::NotReady)
            Need(result, "Find contact material");
        return index;
    }
    void GetPhysicsProperties(int index, float *density, float *thickness, float *friction,
                              float *elasticity) const override
    {
        surfacephysicsparams_t value;
        GetPhysicsParameters(index, &value);
        if (density)
            *density = value.density;
        if (thickness)
            *thickness = value.thickness;
        if (friction)
            *friction = value.friction;
        if (elasticity)
            *elasticity = value.elasticity;
    }
    surfacedata_t *GetSurfaceData(int index) override
    {
        if (index < 0 || index >= SurfacePropCount())
            index = 0;
        BlueContactMaterial value{};
        value.size = sizeof(value);
        Need(API().ReadSurface(index, &value), "Read contact material");
        auto &shadow = shadows[index];
        if (!shadow.valid || std::memcmp(&shadow.native, &value, sizeof(value)))
        {
            // SDK 会直接写入 soundhandles，保持其对象地址和已缓存的声音句柄。
            // SDK writes soundhandles directly; preserve both address and cached handles.
            static_assert(sizeof(surfacephysicsparams_t) == sizeof(value.physics));
            static_assert(sizeof(surfaceaudioparams_t) == sizeof(value.audio));
            std::memcpy(&shadow.sdk.physics, value.physics, sizeof(value.physics));
            std::memcpy(&shadow.sdk.audio, value.audio, sizeof(value.audio));
            short handles[10];
            std::memcpy(handles, &shadow.sdk.soundhandles, sizeof(handles));
            for (int i = 0; i < 10; ++i)
                if (!shadow.valid || shadow.native.sounds[i] != value.sounds[i])
                    handles[i] = -1;
            std::memcpy(&shadow.sdk.sounds, value.sounds, sizeof(value.sounds));
            std::memcpy(&shadow.sdk.soundhandles, handles, sizeof(handles));
            shadow.sdk.game.maxSpeedFactor = value.speedFactor;
            shadow.sdk.game.jumpFactor = value.jumpFactor;
            shadow.sdk.game.material = static_cast<unsigned short>(value.gameMaterial);
            shadow.sdk.game.climbable = static_cast<unsigned char>(value.climbable);
            shadow.native = value;
            shadow.valid = true;
        }
        return &shadow.sdk;
    }
    const char *GetString(unsigned short index) const override
    {
        auto i = sounds.find(index);
        if (i == sounds.end())
            i = sounds.emplace(index, Sound(index)).first;
        return i->second.c_str();
    }
    const char *GetPropName(int index) const override
    {
        if (index < 0 || index >= SurfacePropCount())
            return nullptr;
        auto i = names.find(index);
        if (i == names.end())
        {
            BlueContactMaterial value{};
            value.size = sizeof(value);
            Need(API().ReadSurface(index, &value), "Read contact material name");
            i = names.emplace(index, value.name).first;
        }
        return i->second.c_str();
    }
    void SetWorldMaterialIndexTable(int *map, int count) override
    {
        if (count < 0)
            throw std::invalid_argument("Negative material map size.");
        Need(API().WorldMaterials(map, uint32_t(count)), "Set world contact-material map");
    }
    void GetPhysicsParameters(int index, surfacephysicsparams_t *output) const override
    {
        if (!output)
            return;
        if (index < 0 || index >= SurfacePropCount())
            index = 0;
        BlueContactMaterial value{};
        value.size = sizeof(value);
        Need(API().ReadSurface(index, &value), "Read contact physics parameters");
        std::memcpy(output, value.physics, sizeof(value.physics));
    }
};
class Relations final : public IPhysicsObjectPairHash
{
    uint64_t handle = 0;
    static uint64_t ID(void *p)
    {
        return uint64_t(reinterpret_cast<uintptr_t>(p));
    }

  public:
    Relations()
    {
        Need(API().CreateRelations(&handle), "Create object relation index");
    }
    ~Relations() override
    {
        API().DestroyRelations(handle);
    }
    void AddObjectPair(void *a, void *b) override
    {
        uint32_t value;
        Need(API().Pair(handle, ID(a), ID(b), 1, &value), "Add relation");
    }
    void RemoveObjectPair(void *a, void *b) override
    {
        uint32_t value;
        Need(API().Pair(handle, ID(a), ID(b), -1, &value), "Remove relation");
    }
    bool IsObjectPairInHash(void *a, void *b) override
    {
        uint32_t value;
        Need(API().Pair(handle, ID(a), ID(b), 0, &value), "Find relation");
        return value != 0;
    }
    void RemoveAllPairsForObject(void *a) override
    {
        Need(API().RemoveObject(handle, ID(a)), "Remove object relations");
    }
    bool IsObjectInHash(void *a) override
    {
        return GetPairCountForObject(a) != 0;
    }
    int GetPairCountForObject(void *a) override
    {
        uint32_t count = 0;
        auto result = API().Partners(handle, ID(a), nullptr, 0, &count);
        if (result != R::BufferTooSmall)
            Need(result, "Count relations");
        return int(count);
    }
    int GetPairListForObject(void *a, int max, void **output) override
    {
        if (max < 0 || (!output && max))
            throw std::invalid_argument("Invalid relation output.");
        std::vector<uint64_t> values(size_t(max), 0);
        uint32_t count = 0;
        auto result = API().Partners(handle, ID(a), values.data(), uint32_t(max), &count);
        if (result != R::BufferTooSmall)
            Need(result, "Read relations");
        const auto written = (std::min)(count, uint32_t(max));
        for (uint32_t i = 0; i < written; ++i)
            output[i] = reinterpret_cast<void *>(uintptr_t(values[i]));
        return int(written);
    }
};
class CollisionSet final : public IPhysicsCollisionSet
{
    uint64_t handle = 0;

  public:
    uint32_t count;
    explicit CollisionSet(uint32_t n) : count(n)
    {
        Need(API().CreateRules(n, &handle), "Create collision rules");
    }
    ~CollisionSet()
    {
        API().DestroyRules(handle);
    }
    void EnableCollisions(int a, int b) override
    {
        uint32_t result;
        Need(API().Rule(handle, uint32_t(a), uint32_t(b), 1, &result), "Enable collision pair");
    }
    void DisableCollisions(int a, int b) override
    {
        uint32_t result;
        Need(API().Rule(handle, uint32_t(a), uint32_t(b), -1, &result), "Disable collision pair");
    }
    bool ShouldCollide(int a, int b) override
    {
        uint32_t result;
        Need(API().Rule(handle, uint32_t(a), uint32_t(b), 0, &result), "Query collision pair");
        return result != 0;
    }
};
#include "SourceRigidPhysics.inl"
#include "SourceRigidPlayer.inl"
#include "SourceRigidShadow.inl"
#include "SourceRigidEnvironment.inl"

class Physics final : public IPhysics
{
    uint64_t module = 0;
    std::vector<std::unique_ptr<RigidPhysics::Environment>> environments;
    std::map<unsigned, std::unique_ptr<CollisionSet>> sets;
    std::set<Relations *> relations;

  public:
    ~Physics()
    {
        Shutdown();
    }
    bool Connect(CreateInterfaceFn factory) override
    {
        return factory != nullptr;
    }
    void Disconnect() override {}
    void *QueryInterface(const char *name) override
    {
        return name && !strcmp(name, VPHYSICS_INTERFACE_VERSION) ? this : nullptr;
    }
    InitReturnVal_t Init() override
    {
        if (module)
            return INIT_OK;
        return API().Start(&module) == R::Ok ? INIT_OK : INIT_FAILED;
    }
    void Shutdown() override
    {
        environments.clear();
        for (auto *hash : relations)
            delete hash;
        relations.clear();
        sets.clear();
        if (module)
        {
            API().Stop(module);
            module = 0;
        }
    }
    IPhysicsEnvironment *CreateEnvironment() override
    {
        auto value=std::make_unique<RigidPhysics::Environment>();
        auto* result=value.get();environments.push_back(std::move(value));return result;
    }
    void DestroyEnvironment(IPhysicsEnvironment *value) override
    {
        if (!value)return;
        auto found=std::find_if(environments.begin(),environments.end(),[&](const auto& item){return item.get()==value;});
        if(found==environments.end())throw std::invalid_argument("Foreign physics environment");
        environments.erase(found);
    }
    IPhysicsEnvironment *GetActiveEnvironmentByIndex(int index) override
    {
        return index>=0 && size_t(index)<environments.size()?environments[index].get():nullptr;
    }
    IPhysicsObjectPairHash *CreateObjectPairHash() override
    {
        auto hash = std::make_unique<Relations>();
        relations.insert(hash.get());
        return hash.release();
    }
    void DestroyObjectPairHash(IPhysicsObjectPairHash *value) override
    {
        if (!value)
            return;
        auto *hash = dynamic_cast<Relations *>(value);
        if (!hash || !relations.erase(hash))
            throw std::invalid_argument("Foreign physics relation index.");
        delete hash;
    }
    IPhysicsCollisionSet *FindOrCreateCollisionSet(unsigned id, int max) override
    {
        if (!id || max < 1 || max > 32)
            return nullptr;
        auto i = sets.find(id);
        if (i != sets.end())
        {
            if (i->second->count != uint32_t(max))
                throw std::invalid_argument("Collision set size changed.");
            return i->second.get();
        }
        auto value = std::make_unique<CollisionSet>(uint32_t(max));
        auto *result = value.get();
        sets.emplace(id, std::move(value));
        return result;
    }
    IPhysicsCollisionSet *FindCollisionSet(unsigned id) override
    {
        auto i = sets.find(id);
        return i == sets.end() ? nullptr : i->second.get();
    }
    void DestroyAllCollisionSets() override
    {
        sets.clear();
    }
};
#include "SourcePhysicsCollision.inl"

struct ShapeToken
{
    std::unique_ptr<CollisionGeometry> geometry;
    int index=-1;
    uint64_t handle = 0;
    uint64_t traceShape = 0;
    bool convex = false, cached = false;
    ~ShapeToken()
    {
        if (traceShape)
            BlueWorldServiceBinding::Acquire<BlueShapeTraceAPI>("BlueEngine_GetShapeTraceAPI", 1).Destroy(traceShape);
        if (handle)
            API().DestroyBox(handle);
    }
};
class Collision final : public IPhysicsCollision
{
    std::map<const void *, std::unique_ptr<ShapeToken>> shapes;
    std::map<std::array<float, 6>, CPhysCollide *> boxes;
    ShapeToken &Token(const void *pointer, bool convex) const
    {
        auto i = shapes.find(pointer);
        if (i == shapes.end() || i->second->convex != convex)
            throw std::invalid_argument("Foreign collision shape.");
        return *i->second;
    }
    BlueBoxGeometry Read(const void *pointer, bool convex) const
    {
        BlueBoxGeometry value{};
        value.size = sizeof(value);
        Need(API().ReadBox(Token(pointer, convex).handle, &value), "Read native box shape");
        return value;
    }
    void *Create(const Vector &mins, const Vector &maxs, bool convex, bool cached)
    {
        auto token = std::make_unique<ShapeToken>();
        Need(API().CreateBox(mins.Base(), maxs.Base(), &token->handle), "Create native box shape");
        token->convex = convex;
        token->cached = cached;
        void *result = token.get();
        shapes.emplace(result, std::move(token));
        return result;
    }

  public:
    uint64_t TraceHandle(const CPhysCollide *shape)
    {
        auto &token=Token(shape,false);
        if(!token.traceShape){const auto description=Describe(shape);
            Need(BlueWorldServiceBinding::Acquire<BlueShapeTraceAPI>("BlueEngine_GetShapeTraceAPI",1).Create(&description,&token.traceShape),"Cook collision query geometry");}
        return token.traceShape;
    }
    BlueRigidShape Describe(const CPhysCollide* shape) const
    {
        auto& token=Token(shape,false);
        if(token.geometry)return token.geometry->Describe();
        auto box=Read(shape,false);BlueRigidShape result{};result.size=sizeof(result);result.kind=BlueRigidBox;
        for(int i=0;i<3;++i){result.mins[i]=i==1?-box.maxs[i]:box.mins[i];result.maxs[i]=i==1?-box.mins[i]:box.maxs[i];}
        return result;
    }
    CPhysCollide* DecodeSolid(const char* data,size_t size,int index)
    {
        if(!data || size<48 || size>256u*1024u*1024u)throw std::invalid_argument("Invalid serialized PHY solid");
        std::vector<uint8_t> file(20+size);int32_t header[5]{16,0,1,0,int32_t(size)};
        std::memcpy(file.data(),header,20);std::memcpy(file.data()+20,data,size);
        auto geometry=std::make_unique<CollisionGeometry>();
        BlueSource::StaticProps::ReadPhysics(file,0,geometry->decoded);
        if(geometry->decoded.hulls.empty())throw std::runtime_error("PHY solid has no convex geometry");
        Vector minimum(FLT_MAX,FLT_MAX,FLT_MAX),maximum(-FLT_MAX,-FLT_MAX,-FLT_MAX);
        for(const auto& vertex:geometry->decoded.vertices)
        {
            auto v=RigidPhysics::Source(vertex.position);
            for(int i=0;i<3;++i){minimum[i]=(std::min)(minimum[i],v[i]);maximum[i]=(std::max)(maximum[i],v[i]);}
        }
        auto* shape=static_cast<CPhysCollide*>(Create(minimum,maximum,false,false));
        auto& token=Token(shape,false);token.geometry=std::move(geometry);token.index=index;return shape;
    }
    CPhysConvex *ConvexFromVerts(Vector **pVerts, int vertCount) override
    {
        Unsupported(__FUNCTION__);
    }
    CPhysConvex *ConvexFromPlanes(float *pPlanes, int planeCount, float mergeDistance) override
    {
        Unsupported(__FUNCTION__);
    }
    float ConvexVolume(CPhysConvex *pConvex) override
    {
        return Read(pConvex, true).volume;
    }
    float ConvexSurfaceArea(CPhysConvex *pConvex) override
    {
        return Read(pConvex, true).area;
    }
    void SetConvexGameData(CPhysConvex *pConvex, unsigned int gameData) override
    {
        auto box = Read(pConvex, true);
        Need(API().UpdateBox(Token(pConvex, true).handle, nullptr, nullptr, gameData),
             "Set convex user identity");
    }
    void ConvexFree(CPhysConvex *pConvex) override
    {
        if (pConvex)
        {
            Token(pConvex, true);
            shapes.erase(pConvex);
        }
    }
    CPhysConvex *BBoxToConvex(const Vector &mins, const Vector &maxs) override
    {
        return static_cast<CPhysConvex *>(Create(mins, maxs, true, false));
    }
    CPhysConvex *ConvexFromConvexPolyhedron(const CPolyhedron &ConvexPolyhedron) override
    {
        Unsupported(__FUNCTION__);
    }
    void ConvexesFromConvexPolygon(const Vector &vPolyNormal, const Vector *pPoints, int iPointCount,
                                   CPhysConvex **pOutput) override
    {
        Unsupported(__FUNCTION__);
    }
    CPhysPolysoup *PolysoupCreate(void) override
    {
        Unsupported(__FUNCTION__);
    }
    void PolysoupDestroy(CPhysPolysoup *pSoup) override
    {
        Unsupported(__FUNCTION__);
    }
    void PolysoupAddTriangle(CPhysPolysoup *pSoup, const Vector &a, const Vector &b, const Vector &c,
                             int materialIndex7bits) override
    {
        Unsupported(__FUNCTION__);
    }
    CPhysCollide *ConvertPolysoupToCollide(CPhysPolysoup *pSoup, bool useMOPP) override
    {
        Unsupported(__FUNCTION__);
    }
    CPhysCollide *ConvertConvexToCollide(CPhysConvex **pConvex, int convexCount) override
    {
        if (!pConvex || convexCount != 1)
            Unsupported(__FUNCTION__);
        auto value = Read(pConvex[0], true);
        auto *result = static_cast<CPhysCollide *>(Create(Vector(value.mins[0], value.mins[1], value.mins[2]),
                                                          Vector(value.maxs[0], value.maxs[1], value.maxs[2]),
                                                          false, false));
        Need(API().UpdateBox(Token(result, false).handle, value.massCenter, value.projectedAreas,
                             value.gameData),
             "Copy convex metadata");
        ConvexFree(pConvex[0]);
        return result;
    }
    CPhysCollide *ConvertConvexToCollideParams(CPhysConvex **pConvex, int convexCount,
                                               const convertconvexparams_t &convertParams) override
    {
        Unsupported(__FUNCTION__);
    }
    void DestroyCollide(CPhysCollide *pCollide) override
    {
        if (pCollide)
        {
            auto &token = Token(pCollide, false);
            if (!token.cached)
                shapes.erase(pCollide);
        }
    }
    int CollideSize(CPhysCollide *pCollide) override
    {
        Unsupported(__FUNCTION__);
    }
    int CollideWrite(char *pDest, CPhysCollide *pCollide, bool bSwap) override
    {
        Unsupported(__FUNCTION__);
    }
    CPhysCollide *UnserializeCollide(char *pBuffer, int size, int index) override
    {
        return DecodeSolid(pBuffer,size,index);
    }
    float CollideVolume(CPhysCollide *pCollide) override
    {
        return Read(pCollide, false).volume;
    }
    float CollideSurfaceArea(CPhysCollide *pCollide) override
    {
        return Read(pCollide, false).area;
    }
    Vector CollideGetExtent(const CPhysCollide *pCollide, const Vector &collideOrigin,
                            const QAngle &collideAngles, const Vector &direction) override
    {
        const auto shape=Describe(pCollide);float position[3],rotation[4],axis[3],point[3];
        RigidPhysics::Blue(collideOrigin,position);RigidPhysics::Rotation(collideAngles,rotation);
        RigidPhysics::Blue(direction,axis);
        const auto &support=BlueWorldServiceBinding::Acquire<BlueShapeSupportAPI>("BlueEngine_GetShapeSupportAPI",1);
        Need(support.Support(&shape,position,rotation,axis,point),"Query native collision support point");
        return RigidPhysics::Source(point);
    }
    void CollideGetAABB(Vector *pMins, Vector *pMaxs, const CPhysCollide *pCollide,
                        const Vector &collideOrigin, const QAngle &collideAngles) override
    {
        Vector minimum(FLT_MAX,FLT_MAX,FLT_MAX),maximum(-FLT_MAX,-FLT_MAX,-FLT_MAX);
        BlueRigidBodyState state{};RigidPhysics::Blue(collideOrigin,state.position);RigidPhysics::Rotation(collideAngles,state.rotation);
        auto point=[&](const Vector& local){Vector world;RigidPhysics::Rotate(local,state,world,false);world+=collideOrigin;for(int i=0;i<3;++i){minimum[i]=(std::min)(minimum[i],world[i]);maximum[i]=(std::max)(maximum[i],world[i]);}};
        auto& token=Token(pCollide,false);
        if(token.geometry)for(const auto& v:token.geometry->decoded.vertices)point(RigidPhysics::Source(v.position));
        else{auto box=Read(pCollide,false);for(int corner=0;corner<8;++corner)point(Vector(corner&1?box.maxs[0]:box.mins[0],corner&2?box.maxs[1]:box.mins[1],corner&4?box.maxs[2]:box.mins[2]));}
        if(pMins)*pMins=minimum;if(pMaxs)*pMaxs=maximum;
    }
    void CollideGetMassCenter(CPhysCollide *pCollide, Vector *pOutMassCenter) override
    {
        if (pOutMassCenter)
        {
            auto box = Read(pCollide, false);
            pOutMassCenter->Init(box.massCenter[0], box.massCenter[1], box.massCenter[2]);
        }
    }
    void CollideSetMassCenter(CPhysCollide *pCollide, const Vector &massCenter) override
    {
        auto box = Read(pCollide, false);
        Need(API().UpdateBox(Token(pCollide, false).handle, massCenter.Base(), nullptr, box.gameData),
             "Set native mass center");
    }
    Vector CollideGetOrthographicAreas(const CPhysCollide *pCollide) override
    {
        auto box = Read(pCollide, false);
        return Vector(box.projectedAreas[0], box.projectedAreas[1], box.projectedAreas[2]);
    }
    void CollideSetOrthographicAreas(CPhysCollide *pCollide, const Vector &areas) override
    {
        auto box = Read(pCollide, false);
        Need(API().UpdateBox(Token(pCollide, false).handle, nullptr, areas.Base(), box.gameData),
             "Set projected areas");
    }
    int CollideIndex(const CPhysCollide *pCollide) override
    {
        return Token(pCollide,false).index;
    }
    CPhysCollide *BBoxToCollide(const Vector &mins, const Vector &maxs) override
    {
        std::array<float, 6> key{mins.x, mins.y, mins.z, maxs.x, maxs.y, maxs.z};
        for (float f : key)
            if (!std::isfinite(f))
                throw std::invalid_argument("Invalid box.");
        auto i = boxes.find(key);
        if (i != boxes.end())
            return i->second;
        auto *value = static_cast<CPhysCollide *>(Create(mins, maxs, false, true));
        boxes.emplace(key, value);
        return value;
    }
    int GetConvexesUsedInCollideable(const CPhysCollide *pCollideable, CPhysConvex **pOutputArray,
                                     int iOutputArrayLimit) override
    {
        Unsupported(__FUNCTION__);
    }
    void TraceBox(const Vector &start, const Vector &end, const Vector &mins, const Vector &maxs,
                  const CPhysCollide *pCollide, const Vector &collideOrigin, const QAngle &collideAngles,
                  trace_t *ptr) override
    {
        Ray_t ray;
        ray.Init(start, end, mins, maxs);
        TraceBox(ray, pCollide, collideOrigin, collideAngles, ptr);
    }
    void TraceBox(const Ray_t &ray, const CPhysCollide *pCollide, const Vector &collideOrigin,
                  const QAngle &collideAngles, trace_t *ptr) override
    {
        TraceBox(ray, ~0u, nullptr, pCollide, collideOrigin, collideAngles, ptr);
    }
    void TraceBox(const Ray_t &ray, unsigned int contentsMask, IConvexInfo *pConvexInfo,
                  const CPhysCollide *pCollide, const Vector &collideOrigin, const QAngle &collideAngles,
                  trace_t *ptr) override
    {
        if (!ptr) throw std::invalid_argument("Missing physics trace output");
        BlueSource::EntityBoxTrace::Clear(ray, *ptr);
        if (pConvexInfo) Unsupported("per-convex collision contents callback");
        if (!(contentsMask & CONTENTS_SOLID)) return;
        auto &token = Token(pCollide, false);
        const auto &queryAPI = BlueWorldServiceBinding::Acquire<BlueShapeTraceAPI>("BlueEngine_GetShapeTraceAPI", 1);
        if (!token.traceShape)
        {
            const auto description = Describe(pCollide);
            Need(queryAPI.Create(&description, &token.traceShape), "Cook actual physics trace shape");
        }
        BlueShapeTraceQuery query{};
        query.size = sizeof(query);
        query.shape = token.traceShape;
        for (int axis = 0; axis < 3; ++axis)
        {
            const float sign = axis == 1 ? -1.f : 1.f;
            query.start[axis] = ray.m_Start[axis] * sign;
            query.delta[axis] = ray.m_Delta[axis] * sign;
            query.halfExtents[axis] = ray.m_Extents[axis];
            query.position[axis] = collideOrigin[axis] * sign;
        }
        RigidPhysics::Rotation(collideAngles, query.rotation);
        BlueShapeTraceHit hit{sizeof(hit)};
        Need(queryAPI.Cast(&query, &hit), "Trace actual Jolt collision geometry");
        if (!hit.hit) return;
        ptr->contents = CONTENTS_SOLID;
        ptr->surface.name = "**physcollide**";
        ptr->startsolid = hit.startInside != 0;
        ptr->allsolid = hit.allInside != 0;
        ptr->fractionleftsolid = hit.exitFraction;
        if (hit.allInside)
        {
            ptr->fraction = 0;
            ptr->endpos = ptr->startpos;
        }
        else if (!hit.startInside && hit.fraction < 1)
        {
            ptr->fraction = hit.fraction;
            for (int axis = 0; axis < 3; ++axis)
            {
                ptr->endpos[axis] = ptr->startpos[axis] + ray.m_Delta[axis] * hit.fraction;
                ptr->plane.normal[axis] = hit.normal[axis] * (axis == 1 ? -1.f : 1.f);
                if (ptr->plane.normal[axis] < 0) ptr->plane.signbits |= uint8_t(1u << axis);
                ptr->plane.dist += hit.normal[axis] * hit.point[axis];
            }
            ptr->plane.type = 3;
        }
    }
    void TraceCollide(const Vector &start, const Vector &end, const CPhysCollide *pSweepCollide,
                      const QAngle &sweepAngles, const CPhysCollide *pCollide, const Vector &collideOrigin,
                      const QAngle &collideAngles, trace_t *ptr) override
    {
        if(!ptr)throw std::invalid_argument("Missing shape sweep output");
        Ray_t ray;ray.Init(start,end);BlueSource::EntityBoxTrace::Clear(ray,*ptr);
        const auto &cook=BlueWorldServiceBinding::Acquire<BlueShapeTraceAPI>("BlueEngine_GetShapeTraceAPI",1);
        auto handle=[&](const CPhysCollide *shape){auto &token=Token(shape,false);
            if(!token.traceShape){const auto description=Describe(shape);Need(cook.Create(&description,&token.traceShape),"Cook swept collision shape");}
            return token.traceShape;};
        BlueShapePairSweep query{};query.size=sizeof(query);query.moving=handle(pSweepCollide);query.target=handle(pCollide);
        for(int i=0;i<3;++i){const float sign=i==1?-1.f:1.f;query.start[i]=start[i]*sign;
            query.delta[i]=(end[i]-start[i])*sign;query.targetPosition[i]=collideOrigin[i]*sign;}
        RigidPhysics::Rotation(sweepAngles,query.rotation);RigidPhysics::Rotation(collideAngles,query.targetRotation);
        BlueShapeTraceHit hit{sizeof(hit)};
        Need(BlueWorldServiceBinding::Acquire<BlueShapeSweepAPI>("BlueEngine_GetShapeSweepAPI",1).Cast(&query,&hit),"Sweep actual convex collision geometry");
        if(!hit.hit)return;
        ptr->contents=CONTENTS_SOLID;ptr->surface.name="**physcollide**";
        ptr->startsolid=hit.startInside!=0;ptr->allsolid=hit.allInside!=0;ptr->fractionleftsolid=hit.exitFraction;
        ptr->fraction=hit.allInside?0:hit.fraction;ptr->endpos=start+(end-start)*ptr->fraction;
        if(!hit.startInside)for(int i=0;i<3;++i){ptr->plane.normal[i]=hit.normal[i]*(i==1?-1.f:1.f);
            ptr->plane.dist+=hit.normal[i]*hit.point[i];if(ptr->plane.normal[i]<0)ptr->plane.signbits|=uint8_t(1u<<i);}
        ptr->plane.type=3;
    }
    bool IsBoxIntersectingCone(const Vector &boxAbsMins, const Vector &boxAbsMaxs,
                               const truncatedcone_t &cone) override
    {
        Unsupported(__FUNCTION__);
    }
    void VCollideLoad(vcollide_t *pOutput, int solidCount, const char *pBuffer, int size, bool swap) override
    {
        if(!pOutput || !pBuffer || solidCount<1 || solidCount>32767 || size<0 || swap)throw std::invalid_argument("Invalid/foreign-endian vcollide data");
        std::vector<CPhysCollide*> decoded;size_t cursor=0;
        try
        {
            for(int i=0;i<solidCount;++i)
            {
                if(cursor>size_t(size) || size_t(size)-cursor<4)throw std::runtime_error("Truncated PHY solid size");
                int32_t length;std::memcpy(&length,pBuffer+cursor,4);cursor+=4;
                if(length<48 || size_t(length)>size_t(size)-cursor)throw std::runtime_error("PHY solid exceeds collision block");
                decoded.push_back(DecodeSolid(pBuffer+cursor,size_t(length),i));cursor+=size_t(length);
            }
            const size_t bytes=size_t(size)-cursor;
            const void* end=std::memchr(pBuffer+cursor,0,bytes);
            const size_t length=end?static_cast<const char*>(end)-(pBuffer+cursor):bytes;
            if(length>65534)throw std::runtime_error("PHY description exceeds SDK capacity");
            auto solids=std::make_unique<CPhysCollide*[]>(decoded.size());std::copy(decoded.begin(),decoded.end(),solids.get());
            auto keys=std::make_unique<char[]>(length+1);std::memcpy(keys.get(),pBuffer+cursor,length);keys[length]=0;
            *pOutput={};pOutput->solidCount=solidCount;pOutput->descSize=uint16_t(length+1);pOutput->solids=solids.release();pOutput->pKeyValues=keys.release();
        }catch(...){for(auto* shape:decoded)DestroyCollide(shape);throw;}
    }
    void VCollideUnload(vcollide_t *pVCollide) override
    {
        if(!pVCollide)return;
        for(unsigned i=0;i<pVCollide->solidCount;++i)DestroyCollide(pVCollide->solids[i]);
        delete[]pVCollide->solids;delete[]pVCollide->pKeyValues;*pVCollide={};
    }
    IVPhysicsKeyParser *VPhysicsKeyParserCreate(const char *pKeyData) override
    {
        return new PhysicsKeyParser(pKeyData);
    }
    void VPhysicsKeyParserDestroy(IVPhysicsKeyParser *pParser) override
    {
        delete pParser;
    }
    int CreateDebugMesh(CPhysCollide const *pCollisionModel, Vector **outVerts) override
    {
        Unsupported(__FUNCTION__);
    }
    void DestroyDebugMesh(int vertCount, Vector *outVerts) override
    {
        Unsupported(__FUNCTION__);
    }
    ICollisionQuery *CreateQueryModel(CPhysCollide *pCollide) override
    {
        Unsupported(__FUNCTION__);
    }
    void DestroyQueryModel(ICollisionQuery *pQuery) override
    {
        Unsupported(__FUNCTION__);
    }
    IPhysicsCollision *ThreadContextCreate(void) override
    {
        return new Collision();
    }
    void ThreadContextDestroy(IPhysicsCollision *pThreadContex) override
    {
        if (pThreadContex == this)
            throw std::invalid_argument("Cannot destroy this context through itself.");
        auto *owned = dynamic_cast<Collision *>(pThreadContex);
        if (pThreadContex && !owned)
            throw std::invalid_argument("Foreign collision thread context.");
        delete owned;
    }
    CPhysCollide *CreateVirtualMesh(const virtualmeshparams_t &params) override
    {
        Unsupported(__FUNCTION__);
    }
    bool SupportsVirtualMesh() override
    {
        return false;
    }
    bool GetBBoxCacheSize(int *pCachedSize, int *pCachedCount) override
    {
        if (pCachedCount)
            *pCachedCount = int(boxes.size());
        if (pCachedSize)
            *pCachedSize = int(boxes.size() * (sizeof(ShapeToken) + sizeof(BlueBoxGeometry)));
        return true;
    }
    CPolyhedron *PolyhedronFromConvex(CPhysConvex *const pConvex, bool bUseTempPolyhedron) override
    {
        Unsupported(__FUNCTION__);
    }
    void OutputDebugInfo(const CPhysCollide *pCollide) override
    {
        auto box = Read(pCollide, false);
        char message[256];
        std::snprintf(message, sizeof(message), "Box collision: volume=%g, area=%g, userData=%u", box.volume,
                      box.area, box.gameData);
        BlueTier0Binding::Get().WriteText(BlueTier0LogLevel::Info, "VPhysics", message);
    }
    unsigned int ReadStat(int statID) override
    {
        Unsupported(__FUNCTION__);
    }
};
std::map<std::string,std::unique_ptr<vcollide_t>> modelCollisions;
std::unique_ptr<Physics> physics;
std::unique_ptr<Collision> collision;
std::unique_ptr<SurfaceProps> surfaces;
namespace RigidPhysics
{
BlueRigidShape Describe(const CPhysCollide* shape){return collision->Describe(shape);}
}
} // namespace

// 静态道具的真实三角网格也必须进入服务器的独立物理环境。
// Import real prop triangles into the server environment, not only the player world.
uint64_t BlueBridge_GetPhysicsTraceShape(const CPhysCollide *shape)
{
    if(!collision)throw std::runtime_error("No collision shape adapter");
    return collision->TraceHandle(shape);
}
void BlueBridge_CreateStaticPropPhysics(IPhysicsEnvironment* environment,void* gameData,
    const float* vertices,uint32_t vertexCount,const uint32_t* indices,uint32_t indexCount)
{
    auto* target=dynamic_cast<RigidPhysics::Environment*>(environment);
    // 客户端的静态道具调用合法地传入 nullptr gameData，刚体仍使用真实几何。
    // Client static-prop setup legitimately passes null gameData; geometry remains mandatory.
    if(!target || !vertices || !indices || !vertexCount || indexCount<3)
        throw std::invalid_argument("Invalid static-prop physics import");
    BlueRigidShape shape{};shape.size=sizeof(shape);shape.kind=BlueRigidMesh;
    shape.vertices=vertices;shape.vertexCount=vertexCount;shape.indices=indices;shape.indexCount=indexCount;
    objectparams_t parameters{};parameters.mass=1;parameters.enableCollisions=true;
    parameters.pGameData=gameData;parameters.pName="Static prop collision mesh";
    target->Create(nullptr,0,0,Vector(0,0,0),QAngle(0,0,0),&parameters,true,&shape);
}

const ContentSystem* BlueBridge_GetConfiguredServerContent();
// 模型缓存中的 SDK 外壳引用实际 .phy/BSP 物理块，生命周期由 Bridge 管理。
// SDK shells reference actual PHY/BSP collision data and are owned by Bridge.
vcollide_t* BlueBridge_GetModelVCollide(const char* rawName,const char* worldName)
{
    if(!collision || !rawName || !*rawName)return nullptr;
    const auto* content=BlueBridge_GetConfiguredServerContent();if(!content)throw std::runtime_error("No physics content mount");
    std::string name=Lower(rawName),world=worldName?Lower(worldName):name;
    const bool brush=name.front()=='*' || name.ends_with(".bsp");
    const auto key=brush?world+":"+name:name;
    auto found=modelCollisions.find(key);if(found!=modelCollisions.end())return found->second.get();
    std::vector<uint8_t> data;std::string origin,error;int count=0;size_t offset=0,length=0;
    if(brush)
    {
        if(!content->ReadFile(world,data,origin,error))throw std::runtime_error("Read BSP physics: "+error);
        BlueSource::StaticProps::Bytes file(data);
        const int32_t start=file.Read<int32_t>(8+29*16),bytes=file.Read<int32_t>(12+29*16);
        file.Range(start,bytes);size_t cursor=start,end=cursor+bytes;
        const int wanted=name.front()=='*'?std::stoi(name.substr(1)):0;
        while(cursor<end)
        {
            file.Range(cursor,16);const int32_t model=file.Read<int32_t>(cursor),payload=file.Read<int32_t>(cursor+4),keys=file.Read<int32_t>(cursor+8),solids=file.Read<int32_t>(cursor+12);cursor+=16;
            if(model<0)break;
            if(payload<0 || keys<0 || uint64_t(payload)+keys>end-cursor)throw std::runtime_error("Invalid BSP physics model block");
            if(model==wanted){offset=cursor;length=size_t(payload)+keys;count=solids;break;}cursor+=size_t(payload)+keys;
        }
    }
    else
    {
        if(!name.ends_with(".mdl"))return nullptr;
        auto path=name.substr(0,name.size()-4)+".phy";
        if(!content->ReadFile(path,data,origin,error))return nullptr; // 无 PHY 的视觉模型没有刚体。 / Visual-only models may have no PHY.
        BlueSource::StaticProps::Bytes file(data);file.Range(0,16);offset=file.Read<uint32_t>(0);count=file.Read<int32_t>(8);file.Range(offset,0);length=data.size()-offset;
    }
    if(count<=0)return nullptr;
    auto result=std::make_unique<vcollide_t>();collision->VCollideLoad(result.get(),count,reinterpret_cast<const char*>(data.data()+offset),int(length),false);
    auto* output=result.get();modelCollisions.emplace(key,std::move(result));return output;
}
bool BlueBridge_InitializePhysics()
{
    if (physics)
        return true;
    try
    {
        const auto &api = API();
        if (!api.Start || !api.Stop || !api.CommitSurfaces || !api.SurfaceCount || !api.FindSurface ||
            !api.ReadSurface || !api.SoundName || !api.WorldMaterials || !api.CreateRelations ||
            !api.DestroyRelations || !api.Pair || !api.RemoveObject || !api.Partners || !api.CreateRules ||
            !api.DestroyRules || !api.Rule || !api.CreateBox || !api.ReadBox || !api.UpdateBox ||
            !api.DestroyBox)
            throw std::runtime_error("Native physics catalogs are incomplete.");
        auto manager = std::make_unique<Physics>();
        auto shapes = std::make_unique<Collision>();
        auto props = std::make_unique<SurfaceProps>();
        if (manager->Init() != INIT_OK)
            return false;
        struct Registration
        {
            const char *name;
            void *value;
        };
        Registration registrations[] = {
            {VPHYSICS_INTERFACE_VERSION, static_cast<IPhysics *>(manager.get())},
            {VPHYSICS_COLLISION_INTERFACE_VERSION, static_cast<IPhysicsCollision *>(shapes.get())},
            {VPHYSICS_SURFACEPROPS_INTERFACE_VERSION, static_cast<IPhysicsSurfaceProps *>(props.get())}};
        size_t count = 0;
        for (const auto &entry : registrations)
        {
            if (BlueBridge_RegisterSourceTestInterface(entry.name, entry.value) != 1u)
            {
                while (count)
                {
                    --count;
                    BlueBridge_UnregisterSourceTestInterface(registrations[count].name,
                                                             registrations[count].value);
                }
                return false;
            }
            ++count;
        }
        physics = std::move(manager);
        collision = std::move(shapes);
        surfaces = std::move(props);
        BlueTier0Binding::Get().WriteText(
            BlueTier0LogLevel::Info, "VPhysics",
            "Physics module instance, contact-material parser, collision rules and native box geometry "
            "registered; Source rigid bodies use the native Jolt environment API.");
        return true;
    }
    catch (const std::exception &e)
    {
        BlueTier0Binding::Get().WriteText(BlueTier0LogLevel::Error, "VPhysics", e.what());
        return false;
    }
}
void BlueBridge_ShutdownPhysics()
{
    if (!physics)
        return;
    BlueBridge_UnregisterSourceTestInterface(VPHYSICS_INTERFACE_VERSION, physics.get());
    BlueBridge_UnregisterSourceTestInterface(VPHYSICS_COLLISION_INTERFACE_VERSION, collision.get());
    BlueBridge_UnregisterSourceTestInterface(VPHYSICS_SURFACEPROPS_INTERFACE_VERSION, surfaces.get());
    physics.reset();
    for(auto& entry:modelCollisions)collision->VCollideUnload(entry.second.get());
    modelCollisions.clear();
    collision.reset();
    surfaces.reset();
}
IPhysicsCollision *BlueBridge_GetPhysicsCollision()
{
    return collision.get();
}
