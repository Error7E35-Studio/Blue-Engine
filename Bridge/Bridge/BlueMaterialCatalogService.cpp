// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

#include "BlueMaterialCatalogAPI.h"
#include "BlueWorldServicesInternal.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <string>
#include <unordered_map>

// 设备查询由实际运行时实现；材质目录本身可用于无窗口的工具。
// The real runtime supplies device data; the catalog also works without a window.
BlueEntityResult BlueReadRenderDevice(BlueRenderDeviceInfo *);
namespace
{
using R = BlueEntityResult;
struct Record
{
    BlueMaterialInfo info{};
    std::unordered_map<std::string, std::string> properties;
};
struct Storage
{
    std::mutex mutex;
    uint64_t next = 1;
    std::unordered_map<uint64_t, std::unique_ptr<Record>> records;
    std::unordered_map<std::string, uint64_t> names;
};
Storage &Store()
{
    static Storage storage;
    return storage;
}
std::string Text(const char *p, size_t limit, bool empty = false)
{
    if (!p)
        throw std::invalid_argument("null text");
    size_t n = 0;
    while (n <= limit && p[n])
        ++n;
    if (n > limit || (!empty && !n))
        throw std::invalid_argument("invalid text length");
    return std::string(p, n);
}
std::string Key(const char *p, size_t limit)
{
    auto key = Text(p, limit);
    for (char &c : key)
    {
        if (c == '\\')
            c = '/';
        if (c >= 'A' && c <= 'Z')
            c += char('a' - 'A');
    }
    return key;
}
template <size_t N> void Copy(char (&dst)[N], const std::string &text)
{
    if (text.size() >= N)
        throw std::invalid_argument("text too long");
    std::memcpy(dst, text.c_str(), text.size() + 1);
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
Record *FindRecord(uint64_t id)
{
    auto i = Store().records.find(id);
    return i == Store().records.end() ? nullptr : i->second.get();
}
R __cdecl Create(const BlueMaterialDescription *input, uint64_t *output)
{
    if (!input || input->size != sizeof(*input) || !output || input->propertyCount > 4096 ||
        (input->propertyCount && !input->properties) || input->error > 1)
        return R::InvalidArgument;
    *output = 0;
    return Call([&] {
        const auto name = Key(input->name, 259);
        if (Store().names.count(name))
            return R::NotReady;
        auto record = std::make_unique<Record>();
        record->info.size = sizeof(BlueMaterialInfo);
        Copy(record->info.name, name);
        Copy(record->info.group, Text(input->group, 127, true));
        Copy(record->info.program, Text(input->program, 127));
        record->info.alpha = 1;
        record->info.color[0] = record->info.color[1] = record->info.color[2] = 1;
        record->info.error = input->error;
        record->info.revision = 1;
        for (uint32_t i = 0; i < input->propertyCount; ++i)
            record->properties[Key(input->properties[i].name, 127)] =
                Text(input->properties[i].value, 65535, true);
        if (!Store().next)
            return R::InternalError;
        const auto handle = Store().next++;
        record->info.handle = handle;
        Store().records.emplace(handle, std::move(record));
        try
        {
            Store().names.emplace(name, handle);
        }
        catch (...)
        {
            Store().records.erase(handle);
            throw;
        }
        *output = handle;
        return R::Ok;
    });
}
R __cdecl Find(const char *name, uint64_t *output)
{
    if (!output)
        return R::InvalidArgument;
    *output = 0;
    return Call([&] {
        auto i = Store().names.find(Key(name, 259));
        if (i == Store().names.end())
            return R::NotReady;
        *output = i->second;
        return R::Ok;
    });
}
R __cdecl Read(uint64_t id, BlueMaterialInfo *output)
{
    if (!output || output->size != sizeof(*output))
        return R::InvalidArgument;
    return Call([&] {
        auto *record = FindRecord(id);
        if (!record)
            return R::InvalidHandle;
        *output = record->info;
        return R::Ok;
    });
}
R __cdecl Property(uint64_t id, const char *key, char *output, uint32_t capacity, uint32_t *required)
{
    if (!required || (!output && capacity))
        return R::InvalidArgument;
    *required = 0;
    return Call([&] {
        auto *record = FindRecord(id);
        if (!record)
            return R::InvalidHandle;
        auto i = record->properties.find(Key(key, 127));
        if (i == record->properties.end())
            return R::NotReady;
        *required = uint32_t(i->second.size() + 1);
        if (capacity < *required)
            return R::BufferTooSmall;
        std::memcpy(output, i->second.c_str(), *required);
        return R::Ok;
    });
}
R __cdecl SetProperty(uint64_t id, const char *key, const char *value)
{
    return Call([&] {
        auto *record = FindRecord(id);
        if (!record)
            return R::InvalidHandle;
        auto name = Key(key, 127);
        auto text = Text(value, 65535, true);
        if (!record->properties.count(name) && record->properties.size() >= 4096)
            return R::AllocationFailed;
        record->properties[name] = std::move(text);
        ++record->info.revision;
        return R::Ok;
    });
}
R __cdecl Reference(uint64_t id, int32_t delta)
{
    return Call([&] {
        auto *record = FindRecord(id);
        if (!record)
            return R::InvalidHandle;
        const int64_t next = int64_t(record->info.references) + delta;
        if (next < 0 || next > INT32_MAX)
            return R::InvalidArgument;
        record->info.references = int32_t(next);
        return R::Ok;
    });
}
R __cdecl State(uint64_t id, uint32_t flags, float alpha, const float *color)
{
    if (!color || !std::isfinite(alpha) || alpha < 0 || alpha > 1)
        return R::InvalidArgument;
    for (int i = 0; i < 3; ++i)
        if (!std::isfinite(color[i]) || color[i] < 0)
            return R::InvalidArgument;
    return Call([&] {
        auto *record = FindRecord(id);
        if (!record)
            return R::InvalidHandle;
        record->info.flags = flags;
        record->info.alpha = alpha;
        std::copy_n(color, 3, record->info.color);
        ++record->info.revision;
        return R::Ok;
    });
}
R __cdecl Device(BlueRenderDeviceInfo *output)
{
    return BlueReadRenderDevice(output);
}
R __cdecl Erase(uint64_t id)
{
    return Call([&] {
        auto *record = FindRecord(id);
        if (!record)
            return R::InvalidHandle;
        if (record->info.references)
            return R::NotReady;
        Store().names.erase(record->info.name);
        Store().records.erase(id);
        return R::Ok;
    });
}
R __cdecl Program(uint64_t id, const char *program)
{
    return Call([&] {
        auto *record = FindRecord(id);
        if (!record)
            return R::InvalidHandle;
        Copy(record->info.program, Text(program, 127));
        ++record->info.revision;
        return R::Ok;
    });
}
const BlueMaterialCatalogAPI api{sizeof(BlueMaterialCatalogAPI),
                                 1,
                                 Create,
                                 Find,
                                 Read,
                                 Property,
                                 SetProperty,
                                 Reference,
                                 State,
                                 Device,
                                 Erase,
                                 Program};
} // namespace
BLUE_WORLD_SERVICE_EXPORT const BlueMaterialCatalogAPI *__cdecl BlueEngine_GetMaterialCatalogAPI(
    uint32_t version, uint32_t size)
{
    return version == 1 && size == sizeof(api) ? &api : nullptr;
}
void BlueResetMaterialCatalog()
{
    std::lock_guard<std::mutex> lock(Store().mutex);
    Store().records.clear();
    Store().names.clear();
}
