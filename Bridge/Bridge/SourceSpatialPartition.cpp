// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

// Source 窄字符 ABI 仅留在 Bridge。
// Keep the Source narrow-character ABI inside Bridge.
#ifdef UNICODE
#undef UNICODE
#endif
#ifdef _UNICODE
#undef _UNICODE
#endif
#ifndef COMPILER_MSVC
#define COMPILER_MSVC 1
#endif
#if defined(_M_X64)
#ifndef COMPILER_MSVC64
#define COMPILER_MSVC64 1
#endif
#ifndef PLATFORM_64BITS
#define PLATFORM_64BITS 1
#endif
#endif
#include "BridgeExport.h"
#include "BlueWorldServiceBinding.h"
#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <limits>
#include <memory>
#include <thread>
#include <type_traits>
#include <unordered_map>
#include <vector>
#include "mathlib/vector.h"
#include "cmodel.h"
#include "ispatialpartition.h"

extern "C" BLUE_BRIDGE_API uint32_t __cdecl
BlueBridge_RegisterSourceTestInterface(const char*, void*);
void BlueBridge_UnregisterSourceTestInterface(const char*, void*);

namespace
{
    using Result = BlueEntityResult;
    const BlueSpatialPartitionAPI& Core() { return BlueWorldServiceBinding::Partition(); }
    void Require(Result result, const char* operation) { BlueWorldServiceBinding::Require(result, operation); }

    float Float(double value)
    {
        if (!std::isfinite(value) || std::fabs(value) > (std::numeric_limits<float>::max)())
            BlueTier0Binding::Fail("Source partition coordinate cannot fit the Blue ABI.");
        return static_cast<float>(value);
    }
    void Point(const Vector& source, float* output)
    {
        output[0] = Float(source.x); output[1] = Float(-static_cast<double>(source.y)); output[2] = Float(source.z);
    }
    BlueEntityBounds Bounds(const Vector& mins, const Vector& maxs)
    {
        for (int axis = 0; axis < 3; ++axis)
            if (!std::isfinite(mins[axis]) || !std::isfinite(maxs[axis]) || mins[axis] > maxs[axis])
                BlueTier0Binding::Fail("Invalid Source partition bounds.");
        return BlueEntityBounds{sizeof(BlueEntityBounds), {mins.x, -maxs.y, mins.z}, {maxs.x, -mins.y, maxs.z}};
    }
    SpatialPartitionListMask_t SourceMask(uint32_t bits)
    {
        SpatialPartitionListMask_t result;
        static_assert(sizeof(result) == sizeof(bits));
        std::memcpy(&result, &bits, sizeof(bits));
        return result;
    }

