// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#include "BlueSpatialPartitionAPI.h"
#include "BlueWorldServicesInternal.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <limits>
#include <memory>
#include <mutex>
#include <new>
#include <string>
#include <unordered_map>
#include <vector>

namespace
{
    using Result = BlueEntityResult;
    struct Partition
    {
        uint64_t nextObject = 1;
        uint64_t nextHide = 1;
        uint32_t suppressed = 0;
        uint64_t queryRequests = 0;
        uint64_t matchRequests = 0;
        std::unordered_map<uint64_t, BluePartitionRecord> objects;
        std::unordered_map<uint64_t, uint64_t> hidden;
    };
    struct Storage
    {
        std::mutex mutex;
        uint64_t next = 1;
        std::unordered_map<uint64_t, std::unique_ptr<Partition>> partitions;
    };
    Storage& Store() { static Storage storage; return storage; }

    template<class Function> Result Call(const Function& function) noexcept
    {
        try { std::lock_guard<std::mutex> lock(Store().mutex); return function(); }
        catch (const std::bad_alloc&) { return Result::AllocationFailed; }
        catch (...) { return Result::InternalError; }
    }
    Partition* Find(uint64_t id)
    {
        const auto entry = Store().partitions.find(id);
        return entry == Store().partitions.end() ? nullptr : entry->second.get();
    }
    bool Bounds(const BlueEntityBounds* bounds)
    {
        if (!bounds || bounds->size != sizeof(*bounds)) return false;
        for (int axis = 0; axis < 3; ++axis)
            if (!std::isfinite(bounds->mins[axis]) || !std::isfinite(bounds->maxs[axis]) ||
                bounds->mins[axis] > bounds->maxs[axis]) return false;
        return true;
    }
    bool QueryValid(const BluePartitionQuery* query)
    {
        if (!query || query->size != sizeof(*query) || query->includeHidden > 1 ||
            static_cast<uint32_t>(query->kind) > 4) return false;
        for (int axis = 0; axis < 3; ++axis)
        {
            if (!std::isfinite(query->start[axis])) return false;
            if (query->kind == BluePartitionQueryKind::Bounds &&
                (!std::isfinite(query->delta[axis]) || query->start[axis] > query->delta[axis])) return false;
            if (query->kind == BluePartitionQueryKind::SweptBox && !std::isfinite(query->delta[axis])) return false;
            if ((query->kind == BluePartitionQueryKind::Box || query->kind == BluePartitionQueryKind::SweptBox) &&
                (!std::isfinite(query->extents[axis]) || query->extents[axis] < 0)) return false;
        }
        return query->kind != BluePartitionQueryKind::Sphere ||
            (std::isfinite(query->radius) && query->radius >= 0);
    }
    bool Intersects(const BluePartitionQuery& query, const BlueEntityBounds& bounds)
    {
        if (query.kind == BluePartitionQueryKind::Bounds)
        {
            for (int axis = 0; axis < 3; ++axis)
                if (bounds.maxs[axis] < query.start[axis] || bounds.mins[axis] > query.delta[axis]) return false;
            return true;
        }
        if (query.kind == BluePartitionQueryKind::Sphere)
        {
            double distance = 0;
            for (int axis = 0; axis < 3; ++axis)
            {
                const double center = query.start[axis];
                const double gap = (std::max)(0.0, (std::max)(
                    static_cast<double>(bounds.mins[axis]) - center,
                    center - static_cast<double>(bounds.maxs[axis])));
                distance += gap * gap;
            }
            return distance <= static_cast<double>(query.radius) * query.radius;
        }
        double enter = 0, leave = 1;
        for (int axis = 0; axis < 3; ++axis)
        {
            const double extent = query.kind == BluePartitionQueryKind::Point ? 0 : query.extents[axis];
            const double lower = static_cast<double>(bounds.mins[axis]) - extent;
            const double upper = static_cast<double>(bounds.maxs[axis]) + extent;
            const double start = query.start[axis];
            const double delta = query.kind == BluePartitionQueryKind::SweptBox ? query.delta[axis] : 0;
            if (delta == 0)
            {
                if (start < lower || start > upper) return false;
            }
            else
            {
                double first = (lower - start) / delta;
                double last = (upper - start) / delta;
                if (first > last) std::swap(first, last);
                enter = (std::max)(enter, first);
                leave = (std::min)(leave, last);
                if (enter > leave) return false;
            }
        }
        return true;
    }

