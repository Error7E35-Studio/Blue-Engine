// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#include "BlueSoundCueAPI.h"
#include "BlueWorldServicesInternal.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <memory>
#include <mutex>
#include <random>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <vector>
namespace
{
using R = BlueEntityResult;
struct Invalid
{
};
void Need(bool value)
{
    if (!value)
        throw Invalid{};
}
std::string Text(const char *s, size_t maximum)
{
    Need(s != nullptr);
    size_t n = 0;
    while (n <= maximum && s[n])
        ++n;
    Need(n && n <= maximum);
    return {s, n};
}
std::string Key(std::string s)
{
    for (auto &c : s)
    {
        if (c == '\\')
            c = '/';
        else if (c >= 'A' && c <= 'Z')
            c = char(c - 'A' + 'a');
    }
    return s;
}
template <size_t N> void Copy(char (&dest)[N], const std::string &s)
{
    Need(s.size() < N);
    memcpy(dest, s.c_str(), s.size() + 1);
}
// 分层保留基础脚本，地图覆盖只改变当前可见层。
// Preserve base layers; map overrides change only the active layer.
struct Layer
{
    uint32_t script = 0, flags = 0;
    uint64_t serial = 0;
    float volumeMin = 1, volumeMax = 1;
    int pitchMin = 100, pitchMax = 100, levelMin = 75, levelMax = 75, channel = 0, delay = 0;
    std::vector<BlueSoundCueVariant> variants;
};
struct Event
{
    std::string name;
    std::vector<Layer> layers;
    std::array<std::vector<uint32_t>, 3> bags;
};
struct Script
{
    std::string name;
    bool dirty = false, overlay = false, active = true, preload = false;
};
struct Context
{
    std::vector<Event> events;
    std::vector<Script> scripts;
    std::unordered_map<std::string, uint32_t> names, files;
    std::mt19937_64 random;
    uint64_t serial = 1;
};
std::mutex mutex;
uint64_t next = 1;
std::unordered_map<uint64_t, std::unique_ptr<Context>> contexts;
Context *Get(uint64_t id)
{
    auto it = contexts.find(id);
    return it == contexts.end() ? nullptr : it->second.get();
}
template <class F> R Call(F &&fn)
{
    try
    {
        std::lock_guard lock(mutex);
        return fn();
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
Layer *Current(Context &c, uint32_t index)
{
    if (index >= c.events.size() || c.events[index].layers.empty())
        return nullptr;
    auto &layers = c.events[index].layers;
    return &*std::max_element(layers.begin(), layers.end(), [&](const Layer &a, const Layer &b) {
        if (c.scripts[a.script].overlay != c.scripts[b.script].overlay)
            return !c.scripts[a.script].overlay;
        return a.serial < b.serial;
    });
}
uint32_t File(Context &c, const std::string &name, bool overlay, bool preload)
{
    auto key = Key(name);
    auto it = c.files.find(key);
    if (it != c.files.end())
    {
        auto &s = c.scripts[it->second];
        Need(s.overlay == overlay);
        s.active = true;
        s.preload = preload;
        return it->second;
    }
    Need(c.scripts.size() < 4096);
    uint32_t id = uint32_t(c.scripts.size());
    c.scripts.push_back({name, false, overlay, true, preload});
    c.files.emplace(key, id);
    return id;
}
Layer Definition(const BlueSoundCueDefinition &d, const BlueSoundCueVariant *variants, uint32_t count)
{
    Need(d.size == sizeof(d) && d.variantCount > 0 && d.variantCount <= 65535 && d.firstVariant <= count &&
         d.variantCount <= count - d.firstVariant);
    Need(std::isfinite(d.volumeMin) && std::isfinite(d.volumeMax) && d.volumeMin >= 0 && d.volumeMax <= 1 &&
         d.volumeMin <= d.volumeMax);
    Need(d.pitchMin >= 0 && d.pitchMax <= 255 && d.pitchMin <= d.pitchMax && d.levelMin >= 0 &&
         d.levelMax <= 511 && d.levelMin <= d.levelMax);
    Need(d.channel >= BLUE_CUE_REPLACE_CHANNEL && d.channel <= 65535 && d.delayMilliseconds >= 0 && d.delayMilliseconds <= 65535 &&
         (d.flags & ~15u) == 0);
    Layer l;
    l.flags = d.flags;
    l.volumeMin = d.volumeMin;
    l.volumeMax = d.volumeMax;
    l.pitchMin = d.pitchMin;
    l.pitchMax = d.pitchMax;
    l.levelMin = d.levelMin;
    l.levelMax = d.levelMax;
    l.channel = d.channel;
    l.delay = d.delayMilliseconds;
    for (uint32_t i = 0; i < d.variantCount; ++i)
    {
        const auto &v = variants[d.firstVariant + i];
        Need(memchr(v.wave, 0, sizeof(v.wave)) && v.wave[0] && v.gender <= 2 && v.present <= 1);
        l.variants.push_back(v);
    }
    return l;
}
void ClearBags(Event &e)
{
    for (auto &b : e.bags)
        b.clear();
}
R __cdecl Create(uint64_t seed, uint64_t *out)
{
    if (!out)
        return R::InvalidArgument;
    *out = 0;
    return Call([&] {
        Need(next != UINT64_MAX);
        auto c = std::make_unique<Context>();
        if (!seed)
        {
            std::random_device rd;
            seed = (uint64_t(rd()) << 32) ^ rd();
        }
        c->random.seed(seed);
        auto id = next++;
        contexts.emplace(id, std::move(c));
        *out = id;
        return R::Ok;
    });
}
R __cdecl Destroy(uint64_t id)
{
    return Call([&] { return contexts.erase(id) ? R::Ok : R::InvalidHandle; });
}
R __cdecl Import(uint64_t id, const char *source, uint32_t overlay, uint32_t preload,
                 const BlueSoundCueDefinition *definitions, uint32_t count,
                 const BlueSoundCueVariant *variants, uint32_t total)
{
    return Call([&] {
        auto *original = Get(id);
        if (!original)
            return R::InvalidHandle;
        Need(overlay <= 1 && preload <= 1 && count <= 32767 && (!count || definitions) &&
             (!total || variants));
        // 整个文件解析成功后才提交，失败不破坏已有目录。
        // Commit a whole file only after all definitions validate.
        auto c = std::make_unique<Context>(*original);
        auto script = File(*c, Text(source, 1023), overlay != 0, preload != 0);
        for (auto &e : c->events)
        {
            std::erase_if(e.layers, [&](const Layer &l) { return l.script == script; });
            ClearBags(e);
        }
        std::unordered_map<std::string, bool> seen;
        for (uint32_t i = 0; i < count; ++i)
        {
            auto name = Text(definitions[i].name, 255);
            auto key = Key(name);
            Need(seen.emplace(key, true).second);
            auto layer = Definition(definitions[i], variants, total);
            layer.script = script;
            layer.serial = c->serial++;
            if (preload)
                layer.flags |= BLUE_CUE_PRELOAD;
            auto found = c->names.find(key);
            uint32_t index = 0;
            if (found == c->names.end())
            {
                Need(c->events.size() < 32767);
                index = uint32_t(c->events.size());
                c->events.push_back({name});
                c->names.emplace(key, index);
            }
            else
                index = found->second;
            c->events[index].layers.push_back(std::move(layer));
        }
        c->scripts[script].dirty = false;
        contexts.at(id).swap(c);
        return R::Ok;
    });
}
R __cdecl Find(uint64_t id, const char *name, uint32_t *out)
{
    if (!out)
        return R::InvalidArgument;
    return Call([&] {
        auto *c = Get(id);
        if (!c)
            return R::InvalidHandle;
        auto it = c->names.find(Key(Text(name, 255)));
        if (it == c->names.end() || !Current(*c, it->second))
            return R::NotReady;
        *out = it->second;
        return R::Ok;
    });
}
R __cdecl Next(uint64_t id, uint32_t previous, uint32_t *out)
{
    if (!out)
        return R::InvalidArgument;
    return Call([&] {
        auto *c = Get(id);
        if (!c)
            return R::InvalidHandle;
        size_t i = previous == UINT32_MAX ? 0 : size_t(previous) + 1;
        for (; i < c->events.size(); ++i)
            if (Current(*c, uint32_t(i)))
            {
                *out = uint32_t(i);
                return R::Ok;
            }
        return R::NotReady;
    });
}
R __cdecl Read(uint64_t id, uint32_t index, BlueSoundCueInfo *out)
{
    return Call([&] {
        Need(out && out->size == sizeof(*out));
        auto *c = Get(id);
        if (!c)
            return R::InvalidHandle;
        auto *l = Current(*c, index);
        if (!l)
            return R::NotReady;
        BlueSoundCueInfo info{};
        info.size = sizeof(info);
        info.index = index;
        info.script = l->script;
        info.flags = l->flags;
        info.variantCount = uint32_t(l->variants.size());
        info.volumeMin = l->volumeMin;
        info.volumeMax = l->volumeMax;
        info.pitchMin = l->pitchMin;
        info.pitchMax = l->pitchMax;
        info.levelMin = l->levelMin;
        info.levelMax = l->levelMax;
        info.channel = l->channel;
        info.delayMilliseconds = l->delay;
        Copy(info.name, c->events[index].name);
        Copy(info.source, c->scripts[l->script].name);
        *out = info;
        return R::Ok;
    });
}
R __cdecl Variant(uint64_t id, uint32_t index, uint32_t variant, BlueSoundCueVariant *out)
{
    return Call([&] {
        Need(out);
        auto *c = Get(id);
        if (!c)
            return R::InvalidHandle;
        auto *l = Current(*c, index);
        if (!l)
            return R::NotReady;
        Need(variant < l->variants.size());
        *out = l->variants[variant];
        return R::Ok;
    });
}
R __cdecl Select(uint64_t id, uint32_t index, uint32_t gender, uint32_t advance, BlueSoundCueSelection *out)
{
    return Call([&] {
        Need(out && out->size == sizeof(*out) && gender <= 2 && advance <= 1);
        auto *c = Get(id);
        if (!c)
            return R::InvalidHandle;
        auto *l = Current(*c, index);
        if (!l)
            return R::NotReady;
        auto random = c->random;
        auto bag = c->events[index].bags[gender];
        std::vector<uint32_t> choices;
        for (uint32_t i = 0; i < l->variants.size(); ++i)
        {
            auto &v = l->variants[i];
            if (v.present && (!v.gender || v.gender == (gender ? gender : 1)))
                choices.push_back(i);
        }
        if (choices.empty())
            return R::NotReady;
        if (bag.empty())
        {
            bag = choices;
            std::shuffle(bag.begin(), bag.end(), random);
        }
        uint32_t chosen = bag.back();
        bag.pop_back();
        BlueSoundCueSelection result{};
        result.size = sizeof(result);
        result.variant = chosen;
        result.variantCount = uint32_t(choices.size());
        result.volume = std::uniform_real_distribution<float>(l->volumeMin, l->volumeMax)(random);
        result.pitch = std::uniform_int_distribution<int>(l->pitchMin, l->pitchMax)(random);
        result.level = std::uniform_int_distribution<int>(l->levelMin, l->levelMax)(random);
        memcpy(result.wave, l->variants[chosen].wave, sizeof(result.wave));
        if (advance)
        {
            c->random = random;
            c->events[index].bags[gender] = std::move(bag);
        }
        *out = result;
        return R::Ok;
    });
}
R __cdecl Edit(uint64_t id, uint32_t index, const BlueSoundCueDefinition *d,
               const BlueSoundCueVariant *variants, uint32_t count)
{
    return Call([&] {
        Need(d && variants);
        auto *c = Get(id);
        if (!c)
            return R::InvalidHandle;
        auto *old = Current(*c, index);
        if (!old)
            return R::NotReady;
        Need(Key(Text(d->name, 255)) == Key(c->events[index].name));
        auto pending = Definition(*d, variants, count);
        pending.script = old->script;
        pending.serial = old->serial;
        *old = std::move(pending);
        c->scripts[old->script].dirty = true;
        ClearBags(c->events[index]);
        return R::Ok;
    });
}
R __cdecl Remove(uint64_t id, uint32_t index)
{
    return Call([&] {
        auto *c = Get(id);
        if (!c)
            return R::InvalidHandle;
        if (!Current(*c, index))
            return R::NotReady;
        for (const auto &l : c->events[index].layers)
            c->scripts[l.script].dirty = true;
        c->events[index].layers.clear();
        ClearBags(c->events[index]);
        return R::Ok;
    });
}
R __cdecl Rename(uint64_t id, uint32_t index, const char *name)
{
    return Call([&] {
        auto *c = Get(id);
        if (!c)
            return R::InvalidHandle;
        if (!Current(*c, index))
            return R::NotReady;
        auto text = Text(name, 255), key = Key(text);
        auto found = c->names.find(key);
        Need(found == c->names.end() || found->second == index);
        c->names.emplace(key, index);
        c->names.erase(Key(c->events[index].name));
        c->names.insert_or_assign(key, index);
        c->events[index].name = std::move(text);
        for (const auto &l : c->events[index].layers)
            c->scripts[l.script].dirty = true;
        return R::Ok;
    });
}
R __cdecl Move(uint64_t id, uint32_t index, const char *file)
{
    return Call([&] {
        auto *c = Get(id);
        if (!c)
            return R::InvalidHandle;
        auto *layer = Current(*c, index);
        if (!layer)
            return R::NotReady;
        auto old = layer->script;
        auto target = File(*c, Text(file, 1023), c->scripts[old].overlay, c->scripts[old].preload);
        layer = Current(*c, index);
        layer->script = target;
        c->scripts[target].dirty = true;
        c->scripts[old].dirty = true;
        return R::Ok;
    });
}
void ScriptInfo(Context &c, uint32_t index, BlueSoundCueScript &out)
{
    Need(index < c.scripts.size());
    const auto &s = c.scripts[index];
    out = {};
    out.size = sizeof(out);
    out.index = index;
    out.dirty = s.dirty;
    out.overlay = s.overlay;
    out.active = s.active;
    out.preload = s.preload;
    Copy(out.file, s.name);
}
R __cdecl NextScript(uint64_t id, uint32_t previous, BlueSoundCueScript *out)
{
    return Call([&] {
        Need(out && out->size == sizeof(*out));
        auto *c = Get(id);
        if (!c)
            return R::InvalidHandle;
        for (size_t i = previous == UINT32_MAX ? 0 : size_t(previous) + 1; i < c->scripts.size(); ++i)
            if (c->scripts[i].active)
            {
                ScriptInfo(*c, uint32_t(i), *out);
                return R::Ok;
            }
        return R::NotReady;
    });
}
R __cdecl ReadScript(uint64_t id, uint32_t index, BlueSoundCueScript *out)
{
    return Call([&] {
        Need(out && out->size == sizeof(*out));
        auto *c = Get(id);
        if (!c)
            return R::InvalidHandle;
        ScriptInfo(*c, index, *out);
        return R::Ok;
    });
}
R __cdecl Clean(uint64_t id, uint32_t index)
{
    return Call([&] {
        auto *c = Get(id);
        if (!c)
            return R::InvalidHandle;
        Need(index < c->scripts.size());
        c->scripts[index].dirty = false;
        return R::Ok;
    });
}
R __cdecl ClearOverrides(uint64_t id)
{
    return Call([&] {
        auto *c = Get(id);
        if (!c)
            return R::InvalidHandle;
        for (auto &e : c->events)
        {
            std::erase_if(e.layers, [&](const auto &l) { return c->scripts[l.script].overlay; });
            ClearBags(e);
        }
        for (auto &s : c->scripts)
            if (s.overlay)
                s.active = false;
        return R::Ok;
    });
}
R __cdecl Present(uint64_t id, uint32_t index, uint32_t variant, uint32_t present)
{
    return Call([&] {
        Need(present <= 1);
        auto *c = Get(id);
        if (!c)
            return R::InvalidHandle;
        auto *l = Current(*c, index);
        if (!l)
            return R::NotReady;
        Need(variant < l->variants.size());
        l->variants[variant].present = present;
        l->flags &= ~BLUE_CUE_MISSING;
        for (auto &v : l->variants)
            if (!v.present)
                l->flags |= BLUE_CUE_MISSING;
        ClearBags(c->events[index]);
        return R::Ok;
    });
}
const BlueSoundCueAPI api{sizeof(api), 1,          Create, Destroy,        Import, Find,   Next,
                          Read,        Variant,    Select, Edit,           Remove, Rename, Move,
                          NextScript,  ReadScript, Clean,  ClearOverrides, Present};
} // namespace
BLUE_WORLD_SERVICE_EXPORT const BlueSoundCueAPI *__cdecl BlueEngine_GetSoundCueAPI(uint32_t v, uint32_t s)
{
    return v == 1 && s == sizeof(api) ? &api : nullptr;
}
