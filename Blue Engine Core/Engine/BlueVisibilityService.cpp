// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#include "BlueVisibilityAPI.h"
#include "BlueWorldServicesInternal.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <memory>
#include <mutex>
#include <new>
#include <unordered_map>
#include <utility>
#include <vector>

namespace
{
    using Result = BlueEntityResult;
    struct InvalidData {};
    void Require(bool valid) { if (!valid) throw InvalidData{}; }
    bool PointValid(const float* point)
    { return point && std::isfinite(point[0]) && std::isfinite(point[1]) && std::isfinite(point[2]); }
    bool BoundsValid(const BlueEntityBounds* bounds)
    {
        if (!bounds || bounds->size != sizeof(*bounds)) return false;
        for (int axis = 0; axis < 3; ++axis)
            if (!std::isfinite(bounds->mins[axis]) || !std::isfinite(bounds->maxs[axis]) ||
                bounds->mins[axis] > bounds->maxs[axis]) return false;
        return true;
    }
    template<class T> std::vector<T> Copy(const T* data, uint32_t count)
    {
        Require(data || count == 0);
        return count ? std::vector<T>(data, data + count) : std::vector<T>{};
    }

    struct World
    {
        std::vector<BlueVisibilityPlane> planes;
        std::vector<BlueVisibilityNode> nodes;
        std::vector<BlueVisibilityLeaf> leaves;
        std::vector<BlueVisibilityPortal> portals;
        std::vector<BlueEntityBounds> clusterBounds;
        std::vector<std::vector<uint32_t>> areaPortals;
        std::unordered_map<uint32_t, bool> open;
        std::vector<uint8_t> rows;
        int32_t root = -1;
        uint32_t clusters = 0;
        uint32_t areas = 0;
        uint32_t rowBytes = 0;