    Result __cdecl Create(uint64_t* output)
    {
        if (!output) return Result::InvalidArgument;
        *output = 0;
        return Call([&]()
        {
            auto& store = Store();
            if (store.next == 0) return Result::InternalError;
            auto partition = std::make_unique<Partition>();
            const uint64_t id = store.next++;
            store.partitions.emplace(id, std::move(partition));
            *output = id;
            return Result::Ok;
        });
    }
    Result __cdecl Destroy(uint64_t id)
    { return Call([&]() { return Store().partitions.erase(id) ? Result::Ok : Result::InvalidHandle; }); }

    Result __cdecl CreateObject(uint64_t id, uint64_t userId, uint32_t lists,
        const BlueEntityBounds* bounds, uint64_t* output)
    {
        if (!output || (bounds && !Bounds(bounds))) return Result::InvalidArgument;
        *output = 0;
        return Call([&]()
        {
            auto* partition = Find(id);
            if (!partition) return Result::InvalidHandle;
            if (partition->nextObject == 0) return Result::InternalError;
            BluePartitionRecord record{};
            record.object = partition->nextObject++;
            record.userId = userId;
            record.revision = 1;
            record.lists = lists;
            record.hasBounds = bounds ? 1u : 0u;
            record.bounds.size = sizeof(record.bounds);
            if (bounds) record.bounds = *bounds;
            partition->objects.emplace(record.object, record);
            *output = record.object;
            return Result::Ok;
        });
    }
    Result __cdecl DestroyObject(uint64_t id, uint64_t object)
    {
        return Call([&]()
        {
            auto* partition = Find(id);
            if (!partition || !partition->objects.erase(object)) return Result::InvalidHandle;
            for (auto it = partition->hidden.begin(); it != partition->hidden.end();)
                if (it->second == object) it = partition->hidden.erase(it); else ++it;
            return Result::Ok;
        });
    }
    template<class Function> Result Update(uint64_t id, uint64_t object, const Function& function)
    {
        return Call([&]()
        {
            auto* partition = Find(id);
            if (!partition) return Result::InvalidHandle;
            auto found = partition->objects.find(object);
            if (found == partition->objects.end()) return Result::InvalidHandle;
            if (found->second.revision == (std::numeric_limits<uint64_t>::max)()) return Result::InternalError;
            function(found->second);
            ++found->second.revision;
            return Result::Ok;
        });
    }
    Result __cdecl Move(uint64_t id, uint64_t object, const BlueEntityBounds* bounds)
    {
        if (!Bounds(bounds)) return Result::InvalidArgument;
        return Update(id, object, [&](BluePartitionRecord& record) { record.bounds = *bounds; record.hasBounds = 1; });
    }
    Result __cdecl ChangeLists(uint64_t id, uint64_t object, uint32_t remove, uint32_t add)
    { return Update(id, object, [&](BluePartitionRecord& record) { record.lists = (record.lists & ~remove) | add; }); }