    class SpatialPartition final : public ISpatialPartition
    {
        // 仅为 SDK 16 位句柄和回调对象保留映射，不保存几何或列表状态。
        // SDK handle/callback identity only; geometry and membership live in Core.
        struct Slot { IHandleEntity* entity = nullptr; BluePartitionObject object = 0; };
        struct Hidden { SpatialPartitionHandle_t source; BluePartitionObject object; BluePartitionHideToken native; };
        struct Callback { IPartitionQueryCallback* object; uint64_t id; bool legacy; };
    public:
        SpatialPartition()
        {
            m_slots.reserve(PARTITION_INVALID_HANDLE);
            m_free.reserve(PARTITION_INVALID_HANDLE);
            Require(Core().Create(&m_native), "Create native spatial partition");
        }
        ~SpatialPartition() override
        {
            const auto status = Core().Destroy(m_native);
            if (status != Result::Ok && status != Result::InvalidHandle)
                BlueTier0Binding::Fail("Native partition destruction failed.");
        }
        SpatialPartitionHandle_t CreateHandle(IHandleEntity* entity) override
        {
            Check(); if (!entity) return PARTITION_INVALID_HANDLE;
            SpatialPartitionHandle_t handle;
            if (!m_free.empty()) { handle = m_free.back(); m_free.pop_back(); }
            else
            {
                if (m_slots.size() >= PARTITION_INVALID_HANDLE) return PARTITION_INVALID_HANDLE;
                handle = static_cast<SpatialPartitionHandle_t>(m_slots.size()); m_slots.emplace_back();
            }
            BluePartitionObject object = 0;
            const auto status = Core().CreateObject(m_native, handle, 0, nullptr, &object);
            if (status == Result::AllocationFailed) { m_free.push_back(handle); return PARTITION_INVALID_HANDLE; }
            Require(status, "Create partition object");
            m_slots[handle] = Slot{entity, object};
            return handle;
        }
        SpatialPartitionHandle_t CreateHandle(IHandleEntity* entity, SpatialPartitionListMask_t lists,
            const Vector& mins, const Vector& maxs) override
        {
            Check(); Bounds(mins, maxs);
            const auto handle = CreateHandle(entity);
            if (handle != PARTITION_INVALID_HANDLE) { ElementMoved(handle, mins, maxs); Insert(lists, handle); }
            return handle;
        }
        void DestroyHandle(SpatialPartitionHandle_t handle) override
        {
            Check(); const auto object = Get(handle).object;
            Require(Core().DestroyObject(m_native, object), "Destroy partition object");
            for (auto it = m_hidden.begin(); it != m_hidden.end();)
                if (it->second.object == object) it = m_hidden.erase(it); else ++it;
            m_slots[handle] = Slot{}; m_free.push_back(handle);
        }
        void Insert(SpatialPartitionListMask_t lists, SpatialPartitionHandle_t handle) override
        { Change(handle, 0, static_cast<uint32_t>(lists)); }
        void Remove(SpatialPartitionListMask_t lists, SpatialPartitionHandle_t handle) override
        { Change(handle, static_cast<uint32_t>(lists), 0); }
        void RemoveAndInsert(SpatialPartitionListMask_t remove, SpatialPartitionListMask_t add,
            SpatialPartitionHandle_t handle) override
        { Change(handle, static_cast<uint32_t>(remove), static_cast<uint32_t>(add)); }
        void Remove(SpatialPartitionHandle_t handle) override { Change(handle, UINT32_MAX, 0); }
        void ElementMoved(SpatialPartitionHandle_t handle, const Vector& mins, const Vector& maxs) override
        {
            Check(); const auto bounds = Bounds(mins, maxs);
            Require(Core().Move(m_native, Get(handle).object, &bounds), "Move partition object");
        }
        SpatialTempHandle_t HideElement(SpatialPartitionHandle_t handle) override
        {
            Check(); const auto object = Get(handle).object;
            if (m_nextHidden == (std::numeric_limits<int>::max)())
                BlueTier0Binding::Fail("SDK hide-token IDs exhausted.");
            const int token = ++m_nextHidden;
            // 先分配映射；Core 调用失败不留下一个无法恢复的隐藏对象。
            // Allocate the compatibility mapping before changing Core visibility.
            auto entry = m_hidden.emplace(token, Hidden{handle, object, 0}).first;
            Require(Core().Hide(m_native, object, &entry->second.native), "Hide partition object");
            return token;
        }
        void UnhideElement(SpatialPartitionHandle_t handle, SpatialTempHandle_t token) override
        {
            Check(); const auto object = Get(handle).object;
            auto entry = m_hidden.find(token);
            if (entry == m_hidden.end() || entry->second.source != handle || entry->second.object != object)
                BlueTier0Binding::Fail("Invalid SDK hide-token mapping.");
            Require(Core().Unhide(m_native, entry->second.native), "Unhide partition object");
            m_hidden.erase(entry);
        }
        void InstallQueryCallback_V1(IPartitionQueryCallback* callback) override { Install(callback, true); }
        void InstallQueryCallback(IPartitionQueryCallback* callback) override { Install(callback, false); }
        void RemoveQueryCallback(IPartitionQueryCallback* callback) override
        {
            Check(); m_callbacks.erase(std::remove_if(m_callbacks.begin(), m_callbacks.end(),
                [callback](const Callback& c) { return c.object == callback; }), m_callbacks.end());
        }
        void EnumerateElementsInBox(SpatialPartitionListMask_t lists, const Vector& mins, const Vector& maxs,
            bool, IPartitionEnumerator* iterator) override
        {
            const auto bounds = Bounds(mins, maxs);
            auto query = QueryFor(lists, BluePartitionQueryKind::Bounds);
            for (int i = 0; i < 3; ++i) { query.start[i] = bounds.mins[i]; query.delta[i] = bounds.maxs[i]; }
            Enumerate(query, iterator);
        }
        void EnumerateElementsAtPoint(SpatialPartitionListMask_t lists, const Vector& point,
            bool, IPartitionEnumerator* iterator) override
        {
            auto query = QueryFor(lists, BluePartitionQueryKind::Point); Point(point, query.start);
            Enumerate(query, iterator);
        }
        void EnumerateElementsInSphere(SpatialPartitionListMask_t lists, const Vector& center, float radius,
            bool, IPartitionEnumerator* iterator) override
        {
            auto query = QueryFor(lists, BluePartitionQueryKind::Sphere); Point(center, query.start);
            query.radius = radius; Enumerate(query, iterator);
        }
        void EnumerateElementsAlongRay(SpatialPartitionListMask_t lists, const Ray_t& ray,
            bool, IPartitionEnumerator* iterator) override
        {
            auto query = QueryFor(lists, BluePartitionQueryKind::SweptBox);
            for (int i = 0; i < 3; ++i)
            {
                const double sign = i == 1 ? -1.0 : 1.0;
                query.start[i] = Float(sign * ray.m_Start[i]);
                query.delta[i] = Float(sign * ray.m_Delta[i]);
                query.extents[i] = ray.m_IsRay ? 0.0f : ray.m_Extents[i];
            }
            Enumerate(query, iterator);
        }
        void SuppressLists(SpatialPartitionListMask_t lists, bool suppress) override
        {
            Check(); uint32_t previous = 0;
            Require(Core().Suppress(m_native, static_cast<uint32_t>(lists), suppress ? 1u : 0u, &previous), "Suppress partition lists");
        }
        SpatialPartitionListMask_t GetSuppressedLists() override
        {
            Check(); BluePartitionStats stats{}; stats.size = sizeof(stats);
            Require(Core().GetStats(m_native, &stats), "Read partition statistics");
            return SourceMask(stats.suppressedLists);
        }
        void ReportStats(const char* filename) override
        {
            Check(); BluePartitionStats stats{}; stats.size = sizeof(stats);
            Require(Core().GetStats(m_native, &stats), "Read partition statistics");
            char text[512]{};
            std::snprintf(text, sizeof(text), "SpatialPartition: active=%llu bounded=%llu hidden=%llu nativeQueries=%llu suppressed=0x%X",
                static_cast<unsigned long long>(stats.objects), static_cast<unsigned long long>(stats.boundedObjects),
                static_cast<unsigned long long>(stats.hiddenObjects), static_cast<unsigned long long>(stats.queryRequests), stats.suppressedLists);
            BlueTier0Binding::Get().WriteText(BlueTier0LogLevel::Info, "SpatialPartition", text);
            if (filename && *filename) Require(Core().WriteStats(m_native, filename), "Write partition statistics");
        }
        // SDK 调试绘制尚未接入 Blue 渲染器，保持明确失败，不假装已经绘制。
        // Debug drawing remains unavailable until the render API is connected.
        void RenderAllObjectsInTree(float) override { DebugUnavailable(); }
        void RenderObjectsInPlayerLeafs(const Vector&, const Vector&, float) override { DebugUnavailable(); }
        void RenderLeafsForRayTraceStart(float) override { DebugUnavailable(); }
        void RenderLeafsForRayTraceEnd() override { DebugUnavailable(); }
        void RenderLeafsForHullTraceStart(float) override { DebugUnavailable(); }
        void RenderLeafsForHullTraceEnd() override { DebugUnavailable(); }
        void RenderLeafsForBoxStart(float) override { DebugUnavailable(); }
        void RenderLeafsForBoxEnd() override { DebugUnavailable(); }
        void RenderLeafsForSphereStart(float) override { DebugUnavailable(); }
        void RenderLeafsForSphereEnd() override { DebugUnavailable(); }
        void RenderObjectsInBox(const Vector&, const Vector&, float) override { DebugUnavailable(); }
        void RenderObjectsInSphere(const Vector&, float, float) override { DebugUnavailable(); }
        void RenderObjectsAlongRay(const Ray_t&, float) override { DebugUnavailable(); }
        bool HasActiveQueries() const { Check(); return m_depth != 0; }
    private:
        void Check() const
        {
            if (std::this_thread::get_id() != m_owner)
                BlueTier0Binding::Fail("Source spatial adapter called from the wrong thread.");
        }
        Slot& Get(SpatialPartitionHandle_t handle)
        {
            if (handle == PARTITION_INVALID_HANDLE || handle >= m_slots.size() || !m_slots[handle].entity)
                BlueTier0Binding::Fail("Invalid SDK spatial partition handle.");
            return m_slots[handle];
        }
        void Change(SpatialPartitionHandle_t handle, uint32_t remove, uint32_t add)
        { Check(); Require(Core().ChangeLists(m_native, Get(handle).object, remove, add), "Change partition lists"); }
        static BluePartitionQuery QueryFor(SpatialPartitionListMask_t lists, BluePartitionQueryKind kind)
        { BluePartitionQuery query{}; query.size = sizeof(query); query.kind = kind; query.lists = static_cast<uint32_t>(lists); return query; }
        void Install(IPartitionQueryCallback* callback, bool legacy)
        {
            Check(); if (!callback) BlueTier0Binding::Fail("Null SDK partition callback.");
            for (const auto& current : m_callbacks) if (current.object == callback) return;
            if (m_nextCallback == UINT64_MAX) BlueTier0Binding::Fail("SDK callback IDs exhausted.");
            m_callbacks.push_back({callback, ++m_nextCallback, legacy});
        }
        bool Registered(const Callback& candidate) const
        {
            return std::any_of(m_callbacks.begin(), m_callbacks.end(), [&](const Callback& c)
                { return c.object == candidate.object && c.id == candidate.id; });
        }
        bool Active(uint64_t id) const
        { return std::find(m_active.begin(), m_active.end(), id) != m_active.end(); }
        void Invoke(const Callback& callback, SpatialPartitionListMask_t lists, bool post)
        {
            if (!Registered(callback) || Active(callback.id)) return;
            m_active.push_back(callback.id);
            struct Finish { std::vector<uint64_t>& active; ~Finish() { active.pop_back(); } } finish{m_active};
            if (post) { if (!callback.legacy) callback.object->OnPostQuery(lists); }
            else if (callback.legacy) callback.object->OnPreQuery_V1();
            else callback.object->OnPreQuery(lists);
        }
        void Enumerate(const BluePartitionQuery& query, IPartitionEnumerator* iterator)
        {
            Check(); if (!iterator) BlueTier0Binding::Fail("Null SDK partition iterator.");
            struct Finish { size_t& depth; ~Finish() { --depth; } } finish{m_depth}; ++m_depth;
            const auto callbacks = m_callbacks;
            std::vector<Callback> notified;
            const auto lists = SourceMask(query.lists);
            for (const auto& callback : callbacks)
                if (Registered(callback) && !Active(callback.id))
                { notified.push_back(callback); Invoke(callback, lists, false); }
            uint32_t count = 0;
            Require(Core().Query(m_native, &query, nullptr, 0, &count), "Count native query results");
            std::vector<BluePartitionRecord> candidates(count);
            if (count) Require(Core().Query(m_native, &query, candidates.data(), count, &count), "Read native query results");
            candidates.resize(count);
            for (const auto& candidate : candidates)
            {
                if (candidate.userId >= m_slots.size()) BlueTier0Binding::Fail("Unmapped native partition identity.");
                const auto handle = static_cast<SpatialPartitionHandle_t>(candidate.userId);
                if (!m_slots[handle].entity || m_slots[handle].object != candidate.object) continue;
                BluePartitionRecord current{}; uint32_t matches = 0;
                const auto status = Core().MatchObject(m_native, candidate.object, &query, &current, &matches);
                if (status == Result::InvalidHandle) continue;
                Require(status, "Revalidate partition candidate");
                if (!matches) continue;
                if (current.userId != candidate.userId) BlueTier0Binding::Fail("Native partition identity changed unexpectedly.");
                // 几何复查由 Core 完成；此处只恢复 SDK 对象并执行它的枚举回调。
                // Core rechecks geometry; Bridge only restores the SDK callback object.
                if (iterator->EnumElement(m_slots[handle].entity) != ITERATION_CONTINUE) break;
            }
            for (const auto& callback : notified) Invoke(callback, lists, true);
        }
        [[noreturn]] void DebugUnavailable() const
        { Check(); BlueTier0Binding::Fail("Partition debug drawing is not connected to the Blue renderer."); }
        std::thread::id m_owner = std::this_thread::get_id();
        BluePartitionHandle m_native = 0;
        std::vector<Slot> m_slots;
        std::vector<SpatialPartitionHandle_t> m_free;
        std::unordered_map<int, Hidden> m_hidden;
        int m_nextHidden = 0;
        std::vector<Callback> m_callbacks;
        std::vector<uint64_t> m_active;
        uint64_t m_nextCallback = 0;
        size_t m_depth = 0;
    };
    static_assert(!std::is_abstract<SpatialPartition>::value, "Implement the complete Source spatial ABI.");
    std::unique_ptr<SpatialPartition> g_partition;
    std::unordered_map<ISpatialPartition*, std::unique_ptr<SpatialPartition>> g_custom;
}

