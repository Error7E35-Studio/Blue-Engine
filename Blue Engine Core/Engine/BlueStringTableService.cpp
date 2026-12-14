// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#include "BlueStringTableAPI.h"
#include <algorithm>
#include <cstring>
#include <map>
#include <memory>
#include <string>
#include <thread>
#include <vector>
// 命名空间、数据、时钟和修改检测均由 Core 拥有。/ Core owns namespaces, data, clocks and mutation tracking.
namespace
{
using R = BlueEntityResult;
struct Entry
{
    std::string text;
    std::vector<uint8_t> data;
};
struct Table
{
    BlueStringTableInfo info{};
    std::vector<Entry> entries;
    std::map<std::string, int32_t> lookup;
};
struct Group
{
    std::map<uint64_t, Table> tables;
};
std::map<uint64_t, Group> groups;
uint64_t nextId = 1;
const auto owner = std::this_thread::get_id();
template <class F> R Use(uint64_t group, uint64_t table, F callback)
{
    if (owner != std::this_thread::get_id())
        return R::WrongThread;
    auto g = groups.find(group);
    if (g == groups.end())
        return R::InvalidHandle;
    auto t = g->second.tables.find(table);
    if (t == g->second.tables.end())
        return R::InvalidHandle;
    try
    {
        return callback(t->second);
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
std::string Key(const char *value, bool filenames)
{
    std::string key = value;
    for (auto &c : key)
    {
        if (c >= 'A' && c <= 'Z')
            c = char(c + 'a' - 'A');
        if (filenames && c == '\\')
            c = '/';
    }
    return key;
}
R Copy(const void *data, uint32_t bytes, void *output, uint32_t capacity, uint32_t *count)
{
    if (!count || (!output && capacity))
        return R::InvalidArgument;
    *count = bytes;
    if (capacity < bytes)
        return R::BufferTooSmall;
    if (bytes)
        std::memcpy(output, data, bytes);
    return R::Ok;
}
R __cdecl Create(uint64_t *result)
{
    if (owner != std::this_thread::get_id())
        return R::WrongThread;
    if (!result || !nextId)
        return R::InvalidArgument;
    try
    {
        const auto id = nextId++;
        groups.emplace(id, Group{});
        *result = id;
        return R::Ok;
    }
    catch (...)
    {
        return R::AllocationFailed;
    }
}
R __cdecl Destroy(uint64_t id)
{
    if (owner != std::this_thread::get_id())
        return R::WrongThread;
    return groups.erase(id) ? R::Ok : R::InvalidHandle;
}
R __cdecl Clear(uint64_t id)
{
    if (owner != std::this_thread::get_id())
        return R::WrongThread;
    auto g = groups.find(id);
    if (g == groups.end())
        return R::InvalidHandle;
    g->second.tables.clear();
    return R::Ok;
}
R __cdecl Add(uint64_t group, const BlueStringTableInfo *input, uint64_t *output)
{
    if (owner != std::this_thread::get_id())
        return R::WrongThread;
    auto g = groups.find(group);
    if (g == groups.end())
        return R::InvalidHandle;
    if (!input || input->size != sizeof(*input) || !output ||
        !std::memchr(input->name, 0, sizeof(input->name)) || !input->name[0] || !input->capacity ||
        input->capacity > 65535 || input->fixedBytes > 65535 || input->networkBits > input->fixedBytes * 8 ||
        input->filenames > 1 || !nextId || g->second.tables.size() >= 1024)
        return R::InvalidArgument;
    for (auto &[id, t] : g->second.tables)
        if (Key(t.info.name, false) == Key(input->name, false))
            return R::InvalidArgument;
    try
    {
        Table table;
        table.info = *input;
        table.info.slot = uint32_t(g->second.tables.size());
        table.info.count = 0;
        table.info.revision = 0;
        table.info.tick = 0;
        table.info.changed = -1;
        table.info.clientAdd = 0;
        table.info.entryBits = 0;
        for (uint32_t n = input->capacity - 1; n; n >>= 1)
            ++table.info.entryBits;
        const auto id = nextId++;
        g->second.tables.emplace(id, std::move(table));
        *output = id;
        return R::Ok;
    }
    catch (...)
    {
        return R::AllocationFailed;
    }
}
R __cdecl Info(uint64_t g, uint64_t id, BlueStringTableInfo *out)
{
    return Use(g, id, [&](Table &t) {
        if (!out || out->size != sizeof(*out))
            return R::InvalidArgument;
        *out = t.info;
        return R::Ok;
    });
}
R __cdecl Configure(uint64_t g, uint64_t id, int32_t tick, uint32_t clientAdd)
{
    return Use(g, id, [&](Table &t) {
        if (tick < t.info.tick || clientAdd > 1)
            return R::InvalidArgument;
        t.info.tick = tick;
        t.info.clientAdd = clientAdd;
        return R::Ok;
    });
}
bool ValidData(const Table &t, int32_t bytes, const void *data)
{
    return bytes >= 0 && bytes <= 65535 && (!bytes || data) &&
           (!t.info.fixedBytes || !bytes || uint32_t(bytes) == t.info.fixedBytes);
}
R __cdecl Put(uint64_t g, uint64_t id, uint32_t authority, const char *value, const void *data, int32_t bytes,
              int32_t *index, uint32_t *changed)
{
    return Use(g, id, [&](Table &t) {
        if (!index || !changed || !value || strlen(value) > 65535 || bytes < -1 || authority > 1)
            return R::InvalidArgument;
        if (!authority && !t.info.clientAdd)
            return R::NotReady;
        if (bytes >= 0 && !ValidData(t, bytes, data))
            return R::InvalidArgument;
        const auto key = Key(value, t.info.filenames != 0);
        auto found = t.lookup.find(key);
        *changed = 0;
        if (found != t.lookup.end())
        {
            auto &e = t.entries[size_t(found->second)];
            *index = found->second;
            if (bytes >= 0)
            {
                std::vector<uint8_t> updated;
                if (bytes)
                    updated.assign(static_cast<const uint8_t *>(data),
                                   static_cast<const uint8_t *>(data) + bytes);
                if (updated != e.data)
                {
                    e.data.swap(updated);
                    ++t.info.revision;
                    t.info.changed = t.info.tick;
                    *changed = 1;
                }
            }
            return R::Ok;
        }
        if (t.entries.size() >= t.info.capacity)
            return R::NotReady;
        Entry entry;
        entry.text = t.info.filenames ? key : value;
        if (bytes > 0)
            entry.data.assign(static_cast<const uint8_t *>(data), static_cast<const uint8_t *>(data) + bytes);
        const auto slot = int32_t(t.entries.size());
        t.entries.reserve(t.entries.size() + 1);
        t.lookup.emplace(key, slot);
        t.entries.push_back(std::move(entry));
        ++t.info.count;
        ++t.info.revision;
        t.info.changed = t.info.tick;
        *index = slot;
        *changed = 1;
        return R::Ok;
    });
}
R __cdecl Find(uint64_t g, uint64_t id, const char *value, int32_t *index)
{
    return Use(g, id, [&](Table &t) {
        if (!value || !index)
            return R::InvalidArgument;
        auto p = t.lookup.find(Key(value, t.info.filenames != 0));
        *index = p == t.lookup.end() ? -1 : p->second;
        return p == t.lookup.end() ? R::NotReady : R::Ok;
    });
}
R __cdecl ReadText(uint64_t g, uint64_t id, uint32_t index, char *output, uint32_t capacity, uint32_t *count)
{
    return Use(g, id, [&](Table &t) {
        if (index >= t.entries.size())
            return R::InvalidArgument;
        const auto &s = t.entries[index].text;
        return Copy(s.c_str(), uint32_t(s.size() + 1), output, capacity, count);
    });
}
R __cdecl ReadData(uint64_t g, uint64_t id, uint32_t index, void *output, uint32_t capacity, uint32_t *count)
{
    return Use(g, id, [&](Table &t) {
        if (index >= t.entries.size())
            return R::InvalidArgument;
        const auto &d = t.entries[index].data;
        return Copy(d.data(), uint32_t(d.size()), output, capacity, count);
    });
}
R __cdecl WriteData(uint64_t g, uint64_t id, uint32_t index, const void *input, uint32_t bytes,
                    uint32_t *changed)
{
    return Use(g, id, [&](Table &t) {
        if (index >= t.entries.size() || !changed || bytes > 65535 || !ValidData(t, int32_t(bytes), input))
            return R::InvalidArgument;
        std::vector<uint8_t> value;
        if (bytes)
            value.assign(static_cast<const uint8_t *>(input), static_cast<const uint8_t *>(input) + bytes);
        *changed = 0;
        if (value != t.entries[index].data)
        {
            t.entries[index].data.swap(value);
            ++t.info.revision;
            t.info.changed = t.info.tick;
            *changed = 1;
        }
        return R::Ok;
    });
}
const BlueStringTableAPI api{sizeof(api), 1,   Create, Destroy,  Clear,    Add,      Info,
                             Configure,   Put, Find,   ReadText, ReadData, WriteData};
} // namespace
extern "C" __declspec(dllexport)
const BlueStringTableAPI *__cdecl BlueEngine_GetStringTableAPI(uint32_t v, uint32_t n)
{
    return v == 1 && n == sizeof(api) ? &api : nullptr;
}