    Result __cdecl Hide(uint64_t id, uint64_t object, uint64_t* output)
    {
        if (!output) return Result::InvalidArgument;
        *output = 0;
        return Call([&]()
        {
            auto* partition = Find(id);
            if (!partition) return Result::InvalidHandle;
            auto found = partition->objects.find(object);
            if (found == partition->objects.end()) return Result::InvalidHandle;
            auto& record = found->second;
            if (!partition->nextHide || record.hiddenDepth == (std::numeric_limits<uint32_t>::max)() ||
                record.revision == (std::numeric_limits<uint64_t>::max)()) return Result::InternalError;
            const uint64_t token = partition->nextHide++;
            partition->hidden.emplace(token, object);
            ++record.hiddenDepth;
            ++record.revision;
            *output = token;
            return Result::Ok;
        });
    }
    Result __cdecl Unhide(uint64_t id, uint64_t token)
    {
        return Call([&]()
        {
            auto* partition = Find(id);
            if (!partition) return Result::InvalidHandle;
            auto hidden = partition->hidden.find(token);
            if (hidden == partition->hidden.end()) return Result::InvalidHandle;
            auto found = partition->objects.find(hidden->second);
            if (found == partition->objects.end() || !found->second.hiddenDepth) return Result::InternalError;
            if (found->second.revision == (std::numeric_limits<uint64_t>::max)()) return Result::InternalError;
            --found->second.hiddenDepth;
            ++found->second.revision;
            partition->hidden.erase(hidden);
            return Result::Ok;
        });
    }
    Result __cdecl Suppress(uint64_t id, uint32_t mask, uint32_t enabled, uint32_t* previous)
    {
        if (!previous || enabled > 1) return Result::InvalidArgument;
        return Call([&]()
        {
            auto* partition = Find(id);
            if (!partition) return Result::InvalidHandle;
            const uint32_t next = enabled ? partition->suppressed | mask : partition->suppressed & ~mask;
            const uint32_t changed = next ^ partition->suppressed;
            for (const auto& entry : partition->objects)
                if ((entry.second.lists & changed) &&
                    entry.second.revision == (std::numeric_limits<uint64_t>::max)()) return Result::InternalError;
            *previous = partition->suppressed;
            partition->suppressed = next;
            for (auto& entry : partition->objects)
                if (entry.second.lists & changed) ++entry.second.revision;
            return Result::Ok;
        });
    }
    Result __cdecl GetObject(uint64_t id, uint64_t object, BluePartitionRecord* output)
    {
        if (!output) return Result::InvalidArgument;
        return Call([&]()
        {
            auto* partition = Find(id);
            if (!partition) return Result::InvalidHandle;
            auto found = partition->objects.find(object);
            if (found == partition->objects.end()) return Result::InvalidHandle;
            *output = found->second;
            return Result::Ok;
        });
    }
    Result __cdecl Query(uint64_t id, const BluePartitionQuery* query,
        BluePartitionRecord* output, uint32_t capacity, uint32_t* count)
    {
        if (!count || !QueryValid(query) || (capacity && !output)) return Result::InvalidArgument;
        *count = 0;
        return Call([&]()
        {
            auto* partition = Find(id);
            if (!partition) return Result::InvalidHandle;
            if (partition->queryRequests != (std::numeric_limits<uint64_t>::max)()) ++partition->queryRequests;
            std::vector<BluePartitionRecord> hits;
            const uint32_t lists = query->lists & ~partition->suppressed;
            for (const auto& entry : partition->objects)
            {
                const auto& record = entry.second;
                if (record.hasBounds && (record.lists & lists) &&
                    (query->includeHidden || !record.hiddenDepth) && Intersects(*query, record.bounds))
                    hits.push_back(record);
            }
            if (hits.size() > (std::numeric_limits<uint32_t>::max)()) return Result::InternalError;
            *count = static_cast<uint32_t>(hits.size());
            if (!output && capacity == 0) return Result::Ok;
            if (capacity < hits.size()) return Result::BufferTooSmall;
            std::sort(hits.begin(), hits.end(), [](const auto& a, const auto& b) { return a.object < b.object; });
            if (!hits.empty()) std::copy(hits.begin(), hits.end(), output);
            return Result::Ok;
        });
    }
    Result __cdecl MatchObject(uint64_t id, uint64_t object, const BluePartitionQuery* query,
        BluePartitionRecord* output, uint32_t* match)
    {
        if (!match || !QueryValid(query)) return Result::InvalidArgument;
        *match = 0;
        return Call([&]()
        {
            auto* partition = Find(id);
            if (!partition) return Result::InvalidHandle;
            if (partition->matchRequests != (std::numeric_limits<uint64_t>::max)()) ++partition->matchRequests;
            auto found = partition->objects.find(object);
            if (found == partition->objects.end()) return Result::InvalidHandle;
            const auto& record = found->second;
            if (output) *output = record;
            *match = record.hasBounds && (record.lists & query->lists & ~partition->suppressed) &&
                (query->includeHidden || !record.hiddenDepth) && Intersects(*query, record.bounds) ? 1u : 0u;
            return Result::Ok;
        });
    }
    Result __cdecl GetStats(uint64_t id, BluePartitionStats* output)
    {
        if (!output || output->size != sizeof(*output)) return Result::InvalidArgument;
        return Call([&]()
        {
            auto* partition = Find(id);
            if (!partition) return Result::InvalidHandle;
            BluePartitionStats stats{}; stats.size = sizeof(stats);
            stats.suppressedLists = partition->suppressed;
            stats.objects = partition->objects.size();
            stats.queryRequests = partition->queryRequests;
            stats.matchRequests = partition->matchRequests;
            for (const auto& entry : partition->objects)
            {
                if (entry.second.hasBounds) ++stats.boundedObjects;
                if (entry.second.hiddenDepth) ++stats.hiddenObjects;
            }
            *output = stats;
            return Result::Ok;
        });
    }
    Result __cdecl WriteStats(uint64_t id, const char* filename) noexcept
    {
        if (!filename || !*filename) return Result::InvalidArgument;
        BluePartitionStats stats{}; stats.size = sizeof(stats);
        const Result status = GetStats(id, &stats);
        if (status != Result::Ok) return status;
        try
        {
            char text[512]{};
            std::snprintf(text, sizeof(text),
                "BlueSpatialPartition: objects=%llu bounded=%llu hidden=%llu queries=%llu matches=%llu suppressed=0x%X\n",
                static_cast<unsigned long long>(stats.objects), static_cast<unsigned long long>(stats.boundedObjects),
                static_cast<unsigned long long>(stats.hiddenObjects), static_cast<unsigned long long>(stats.queryRequests),
                static_cast<unsigned long long>(stats.matchRequests), stats.suppressedLists);
#if defined(__cpp_char8_t)
            std::u8string utf8(std::char_traits<char>::length(filename), u8'\0');
            if (!utf8.empty()) std::memcpy(utf8.data(), filename, utf8.size());
            const std::filesystem::path path(utf8);
#else
            const auto path = std::filesystem::u8path(filename);
#endif
            std::ofstream file(path, std::ios::binary | std::ios::trunc);
            if (!file || !(file << text)) return Result::InternalError;
            file.close();
            return file.fail() ? Result::InternalError : Result::Ok;
        }
        catch (const std::bad_alloc&) { return Result::AllocationFailed; }
        catch (...) { return Result::InternalError; }
    }
    const BlueSpatialPartitionAPI kAPI{sizeof(BlueSpatialPartitionAPI), 2u,
        &Create, &Destroy, &CreateObject, &DestroyObject, &Move, &ChangeLists,
        &Hide, &Unhide, &Suppress, &GetObject, &Query, &MatchObject, &GetStats, &WriteStats};
    const BlueSpatialPartitionAPI kLegacy = []()
    {
        auto api = kAPI;
        api.version = 1;
        api.size = static_cast<uint32_t>(offsetof(BlueSpatialPartitionAPI, MatchObject));
        api.MatchObject = nullptr; api.GetStats = nullptr; api.WriteStats = nullptr;
        return api;
    }();
}

BLUE_WORLD_SERVICE_EXPORT const BlueSpatialPartitionAPI* __cdecl BlueEngine_GetSpatialPartitionAPI(uint32_t version, uint32_t size)
{
    if (version == kAPI.version && size == kAPI.size) return &kAPI;
    if (version == kLegacy.version && size == kLegacy.size) return &kLegacy;
    return nullptr;
}

void BlueResetSpatialPartitions()
{
    std::lock_guard<std::mutex> lock(Store().mutex);
    Store().partitions.clear();
    // Never reset the ID counter: old handles remain invalid across runtime restarts.
}
