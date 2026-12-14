// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#include "BlueModelAssetAPI.h"
#include "BlueModelQueryAPI.h"
#include "BlueModelKindAPI.h"
#include "BlueWorldServicesInternal.h"
#include <algorithm>
#include <climits>
#include <cmath>
#include <cstring>
#include <limits>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

namespace
{
using R = BlueEntityResult;
struct Invalid
{
};
void Need(bool ok)
{
    if (!ok)
        throw Invalid{};
}
template <size_t N> void Name(const char (&name)[N])
{
    Need(std::memchr(name, 0, N) != nullptr);
}
std::string Key(const char *p)
{
    Need(p);
    size_t n = 0;
    while (n <= 1023 && p[n])
        ++n;
    Need(n && n <= 1023);
    std::string s(p, n);
    for (char &c : s)
    {
        Need(static_cast<unsigned char>(c) >= 32 && c != ':');
        if (c == '\\')
            c = '/';
        if (c >= 'A' && c <= 'Z')
            c = static_cast<char>(c - 'A' + 'a');
    }
    return s;
}
void Finite(const float *p, size_t count)
{
    for (size_t i = 0; i < count; ++i)
        Need(std::isfinite(p[i]));
}
void Bounds(const BlueEntityBounds &b)
{
    Need(b.size == sizeof(b));
    Finite(b.mins, 3);
    Finite(b.maxs, 3);
    for (int i = 0; i < 3; ++i)
        Need(b.mins[i] <= b.maxs[i]);
}
template <class T> std::vector<T> Copy(const T *p, uint32_t n, uint32_t limit)
{
    Need(n <= limit && (p || !n));
    return n ? std::vector<T>(p, p + n) : std::vector<T>{};
}
#include "BlueModelQueries.inl"

struct Asset
{
    BlueModelInfo info{};
    std::unique_ptr<ModelDetails> details;
    std::vector<BlueModelBone> bones;
    std::vector<BlueModelHitbox> hitboxes;
    std::vector<BlueModelVertex> vertices;
    std::vector<uint32_t> indices, skins;
    std::vector<BlueModelMesh> meshes;
    std::vector<BlueModelMaterial> materials;
    explicit Asset(const BlueModelDefinition &d)
    {
        Need(d.size == sizeof(d));
        const auto name = Key(d.name);
        Bounds(d.hullBounds);
        Bounds(d.renderBounds);
        bones = Copy(d.bones, d.boneCount, 4096);
        hitboxes = Copy(d.hitboxes, d.hitboxCount, 65536);
        vertices = Copy(d.vertices, d.vertexCount, 4u * 1024 * 1024);
        indices = Copy(d.indices, d.indexCount, 12u * 1024 * 1024);
        meshes = Copy(d.meshes, d.meshCount, 65536);
        materials = Copy(d.materials, d.materialCount, 65536);
        const uint64_t skinCount = uint64_t(d.skinFamilyCount) * d.skinSlotCount;
        Need(skinCount <= 4u * 1024 * 1024);
        skins = Copy(d.skins, static_cast<uint32_t>(skinCount), 4u * 1024 * 1024);
        Need(indices.size() % 3 == 0);
        for (size_t i = 0; i < bones.size(); ++i)
        {
            const auto &b = bones[i];
            Name(b.name);
            Need(b.parent >= -1 && (b.parent < 0 || uint32_t(b.parent) < bones.size()));
            Need(b.parent != static_cast<int32_t>(i));
            Finite(b.position, 3);
            Finite(b.rotation, 4);
            Finite(b.inverseBind, 12);
            double q = 0;
            for (float value : b.rotation)
                q += double(value) * value;
            Need(std::fabs(q - 1.0) < 0.01);
        }
        // 骨骼不要求父索引在前，但禁止环。
        // Parents may appear later in the array; cycles are forbidden.
        std::vector<uint8_t> color(bones.size(), 0);
        for (size_t start = 0; start < bones.size(); ++start)
        {
            int32_t i = static_cast<int32_t>(start);
            std::vector<size_t> path;
            while (i >= 0 && !color[i])
            {
                color[i] = 1;
                path.push_back(i);
                i = bones[i].parent;
            }
            Need(i < 0 || color[i] != 1);
            for (auto node : path)
                color[node] = 2;
        }
        for (const auto &h : hitboxes)
        {
            Name(h.name);
            Need(h.bone < bones.size());
            Bounds(h.bounds);
        }
        for (const auto &v : vertices)
        {
            Finite(v.position, 3);
            Finite(v.normal, 3);
            Finite(v.uv, 2);
            Finite(v.tangent, 4);
            Need(v.influenceCount <= 4);
            double sum = 0;
            for (uint32_t i = 0; i < v.influenceCount; ++i)
            {
                Need(v.bones[i] < bones.size() && std::isfinite(v.weights[i]) && v.weights[i] >= 0);
                sum += v.weights[i];
            }
            Need(!v.influenceCount || std::fabs(sum - 1.0) < 0.01);
        }
        for (auto i : indices)
            Need(i < vertices.size());
        uint64_t nextIndex = 0;
        for (const auto &m : meshes)
        {
            Need(m.firstIndex == nextIndex && m.indexCount % 3 == 0);
            nextIndex += m.indexCount;
            Need(nextIndex <= indices.size());
            Need(m.materialSlot < d.skinSlotCount && m.bodyBase > 0);
        }
        Need(nextIndex == indices.size());
        for (const auto &m : materials)
            Name(m.name);
        for (auto m : skins)
            Need(m < materials.size());
        Need(!meshes.size() || (d.skinFamilyCount && d.skinSlotCount));
        info.size = sizeof(info);
        std::memcpy(info.name, name.c_str(), name.size() + 1);
        info.hullBounds = d.hullBounds;
        info.renderBounds = d.renderBounds;
        info.boneCount = d.boneCount;
        info.hitboxCount = d.hitboxCount;
        info.vertexCount = d.vertexCount;
        info.indexCount = d.indexCount;
        info.meshCount = d.meshCount;
        info.materialCount = d.materialCount;
        info.skinFamilyCount = d.skinFamilyCount;
        info.skinSlotCount = d.skinSlotCount;
    }
};
struct Catalog
{
    std::vector<std::shared_ptr<Asset>> assets;
    std::unordered_map<std::string, uint32_t> names;
};
struct Resource
{
    std::weak_ptr<Asset> asset;
    std::shared_ptr<Asset> pin;
    uint32_t references = 0, locks = 0;
    bool frame = false, dynamic = false;
};
struct Registry
{
    std::mutex mutex;
    uint64_t next = 1;
    std::unordered_map<uint64_t, std::unique_ptr<Catalog>> catalogs;
    std::map<uint32_t, Resource> resources;
    std::vector<Resource*> frameResources;
    uint32_t nextResource = 1, frameDepth = 0, unlockCounter = 0;
    std::thread::id frameOwner;
};
Registry &Store()
{
    static Registry r;
    return r;
}
Catalog *Find(uint64_t h)
{
    auto i = Store().catalogs.find(h);
    return i == Store().catalogs.end() ? nullptr : i->second.get();
}
template <class F> R Call(F &&f)
{
    try
    {
        std::lock_guard<std::mutex> lock(Store().mutex);
        return f();
    }
    catch (const Invalid &)
    {
        return R::InvalidArgument;
    }
    catch (const std::bad_alloc &)
    {
        return R::AllocationFailed;
    }
    catch (...)
    {
        return R::InternalError;
    }
}
R __cdecl Create(uint64_t *output)
{
    if (!output)
        return R::InvalidArgument;
    *output = 0;
    return Call([&] {
        Need(Store().next != (std::numeric_limits<uint64_t>::max)());
        const auto id = Store().next;
        Store().catalogs.emplace(id, std::make_unique<Catalog>());
        ++Store().next;
        *output = id;
        return R::Ok;
    });
}
R __cdecl Destroy(uint64_t h)
{
    return Call([&] { return Store().catalogs.erase(h) ? R::Ok : R::InvalidHandle; });
}
R __cdecl Add(uint64_t h, const BlueModelDefinition *input, uint32_t *output)
{
    if (!input || !output)
        return R::InvalidArgument;
    *output = 0;
    return Call([&] {
        auto *c = Find(h);
        if (!c)
            return R::InvalidHandle;
        Need(input->size == sizeof(*input));
        const auto key = Key(input->name);
        auto existing = c->names.find(key);
        if (existing != c->names.end())
        {
            *output = existing->second;
            return R::Ok;
        }
        Need(c->assets.size() < 65535);
        auto pending = std::make_unique<Asset>(*input);
        const auto index = static_cast<uint32_t>(c->assets.size() + 1);
        pending->info.index = index;
        c->assets.reserve(c->assets.size() + 1);
        c->names.emplace(key, index);
        c->assets.push_back(std::move(pending));
        *output = index;
        return R::Ok;
    });
}
R __cdecl FindName(uint64_t h, const char *name, uint32_t *output)
{
    if (!output)
        return R::InvalidArgument;
    *output = 0;
    return Call([&] {
        auto *c = Find(h);
        if (!c)
            return R::InvalidHandle;
        const auto key = Key(name);
        auto i = c->names.find(key);
        if (i == c->names.end())
            return R::NotReady;
        *output = i->second;
        return R::Ok;
    });
}
R __cdecl Info(uint64_t h, uint32_t index, BlueModelInfo *output)
{
    if (!output || output->size != sizeof(*output))
        return R::InvalidArgument;
    return Call([&] {
        auto *c = Find(h);
        if (!c)
            return R::InvalidHandle;
        if (!index || index > c->assets.size())
            return R::InvalidArgument;
        *output = c->assets[index - 1]->info;
        return R::Ok;
    });
}
template <class T, class Member>
R Read(uint64_t h, uint32_t index, T *out, uint32_t cap, uint32_t *count, Member member)
{
    if (!count || (cap && !out))
        return R::InvalidArgument;
    *count = 0;
    return Call([&] {
        auto *c = Find(h);
        if (!c)
            return R::InvalidHandle;
        if (!index || index > c->assets.size())
            return R::InvalidArgument;
        const auto &values = c->assets[index - 1].get()->*member;
        *count = static_cast<uint32_t>(values.size());
        if (!out && !cap)
            return R::Ok;
        if (cap < values.size())
            return R::BufferTooSmall;
        if (!values.empty())
            std::copy(values.begin(), values.end(), out);
        return R::Ok;
    });
}
#define BLUE_MODEL_READ(Function, Type, Member)                                                              \
    R __cdecl Function(uint64_t h, uint32_t i, Type *out, uint32_t cap, uint32_t *count)                     \
    {                                                                                                        \
        return Read(h, i, out, cap, count, &Asset::Member);                                                  \
    }
BLUE_MODEL_READ(Bones, BlueModelBone, bones)
BLUE_MODEL_READ(Hitboxes, BlueModelHitbox, hitboxes)
BLUE_MODEL_READ(Vertices, BlueModelVertex, vertices)
BLUE_MODEL_READ(Indices, uint32_t, indices)
BLUE_MODEL_READ(Meshes, BlueModelMesh, meshes)
BLUE_MODEL_READ(Materials, BlueModelMaterial, materials)
BLUE_MODEL_READ(Skins, uint32_t, skins)
#undef BLUE_MODEL_READ
#include "BlueModelQueryFunctions.inl"

R __cdecl ResourceKind(uint32_t handle,uint32_t* output){
 if(!output)return R::InvalidArgument;
 return Call([&]{std::shared_ptr<Asset> retained;auto* resource=ResourceFor(handle,retained);
  if(!resource)return R::InvalidHandle;*output=retained->details->kind;return R::Ok;});
}
const BlueModelAssetAPI api{sizeof(BlueModelAssetAPI),
                            1,
                            &Create,
                            &Destroy,
                            &Add,
                            &FindName,
                            &Info,
                            &Bones,
                            &Hitboxes,
                            &Vertices,
                            &Indices,
                            &Meshes,
                            &Materials,
                            &Skins};
} // namespace
BLUE_WORLD_SERVICE_EXPORT const BlueModelAssetAPI *__cdecl BlueEngine_GetModelAssetAPI(uint32_t v, uint32_t s)
{
    return v == api.version && s == api.size ? &api : nullptr;
}
void BlueResetModelCatalogs()
{
    std::lock_guard<std::mutex> lock(Store().mutex);
    Store().catalogs.clear();
    Store().frameResources.clear();
    Store().resources.clear();
    Store().frameDepth = 0;
}

// 扩展查询表不改变旧 BlueModelAssetAPI v1 的大小和顺序。
// Preserve the existing asset API v1 layout while exporting richer queries.
BLUE_WORLD_SERVICE_EXPORT const BlueModelQueryAPI *__cdecl BlueEngine_GetModelQueryAPI(uint32_t version,
                                                                                       uint32_t size)
{
    return version == queryAPI.version && size == queryAPI.size ? &queryAPI : nullptr;
}

BLUE_WORLD_SERVICE_EXPORT const BlueModelKindAPI* __cdecl BlueEngine_GetModelKindAPI(uint32_t version,uint32_t size){
 static const BlueModelKindAPI kind{sizeof(BlueModelKindAPI),1,ResourceKind};
 return version==1 && size==sizeof(kind)?&kind:nullptr;
}