        bool ChildValid(int32_t node) const
        {
            return node >= 0 ? static_cast<size_t>(node) < nodes.size() :
                static_cast<uint64_t>(-static_cast<int64_t>(node) - 1) < leaves.size();
        }
        void Load(const BlueVisibilityWorldData& input)
        {
            Require(input.size == sizeof(input) && input.leafCount && input.areaCount);
            Require(input.clusterCount <= static_cast<uint32_t>((std::numeric_limits<int32_t>::max)()));
            planes = Copy(input.planes, input.planeCount);
            nodes = Copy(input.nodes, input.nodeCount);
            leaves = Copy(input.leaves, input.leafCount);
            portals = Copy(input.portals, input.portalCount);
            clusters = input.clusterCount;
            areas = input.areaCount;
            root = input.root;
            rowBytes = static_cast<uint32_t>((static_cast<uint64_t>(clusters) + 7) / 8);
            const uint64_t total = static_cast<uint64_t>(rowBytes) * clusters;
            Require(total <= (std::numeric_limits<size_t>::max)());
            if (input.visibility)
            {
                Require(input.visibilityBytes == total);
                if (total) rows.assign(input.visibility, input.visibility + static_cast<size_t>(total));
            }
            else Require(input.visibilityBytes == 0);
            for (const auto& plane : planes)
            {
                Require(PointValid(plane.normal) && std::isfinite(plane.distance));
                const double length2 = static_cast<double>(plane.normal[0]) * plane.normal[0] +
                    static_cast<double>(plane.normal[1]) * plane.normal[1] +
                    static_cast<double>(plane.normal[2]) * plane.normal[2];
                Require(length2 > 0);
            }
            Require(ChildValid(root));
            std::vector<uint8_t> parents(nodes.size(), 0);
            for (const auto& node : nodes)
            {
                Require(node.plane < planes.size());
                for (int32_t child : node.children)
                {
                    Require(ChildValid(child));
                    if (child >= 0) Require(++parents[static_cast<size_t>(child)] == 1);
                }
            }
            // 显式栈校验整个节点森林，避免深树导致递归栈溢出。
            // Validate all trees iteratively, including unreachable node records.
            std::vector<uint8_t> color(nodes.size(), 0);
            for (size_t start = 0; start < nodes.size(); ++start)
            {
                if (color[start]) continue;
                std::vector<std::pair<size_t, bool>> pending{{start, false}};
                while (!pending.empty())
                {
                    const auto current = pending.back(); pending.pop_back();
                    if (current.second) { color[current.first] = 2; continue; }
                    Require(color[current.first] != 1);
                    if (color[current.first] == 2) continue;
                    color[current.first] = 1;
                    pending.push_back({current.first, true});
                    for (int32_t child : nodes[current.first].children)
                        if (child >= 0) pending.push_back({static_cast<size_t>(child), false});
                }
            }
            clusterBounds.resize(clusters);
            std::vector<uint8_t> seen(clusters, 0);
            for (auto& bounds : clusterBounds) bounds.size = sizeof(bounds);
            for (const auto& leaf : leaves)
            {
                Require(leaf.cluster >= -1 && (leaf.cluster < 0 || static_cast<uint32_t>(leaf.cluster) < clusters));
                Require(leaf.area < areas && BoundsValid(&leaf.bounds));
                if (leaf.cluster < 0) continue;
                const auto cluster = static_cast<uint32_t>(leaf.cluster);
                auto& bounds = clusterBounds[cluster];
                if (!seen[cluster]) { bounds = leaf.bounds; seen[cluster] = 1; }
                else for (int axis = 0; axis < 3; ++axis)
                {
                    bounds.mins[axis] = (std::min)(bounds.mins[axis], leaf.bounds.mins[axis]);
                    bounds.maxs[axis] = (std::max)(bounds.maxs[axis], leaf.bounds.maxs[axis]);
                }
            }
            areaPortals.resize(areas);
            for (uint32_t index = 0; index < input.portalCount; ++index)
            {
                const auto& portal = portals[index];
                Require(portal.areaA < areas && portal.areaB < areas && portal.plane < planes.size() && portal.open <= 1);
                const auto found = open.find(portal.key);
                Require(found == open.end() || found->second == (portal.open != 0));
                open[portal.key] = portal.open != 0;
                areaPortals[portal.areaA].push_back(index);
                if (portal.areaB != portal.areaA) areaPortals[portal.areaB].push_back(index);
            }
        }
        uint32_t PointLeaf(const float* point) const
        {
            int32_t node = root;
            while (node >= 0)
            {
                const auto& entry = nodes[static_cast<size_t>(node)];
                const auto& plane = planes[entry.plane];
                double distance = -static_cast<double>(plane.distance);
                for (int axis = 0; axis < 3; ++axis) distance += static_cast<double>(plane.normal[axis]) * point[axis];
                node = entry.children[distance < 0 ? 1 : 0];
            }
            return static_cast<uint32_t>(-static_cast<int64_t>(node) - 1);
        }
        void Range(const BlueVisibilityNode& node, const BlueEntityBounds& bounds, double& lower, double& upper) const
        {
            const auto& plane = planes[node.plane];
            lower = upper = -static_cast<double>(plane.distance);
            for (int axis = 0; axis < 3; ++axis)
            {
                const double normal = plane.normal[axis];
                lower += normal * (normal >= 0 ? bounds.mins[axis] : bounds.maxs[axis]);
                upper += normal * (normal >= 0 ? bounds.maxs[axis] : bounds.mins[axis]);
            }
        }
        template<class Visitor> void WalkBox(const BlueEntityBounds& bounds, const Visitor& visit) const
        {
            std::vector<int32_t> pending{root};
            while (!pending.empty())
            {
                const int32_t current = pending.back(); pending.pop_back();
                if (current < 0)
                {
                    if (!visit(static_cast<uint32_t>(-static_cast<int64_t>(current) - 1))) return;
                    continue;
                }
                const auto& node = nodes[static_cast<size_t>(current)];
                double lower, upper; Range(node, bounds, lower, upper);
                if (lower <= 0) pending.push_back(node.children[1]);
                if (upper >= 0) pending.push_back(node.children[0]);
            }
        }
        int32_t BoxHead(const BlueEntityBounds& bounds) const
        {
            int32_t current = root;
            while (current >= 0)
            {
                const auto& node = nodes[static_cast<size_t>(current)];
                double lower, upper; Range(node, bounds, lower, upper);
                if (lower > 0) current = node.children[0];
                else if (upper < 0) current = node.children[1];
                else break;
            }
            return current;
        }
        std::vector<uint8_t> Row(int32_t cluster) const
        {
            Require(cluster >= -1 && (cluster < 0 || static_cast<uint32_t>(cluster) < clusters));
            std::vector<uint8_t> result(rowBytes, 0xff);
            if (cluster >= 0 && !rows.empty())
                std::copy_n(rows.data() + static_cast<size_t>(cluster) * rowBytes, rowBytes, result.data());
            if (!result.empty() && (clusters & 7)) result.back() &= static_cast<uint8_t>((1u << (clusters & 7)) - 1);
            return result;
        }
        bool Visible(int32_t cluster, const uint8_t* pvs) const
        { return cluster >= 0 && (pvs[static_cast<uint32_t>(cluster) >> 3] & (1u << (cluster & 7))) != 0; }
        bool Buffer(const uint8_t* pvs, uint32_t bytes) const { return bytes >= rowBytes && (rowBytes == 0 || pvs); }
        std::vector<uint8_t> Connected(uint32_t area) const
        {
            std::vector<uint8_t> seen(areas, 0);
            std::vector<uint32_t> pending{area}; seen[area] = 1;
            while (!pending.empty())
            {
                const uint32_t current = pending.back(); pending.pop_back();
                for (uint32_t index : areaPortals[current])
                {
                    const auto& portal = portals[index];
                    if (!open.at(portal.key)) continue;
                    const uint32_t next = portal.areaA == current ? portal.areaB : portal.areaA;
                    if (!seen[next]) { seen[next] = 1; pending.push_back(next); }
                }
            }
            return seen;
        }
    };
    struct Storage
    {
        std::mutex mutex;
        uint64_t next = 1;
        std::unordered_map<uint64_t, std::unique_ptr<World>> worlds;
    };
    Storage& Store() { static Storage storage; return storage; }
    World* Find(uint64_t id)
    {
        const auto found = Store().worlds.find(id);
        return found == Store().worlds.end() ? nullptr : found->second.get();
    }
    template<class Function> Result Call(const Function& function) noexcept
    {
        try { std::lock_guard<std::mutex> lock(Store().mutex); return function(); }
        catch (const InvalidData&) { return Result::InvalidArgument; }
        catch (const std::bad_alloc&) { return Result::AllocationFailed; }
        catch (...) { return Result::InternalError; }
    }