bool BlueBridge_InitializeSpatialPartition()
{
    if (g_partition) return true;
    try
    {
        auto partition = std::make_unique<SpatialPartition>();
        if (BlueBridge_RegisterSourceTestInterface(INTERFACEVERSION_SPATIALPARTITION, partition.get()) != 1u) return false;
        g_partition = std::move(partition);
        BlueTier0Binding::Get().WriteText(BlueTier0LogLevel::Info, "SpatialPartition",
            "SpatialPartition001 registered; storage and geometry queries use Engine native API v2.");
        return true;
    }
    catch (...) { BlueTier0Binding::Fail("Unable to initialize the Source spatial adapter."); }
}
ISpatialPartition* BlueBridge_CreateSpatialPartition(const Vector& mins, const Vector& maxs)
{
    if (!g_partition) BlueTier0Binding::Fail("Initialize the spatial adapter first.");
    g_partition->HasActiveQueries(); Bounds(mins, maxs);
    // Native linear indexes need no root-box accelerator. Preserve independent SDK identity.
    auto object = std::make_unique<SpatialPartition>();
    ISpatialPartition* result = object.get(); g_custom.emplace(result, std::move(object)); return result;
}
void BlueBridge_DestroySpatialPartition(ISpatialPartition* object)
{
    if (!object) return;
    if (!g_partition) BlueTier0Binding::Fail("The spatial adapter is not initialized.");
    g_partition->HasActiveQueries();
    auto entry = g_custom.find(object);
    if (entry == g_custom.end()) BlueTier0Binding::Fail("Cannot destroy the global or a foreign SDK partition.");
    if (entry->second->HasActiveQueries()) BlueTier0Binding::Fail("Cannot destroy a partition during SDK callbacks.");
    g_custom.erase(entry);
}
void BlueBridge_ShutdownSpatialPartition()
{
    if (!g_partition) return;
    if (g_partition->HasActiveQueries()) BlueTier0Binding::Fail("Cannot shut down a partition during SDK callbacks.");
    for (const auto& object : g_custom)
        if (object.second->HasActiveQueries()) BlueTier0Binding::Fail("A custom partition still has active SDK callbacks.");
    g_custom.clear();
    BlueBridge_UnregisterSourceTestInterface(INTERFACEVERSION_SPATIALPARTITION, g_partition.get());
    g_partition.reset();
}
