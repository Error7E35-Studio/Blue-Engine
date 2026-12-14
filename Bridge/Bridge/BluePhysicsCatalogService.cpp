// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

#include "BluePhysicsCatalogAPI.h"
#include "BlueWorldServicesInternal.h"
#include "VPhysicsJolt/VPhysicsJoltAPI.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

namespace
{
using R = BlueEntityResult;
struct SurfaceStore
{
    std::vector<BlueContactMaterial> values;
    std::map<std::string, int32_t> names;
    std::set<std::string> files;
    std::vector<std::string> sounds{std::string{}};
    std::map<std::string, uint16_t> soundNames{{"", 0}};
    std::vector<int32_t> world;
};
struct Rules
{
    uint32_t count;
    std::array<uint32_t, 32> rows{};
};
struct Storage
{
    std::mutex mutex;
    uint64_t next = 1;
    SurfaceStore surfaces;
    BlueContactMaterial defaultSurface{};
    std::map<uint64_t, VPhysicsJoltWorldHandle> modules;
    std::map<uint64_t, std::set<std::pair<uint64_t, uint64_t>>> relations;
    std::map<uint64_t, Rules> rules;
    std::map<uint64_t, BlueBoxGeometry> boxes;
    Storage()
    {
        BlueContactMaterial value{};
        value.size = sizeof(value);
        strcpy_s(value.name, "default");
        value.physics[0] = 0.8f;
        value.physics[1] = 0.25f;
        value.physics[2] = 2000;
        value.audio[0] = 0.5f;
        value.audio[1] = value.audio[2] = 1;
        value.audio[3] = 0.1f;
        value.audio[4] = 0.5f;
        value.audio[5] = 100;
        value.speedFactor = value.jumpFactor = 1;
        value.gameMaterial = 'C';
        defaultSurface = value;
        surfaces.values.push_back(value);
        surfaces.names.emplace("default", 0);
    }
    ~Storage()
    {
        for (auto &[id, world] : modules)
            VPhysicsJolt_Destroy(world);
    }
};
Storage &Store()
{
    static Storage store;
    return store;
}
std::string Text(const char *p, size_t limit, bool empty = false)
{
    if (!p)
        throw std::invalid_argument("Null text.");
    size_t n = 0;
    while (n <= limit && p[n])
        ++n;
    if (n > limit || (!empty && !n))
        throw std::invalid_argument("Invalid text.");
    return std::string(p, n);
}
std::string Key(const char *p, size_t limit)
{
    auto value = Text(p, limit);
    for (char &c : value)
    {
        if (c == '\\')
            c = '/';
        if (c >= 'A' && c <= 'Z')
            c += char('a' - 'A');
    }
    return value;
}
template <class F> R Call(F f) noexcept
{
    try
    {
        std::lock_guard<std::mutex> lock(Store().mutex);
        return f();
    }
    catch (const std::invalid_argument &)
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
uint64_t Next()
{
    if (!Store().next)
        throw std::runtime_error("Handle overflow.");
    return Store().next++;
}
R __cdecl Start(uint64_t *output)
{
    if (!output)
        return R::InvalidArgument;
    *output = 0;
    return Call([&] {
        if (VPhysicsJolt_GetAbiVersion() != VPHYSICS_JOLT_ABI_VERSION)
            return R::NotReady;
        auto *world = VPhysicsJolt_Create();
        if (!world)
            return R::AllocationFailed;
        const auto id = Next();
        try
        {
            Store().modules.emplace(id, world);
        }
        catch (...)
        {
            VPhysicsJolt_Destroy(world);
            throw;
        }
        *output = id;
        return R::Ok;
    });
}
R __cdecl Stop(uint64_t id)
{
    return Call([&] {
        auto i = Store().modules.find(id);
        if (i == Store().modules.end())
            return R::InvalidHandle;
        VPhysicsJolt_Destroy(i->second);
        Store().modules.erase(i);
        if (Store().modules.empty())
        {
            auto base = Store().defaultSurface;
            SurfaceStore empty;
            empty.values.push_back(base);
            for (auto &sound : empty.values[0].sounds)
                sound = 0;
            empty.names.emplace("default", 0);
            Store().surfaces = std::move(empty);
        }
        return R::Ok;
    });
}
R __cdecl CommitSurfaces(const char *file, const BlueContactMaterialInput *input, uint32_t count)
{
    if (!input || !count || count > 32767)
        return R::InvalidArgument;
    return Call([&] {
        auto key = Key(file, 4095);
        if (Store().surfaces.files.count(key))
            return R::Ok;
        // 整批验证后一次提交，循环继承或坏数据不会留下半份材质数据库。
        // Validate the whole batch and commit atomically; bad data cannot leave a partial database.
        auto next = Store().surfaces;
        for (uint32_t i = 0; i < count; ++i)
        {
            auto value = input[i].value;
            if (value.size != sizeof(value) || value.climbable > 1 || value.gameMaterial > 65535)
                return R::InvalidArgument;
            auto name = Key(value.name, sizeof(value.name) - 1);
            for (float f : value.physics)
                if (!std::isfinite(f) || f < 0)
                    return R::InvalidArgument;
            for (float f : value.audio)
                if (!std::isfinite(f) || f < 0)
                    return R::InvalidArgument;
            if (!std::isfinite(value.speedFactor) || !std::isfinite(value.jumpFactor) ||
                value.speedFactor < 0 || value.jumpFactor < 0)
                return R::InvalidArgument;
            strcpy_s(value.name, name.c_str());
            for (int n = 0; n < 10; ++n)
            {
                auto sound = Text(input[i].sounds[n], 1023, true);
                auto found = next.soundNames.find(sound);
                if (found == next.soundNames.end())
                {
                    if (next.sounds.size() >= 65536)
                        return R::AllocationFailed;
                    uint16_t id = uint16_t(next.sounds.size());
                    next.sounds.push_back(sound);
                    next.soundNames.emplace(sound, id);
                    value.sounds[n] = id;
                }
                else
                    value.sounds[n] = found->second;
            }
            auto found = next.names.find(name);
            if (found == next.names.end())
            {
                if (next.values.size() >= 32767)
                    return R::AllocationFailed;
                int32_t index = int32_t(next.values.size());
                next.values.push_back(value);
                next.names.emplace(name, index);
            }
            else
                next.values[found->second] = value;
        }
        next.files.insert(std::move(key));
        Store().surfaces = std::move(next);
        return R::Ok;
    });
}
R __cdecl SurfaceCount(uint32_t *output)
{
    if (!output)
        return R::InvalidArgument;
    return Call([&] {
        *output = uint32_t(Store().surfaces.values.size());
        return R::Ok;
    });
}
R __cdecl FindSurface(const char *name, int32_t *output)
{
    if (!output)
        return R::InvalidArgument;
    *output = -1;
    return Call([&] {
        auto i = Store().surfaces.names.find(Key(name, 127));
        if (i == Store().surfaces.names.end())
            return R::NotReady;
        *output = i->second;
        return R::Ok;
    });
}
R __cdecl ReadSurface(int32_t index, BlueContactMaterial *output)
{
    if (!output || output->size != sizeof(*output))
        return R::InvalidArgument;
    return Call([&] {
        if (index < 0 || size_t(index) >= Store().surfaces.values.size())
            return R::InvalidArgument;
        *output = Store().surfaces.values[index];
        return R::Ok;
    });
}
R __cdecl SoundName(uint32_t id, char *output, uint32_t capacity, uint32_t *required)
{
    if (!required || (!output && capacity))
        return R::InvalidArgument;
    *required = 0;
    return Call([&] {
        if (id >= Store().surfaces.sounds.size())
            return R::InvalidArgument;
        const auto &text = Store().surfaces.sounds[id];
        *required = uint32_t(text.size() + 1);
        if (capacity < *required)
            return R::BufferTooSmall;
        std::memcpy(output, text.c_str(), *required);
        return R::Ok;
    });
}
R __cdecl WorldMaterials(const int32_t *input, uint32_t count)
{
    if ((count && !input) || count > 65536)
        return R::InvalidArgument;
    return Call([&] {
        std::vector<int32_t> map;
        if (count)
            map.assign(input, input + count);
        for (auto index : map)
            if (index < 0 || size_t(index) >= Store().surfaces.values.size())
                return R::InvalidArgument;
        Store().surfaces.world = std::move(map);
        return R::Ok;
    });
}
R __cdecl CreateRelations(uint64_t *output)
{
    if (!output)
        return R::InvalidArgument;
    *output = 0;
    return Call([&] {
        const auto id = Next();
        Store().relations.emplace(id, std::set<std::pair<uint64_t, uint64_t>>{});
        *output = id;
        return R::Ok;
    });
}
R __cdecl DestroyRelations(uint64_t id)
{
    return Call([&] { return Store().relations.erase(id) ? R::Ok : R::InvalidHandle; });
}
R __cdecl Pair(uint64_t id, uint64_t a, uint64_t b, int32_t operation, uint32_t *present)
{
    if (!a || !b || !present || operation < -1 || operation > 1)
        return R::InvalidArgument;
    return Call([&] {
        auto i = Store().relations.find(id);
        if (i == Store().relations.end())
            return R::InvalidHandle;
        if (a > b)
            std::swap(a, b);
        auto pair = std::make_pair(a, b);
        if (operation == 1)
            i->second.insert(pair);
        else if (operation == -1)
            i->second.erase(pair);
        *present = uint32_t(i->second.count(pair));
        return R::Ok;
    });
}
R __cdecl RemoveObject(uint64_t id, uint64_t object)
{
    if (!object)
        return R::InvalidArgument;
    return Call([&] {
        auto i = Store().relations.find(id);
        if (i == Store().relations.end())
            return R::InvalidHandle;
        for (auto p = i->second.begin(); p != i->second.end();)
            if (p->first == object || p->second == object)
                p = i->second.erase(p);
            else
                ++p;
        return R::Ok;
    });
}
R __cdecl Partners(uint64_t id, uint64_t object, uint64_t *output, uint32_t capacity, uint32_t *count)
{
    if (!object || !count || (!output && capacity))
        return R::InvalidArgument;
    *count = 0;
    return Call([&] {
        auto i = Store().relations.find(id);
        if (i == Store().relations.end())
            return R::InvalidHandle;
        for (auto [a, b] : i->second)
            if (a == object || b == object)
            {
                if (*count < capacity)
                    output[*count] = a == object ? b : a;
                ++*count;
            }
        return *count > capacity ? R::BufferTooSmall : R::Ok;
    });
}
R __cdecl CreateRules(uint32_t count, uint64_t *output)
{
    if (!output || !count || count > 32)
        return R::InvalidArgument;
    *output = 0;
    return Call([&] {
        const auto id = Next();
        Store().rules.emplace(id, Rules{count});
        *output = id;
        return R::Ok;
    });
}
R __cdecl DestroyRules(uint64_t id)
{
    return Call([&] { return Store().rules.erase(id) ? R::Ok : R::InvalidHandle; });
}
R __cdecl Rule(uint64_t id, uint32_t a, uint32_t b, int32_t operation, uint32_t *present)
{
    if (!present || operation < -1 || operation > 1)
        return R::InvalidArgument;
    return Call([&] {
        auto i = Store().rules.find(id);
        if (i == Store().rules.end())
            return R::InvalidHandle;
        auto &rules = i->second;
        if (a >= rules.count || b >= rules.count)
            return R::InvalidArgument;
        if (operation == 1)
        {
            rules.rows[a] |= 1u << b;
            rules.rows[b] |= 1u << a;
        }
        else if (operation == -1)
        {
            rules.rows[a] &= ~(1u << b);
            rules.rows[b] &= ~(1u << a);
        }
        *present = !!(rules.rows[a] & (1u << b));
        return R::Ok;
    });
}
R __cdecl CreateBox(const float *mins, const float *maxs, uint64_t *output)
{
    if (!mins || !maxs || !output)
        return R::InvalidArgument;
    *output = 0;
    return Call([&] {
        BlueBoxGeometry box{};
        box.size = sizeof(box);
        float d[3];
        for (int n = 0; n < 3; ++n)
        {
            if (!std::isfinite(mins[n]) || !std::isfinite(maxs[n]) || mins[n] > maxs[n])
                return R::InvalidArgument;
            box.mins[n] = mins[n];
            box.maxs[n] = maxs[n];
            box.massCenter[n] = mins[n] * 0.5f + maxs[n] * 0.5f;
            box.projectedAreas[n] = 1;
            d[n] = maxs[n] - mins[n];
        }
        box.volume = d[0] * d[1] * d[2];
        box.area = 2 * (d[0] * d[1] + d[1] * d[2] + d[2] * d[0]);
        if (!std::isfinite(box.volume) || !std::isfinite(box.area))
            return R::InvalidArgument;
        const auto id = Next();
        Store().boxes.emplace(id, box);
        *output = id;
        return R::Ok;
    });
}
R __cdecl ReadBox(uint64_t id, BlueBoxGeometry *output)
{
    if (!output || output->size != sizeof(*output))
        return R::InvalidArgument;
    return Call([&] {
        auto i = Store().boxes.find(id);
        if (i == Store().boxes.end())
            return R::InvalidHandle;
        *output = i->second;
        return R::Ok;
    });
}
R __cdecl UpdateBox(uint64_t id, const float *center, const float *areas, uint32_t data)
{
    for (int n = 0; n < 3; ++n)
        if ((center && !std::isfinite(center[n])) ||
            (areas && (!std::isfinite(areas[n]) || areas[n] < 0 || areas[n] > 1)))
            return R::InvalidArgument;
    return Call([&] {
        auto i = Store().boxes.find(id);
        if (i == Store().boxes.end())
            return R::InvalidHandle;
        if (center)
            std::copy_n(center, 3, i->second.massCenter);
        if (areas)
            std::copy_n(areas, 3, i->second.projectedAreas);
        i->second.gameData = data;
        return R::Ok;
    });
}
R __cdecl DestroyBox(uint64_t id)
{
    return Call([&] { return Store().boxes.erase(id) ? R::Ok : R::InvalidHandle; });
}
const BluePhysicsCatalogAPI api{sizeof(BluePhysicsCatalogAPI),
                                1,
                                Start,
                                Stop,
                                CommitSurfaces,
                                SurfaceCount,
                                FindSurface,
                                ReadSurface,
                                SoundName,
                                WorldMaterials,
                                CreateRelations,
                                DestroyRelations,
                                Pair,
                                RemoveObject,
                                Partners,
                                CreateRules,
                                DestroyRules,
                                Rule,
                                CreateBox,
                                ReadBox,
                                UpdateBox,
                                DestroyBox};
} // namespace
BLUE_WORLD_SERVICE_EXPORT const BluePhysicsCatalogAPI *__cdecl BlueEngine_GetPhysicsCatalogAPI(
    uint32_t version, uint32_t size)
{
    return version == 1 && size == sizeof(api) ? &api : nullptr;
}