    Result __cdecl Create(const BlueVisibilityWorldData* input, uint64_t* output)
    {
        if (!input || !output || input->size != sizeof(*input)) return Result::InvalidArgument;
        *output = 0;
        return Call([&]()
        {
            auto world = std::make_unique<World>(); world->Load(*input);
            if (!Store().next) return Result::InternalError;
            const uint64_t id = Store().next++;
            Store().worlds.emplace(id, std::move(world));
            *output = id; return Result::Ok;
        });
    }
    Result __cdecl Destroy(uint64_t id)
    { return Call([&]() { return Store().worlds.erase(id) ? Result::Ok : Result::InvalidHandle; }); }
    Result __cdecl GetPoint(uint64_t id, const float* point, int32_t* cluster, uint32_t* area)
    {
        if (!PointValid(point) || !cluster || !area) return Result::InvalidArgument;
        return Call([&]()
        {
            auto* world = Find(id); if (!world) return Result::InvalidHandle;
            const auto& leaf = world->leaves[world->PointLeaf(point)];
            *cluster = leaf.cluster; *area = leaf.area; return Result::Ok;
        });
    }
    Result __cdecl GetPVS(uint64_t id, int32_t cluster, uint8_t* output, uint32_t capacity, uint32_t* count)
    {
        if (!count || (capacity && !output)) return Result::InvalidArgument;
        *count = 0;
        return Call([&]()
        {
            auto* world = Find(id); if (!world) return Result::InvalidHandle;
            Require(cluster >= -1 && (cluster < 0 || static_cast<uint32_t>(cluster) < world->clusters));
            *count = world->rowBytes;
            if (!output && !capacity) return Result::Ok;
            if (capacity < world->rowBytes) return Result::BufferTooSmall;
            const auto row = world->Row(cluster);
            if (!row.empty()) std::memcpy(output, row.data(), row.size());
            return Result::Ok;
        });
    }
    Result __cdecl CheckPoint(uint64_t id, const float* point, const uint8_t* pvs, uint32_t bytes, uint32_t* visible)
    {
        if (!PointValid(point) || !visible) return Result::InvalidArgument;
        return Call([&]()
        {
            auto* world = Find(id); if (!world) return Result::InvalidHandle;
            Require(world->Buffer(pvs, bytes));
            *visible = world->Visible(world->leaves[world->PointLeaf(point)].cluster, pvs) ? 1u : 0u;
            return Result::Ok;
        });
    }
    Result __cdecl CheckBox(uint64_t id, const BlueEntityBounds* bounds, const uint8_t* pvs, uint32_t bytes, uint32_t* visible)
    {
        if (!BoundsValid(bounds) || !visible) return Result::InvalidArgument;
        return Call([&]()
        {
            auto* world = Find(id); if (!world) return Result::InvalidHandle;
            Require(world->Buffer(pvs, bytes));
            bool hit = false;
            world->WalkBox(*bounds, [&](uint32_t leaf)
            { hit = world->Visible(world->leaves[leaf].cluster, pvs); return !hit; });
            *visible = hit ? 1u : 0u; return Result::Ok;
        });
    }
    Result __cdecl CheckHeadnode(uint64_t id, int32_t head, const uint8_t* pvs, uint32_t bytes, uint32_t* visible)
    {
        if (!visible) return Result::InvalidArgument;
        return Call([&]()
        {
            auto* world = Find(id); if (!world) return Result::InvalidHandle;
            Require(world->Buffer(pvs, bytes) && world->ChildValid(head));
            std::vector<int32_t> pending{head}; bool hit = false;
            while (!pending.empty())
            {
                const int32_t current = pending.back(); pending.pop_back();
                if (current < 0)
                {
                    const uint32_t leaf = static_cast<uint32_t>(-static_cast<int64_t>(current) - 1);
                    if (world->Visible(world->leaves[leaf].cluster, pvs)) { hit = true; break; }
                }
                else
                {
                    const auto& node = world->nodes[static_cast<size_t>(current)];
                    pending.push_back(node.children[0]); pending.push_back(node.children[1]);
                }
            }
            *visible = hit ? 1u : 0u; return Result::Ok;
        });
    }
    Result __cdecl UnionBoxPVS(uint64_t id, const BlueEntityBounds* bounds, uint8_t* pvs, uint32_t bytes)
    {
        if (!BoundsValid(bounds)) return Result::InvalidArgument;
        return Call([&]()
        {
            auto* world = Find(id); if (!world) return Result::InvalidHandle;
            if (bytes < world->rowBytes) return Result::BufferTooSmall;
            Require(world->Buffer(pvs, bytes));
            std::vector<uint8_t> pending(world->rowBytes, 0);
            if (!pending.empty()) std::memcpy(pending.data(), pvs, pending.size());
            std::vector<uint8_t> seen(world->clusters, 0);
            world->WalkBox(*bounds, [&](uint32_t index)
            {
                const int32_t cluster = world->leaves[index].cluster;
                if (cluster < 0 || seen[static_cast<uint32_t>(cluster)]) return true;
                seen[static_cast<uint32_t>(cluster)] = 1;
                const auto row = world->Row(cluster);
                for (size_t i = 0; i < row.size(); ++i) pending[i] |= row[i];
                return true;
            });
            if (!pending.empty()) std::memcpy(pvs, pending.data(), pending.size());
            return Result::Ok;
        });
    }
    Result __cdecl GetBoxInfo(uint64_t id, const BlueEntityBounds* bounds, BlueVisibilityBoxInfo* info,
        uint32_t* clusters, uint32_t clusterCapacity, uint32_t* areas, uint32_t areaCapacity)
    {
        if (!BoundsValid(bounds) || !info || info->size != sizeof(*info) ||
            (clusterCapacity && !clusters) || (areaCapacity && !areas)) return Result::InvalidArgument;
        return Call([&]()
        {
            auto* world = Find(id); if (!world) return Result::InvalidHandle;
            std::vector<uint8_t> foundClusters(world->clusters, 0), foundAreas(world->areas, 0);
            world->WalkBox(*bounds, [&](uint32_t index)
            {
                const auto& leaf = world->leaves[index];
                if (leaf.cluster >= 0)
                { foundClusters[static_cast<uint32_t>(leaf.cluster)] = 1; foundAreas[leaf.area] = 1; }
                return true;
            });
            std::vector<uint32_t> clusterList, areaList;
            for (uint32_t i = 0; i < world->clusters; ++i) if (foundClusters[i]) clusterList.push_back(i);
            for (uint32_t i = 0; i < world->areas; ++i) if (foundAreas[i]) areaList.push_back(i);
            BlueVisibilityBoxInfo result{}; result.size = sizeof(result);
            result.headNode = world->BoxHead(*bounds);
            result.clusterCount = static_cast<uint32_t>(clusterList.size());
            result.areaCount = static_cast<uint32_t>(areaList.size());
            for (int axis = 0; axis < 3; ++axis)
                result.center[axis] = static_cast<float>((static_cast<double>(bounds->mins[axis]) + bounds->maxs[axis]) * 0.5);
            *info = result;
            if ((clusters && clusterCapacity < clusterList.size()) || (areas && areaCapacity < areaList.size()))
                return Result::BufferTooSmall;
            if (clusters && !clusterList.empty()) std::copy(clusterList.begin(), clusterList.end(), clusters);
            if (areas && !areaList.empty()) std::copy(areaList.begin(), areaList.end(), areas);
            return Result::Ok;
        });
    }
    Result __cdecl SetPortals(uint64_t id, const uint32_t* keys, const uint32_t* states, uint32_t count)
    {
        if (count && (!keys || !states)) return Result::InvalidArgument;
        return Call([&]()
        {
            auto* world = Find(id); if (!world) return Result::InvalidHandle;
            for (uint32_t i = 0; i < count; ++i)
                Require(states[i] <= 1 && world->open.find(keys[i]) != world->open.end());
            for (uint32_t i = 0; i < count; ++i) world->open.at(keys[i]) = states[i] != 0;
            return Result::Ok;
        });
    }
    Result __cdecl AreasConnected(uint64_t id, uint32_t first, uint32_t second, uint32_t* connected)
    {
        if (!connected) return Result::InvalidArgument;
        return Call([&]()
        {
            auto* world = Find(id); if (!world) return Result::InvalidHandle;
            Require(first < world->areas && second < world->areas);
            *connected = world->Connected(first)[second] ? 1u : 0u; return Result::Ok;
        });
    }
    Result __cdecl GetAreaBits(uint64_t id, uint32_t area, uint8_t* output, uint32_t capacity, uint32_t* count)
    {
        if (!count || (capacity && !output)) return Result::InvalidArgument;
        *count = 0;
        return Call([&]()
        {
            auto* world = Find(id); if (!world) return Result::InvalidHandle;
            Require(area < world->areas);
            *count = static_cast<uint32_t>((static_cast<uint64_t>(world->areas) + 7) / 8);
            if (!output && !capacity) return Result::Ok;
            if (capacity < *count) return Result::BufferTooSmall;
            const auto connected = world->Connected(area);
            std::vector<uint8_t> bits(*count, 0);
            for (uint32_t i = 0; i < world->areas; ++i) if (connected[i]) bits[i >> 3] |= static_cast<uint8_t>(1u << (i & 7));
            std::memcpy(output, bits.data(), bits.size()); return Result::Ok;
        });
    }
    Result __cdecl GetPortalPlane(uint64_t id, uint32_t key, uint32_t area, BlueVisibilityPlane* output)
    {
        if (!output) return Result::InvalidArgument;
        return Call([&]()
        {
            auto* world = Find(id); if (!world) return Result::InvalidHandle;
            Require(area < world->areas);
            for (uint32_t index : world->areaPortals[area])
            {
                const auto& portal = world->portals[index];
                if (portal.key != key) continue;
                const auto& plane = world->planes[portal.plane];
                double length = 0;
                for (float normal : plane.normal) length += static_cast<double>(normal) * normal;
                length = std::sqrt(length);
                const double factor = (area == portal.areaA ? 1.0 : -1.0) / length;
                const double distance = plane.distance * factor;
                Require(std::isfinite(distance) && std::fabs(distance) <= (std::numeric_limits<float>::max)());
                BlueVisibilityPlane result{};
                for (int axis = 0; axis < 3; ++axis) result.normal[axis] = static_cast<float>(plane.normal[axis] * factor);
                result.distance = static_cast<float>(distance); *output = result; return Result::Ok;
            }
            return Result::InvalidArgument;
        });
    }
    Result __cdecl GetClusterBounds(uint64_t id, BlueEntityBounds* output, uint32_t capacity, uint32_t* count)
    {
        if (!count || (capacity && !output)) return Result::InvalidArgument;
        *count = 0;
        return Call([&]()
        {
            auto* world = Find(id); if (!world) return Result::InvalidHandle;
            *count = world->clusters;
            if (!output && !capacity) return Result::Ok;
            if (capacity < world->clusters) return Result::BufferTooSmall;
            if (!world->clusterBounds.empty()) std::copy(world->clusterBounds.begin(), world->clusterBounds.end(), output);
            return Result::Ok;
        });
    }
    const BlueVisibilityAPI kAPI{sizeof(BlueVisibilityAPI), 1u, &Create, &Destroy, &GetPoint,
        &GetPVS, &CheckPoint, &CheckBox, &CheckHeadnode, &UnionBoxPVS, &GetBoxInfo,
        &SetPortals, &AreasConnected, &GetAreaBits, &GetPortalPlane, &GetClusterBounds};
}

BLUE_WORLD_SERVICE_EXPORT const BlueVisibilityAPI* __cdecl BlueEngine_GetVisibilityAPI(uint32_t version, uint32_t size)
{ return version == kAPI.version && size == kAPI.size ? &kAPI : nullptr; }

void BlueResetVisibilityWorlds()
{
    std::lock_guard<std::mutex> lock(Store().mutex);
    Store().worlds.clear();
}
