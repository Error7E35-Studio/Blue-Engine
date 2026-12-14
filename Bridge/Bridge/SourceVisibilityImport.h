// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once

// BSP 解码和 SDK 坐标转换留在 Bridge，运行时查询由 Engine 负责。
// Decode Source data here; Engine owns the published world and all queries.
#include "BlueWorldServiceBinding.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <stdexcept>
#include <vector>
#include <utility>

namespace BlueSource
{
    class SourceVisibilityImport final
    {
        struct Plane
        {
            double normal[3]{};
            double distance = 0.0;
        };

        struct Node
        {
            uint32_t plane = 0;
            int32_t children[2]{};
        };

        struct Leaf
        {
            int cluster = -1;
            int area = 0;
            float mins[3]{};
            float maxs[3]{};
        };

        struct Area
        {
            uint32_t first = 0;
            uint32_t count = 0;
        };

        struct Portal
        {
            uint16_t key = 0;
            uint16_t otherArea = 0;
            uint32_t plane = 0;
        };

        struct Lump
        {
            const uint8_t* bytes = nullptr;
            size_t size = 0;
            uint32_t version = 0;
        };


    public:
        BlueVisibilityHandle Create(const std::vector<uint8_t>& bsp,
            uint32_t& clusters, uint32_t& areas, bool audible = false)
        {
            Parse(bsp, audible);
            std::vector<BlueVisibilityPlane> planes(m_planes.size());
            for (size_t i = 0; i < planes.size(); ++i)
            {
                for (int axis = 0; axis < 3; ++axis)
                    planes[i].normal[axis] = static_cast<float>(
                        m_planes[i].normal[axis] * (axis == 1 ? -1.0 : 1.0));
                planes[i].distance = static_cast<float>(m_planes[i].distance);
            }
            std::vector<BlueVisibilityNode> nodes(m_nodes.size());
            for (size_t i = 0; i < nodes.size(); ++i)
            {
                nodes[i].plane = m_nodes[i].plane;
                nodes[i].children[0] = m_nodes[i].children[0];
                nodes[i].children[1] = m_nodes[i].children[1];
            }
            std::vector<BlueVisibilityLeaf> leaves(m_leaves.size());
            for (size_t i = 0; i < leaves.size(); ++i)
            {
                leaves[i].cluster = m_leaves[i].cluster;
                leaves[i].area = static_cast<uint32_t>(m_leaves[i].area);
                leaves[i].bounds.size = sizeof(BlueEntityBounds);
                for (int axis = 0; axis < 3; ++axis)
                {
                    leaves[i].bounds.mins[axis] = axis == 1
                        ? -m_leaves[i].maxs[axis] : m_leaves[i].mins[axis];
                    leaves[i].bounds.maxs[axis] = axis == 1
                        ? -m_leaves[i].mins[axis] : m_leaves[i].maxs[axis];
                }
            }
            std::vector<BlueVisibilityPortal> portals;
            for (size_t area = 0; area < m_areas.size(); ++area)
            {
                const auto& range = m_areas[area];
                for (uint32_t i = 0; i < range.count; ++i)
                {
                    const auto& p = m_portals[range.first + i];
                    // BSP 两侧均有记录；保留全部边，同 key 的状态由 Core 统一管理。
                    // Core synchronizes all edges sharing a portal key.
                    portals.push_back({p.key, static_cast<uint32_t>(area),
                        p.otherArea, p.plane, 1u});
                }
            }
            const size_t rowBytes = (m_clusterCount + 7) / 8;
            Require(rowBytes == 0 || m_clusterCount <=
                (std::numeric_limits<size_t>::max)() / rowBytes,
                "Decoded BSP visibility is too large.");
            // 防止压缩输入引发不受控的展开分配；失败时保留旧关卡。
            // Bound decompression memory and preserve the previous level on failure.
            Require(rowBytes * m_clusterCount <= 512ull * 1024 * 1024,
                "Decoded BSP visibility exceeds the 512 MiB import limit.");
            std::vector<uint8_t> rows;
            if (!m_vis.empty())
            {
                rows.resize(rowBytes * m_clusterCount);
                std::vector<uint8_t> row;
                for (size_t i = 0; i < m_clusterCount; ++i)
                {
                    Row(static_cast<int>(i), row);
                    if (rowBytes) std::memcpy(rows.data() + i * rowBytes, row.data(), rowBytes);
                }
            }
            BlueVisibilityWorldData data{};
            data.size = sizeof(data);
            data.planes = planes.data(); data.planeCount = static_cast<uint32_t>(planes.size());
            data.nodes = nodes.data(); data.nodeCount = static_cast<uint32_t>(nodes.size());
            data.leaves = leaves.data(); data.leafCount = static_cast<uint32_t>(leaves.size());
            data.root = m_headNode;
            data.clusterCount = static_cast<uint32_t>(m_clusterCount);
            data.areaCount = static_cast<uint32_t>(m_areas.size());
            data.portals = portals.data(); data.portalCount = static_cast<uint32_t>(portals.size());
            data.visibility = rows.empty() ? nullptr : rows.data();
            data.visibilityBytes = rows.size();
            BlueVisibilityHandle handle = 0;
            Require(BlueWorldServiceBinding::Visibility().Create(&data, &handle) == BlueEntityResult::Ok,
                "Engine rejected decoded visibility data.");
            clusters = data.clusterCount;
            areas = data.areaCount;
            return handle;
        }

    private:
        static void Require(bool condition, const char* message)
        {
            if (!condition)
                throw std::runtime_error(message);
        }

        static uint16_t U16(const uint8_t* bytes)
        {
            return static_cast<uint16_t>(bytes[0] | (static_cast<uint16_t>(bytes[1]) << 8));
        }

        static int16_t I16(const uint8_t* bytes)
        {
            const uint16_t bits = U16(bytes);
            int16_t value;
            std::memcpy(&value, &bits, sizeof(value));
            return value;
        }

        static uint32_t U32(const uint8_t* bytes)
        {
            return static_cast<uint32_t>(bytes[0]) |
                (static_cast<uint32_t>(bytes[1]) << 8) |
                (static_cast<uint32_t>(bytes[2]) << 16) |
                (static_cast<uint32_t>(bytes[3]) << 24);
        }

        static int32_t I32(const uint8_t* bytes)
        {
            const uint32_t bits = U32(bytes);
            int32_t value;
            std::memcpy(&value, &bits, sizeof(value));
            return value;
        }

        static float F32(const uint8_t* bytes)
        {
            const uint32_t bits = U32(bytes);
            float value;
            std::memcpy(&value, &bits, sizeof(value));
            return value;
        }

        static Lump ReadLump(const std::vector<uint8_t>& bsp, int index, size_t stride)
        {
            const uint8_t* entry = bsp.data() + 8 + index * 16;
            const int32_t offset = I32(entry);
            const int32_t length = I32(entry + 4);
            Require(offset >= 0 && length >= 0, "Negative visibility lump range.");
            Require(static_cast<uint64_t>(offset) + static_cast<uint64_t>(length) <= bsp.size(),
                "Visibility lump exceeds BSP length.");
            Require(length == 0 || offset >= 1036, "Visibility lump overlaps BSP header.");
            Require(U32(entry + 12) == 0, "Compressed BSP visibility metadata is not supported.");
            Require(stride == 0 || static_cast<size_t>(length) % stride == 0,
                "Invalid visibility metadata record size.");
            return Lump{ bsp.data() + offset, static_cast<size_t>(length), U32(entry + 8) };
        }

        bool ValidChild(int32_t child) const
        {
            return child >= 0
                ? static_cast<size_t>(child) < m_nodes.size()
                : static_cast<uint64_t>(-static_cast<int64_t>(child) - 1) < m_leaves.size();
        }

        bool ValidArea(int area) const
        {
            return area >= 0 && static_cast<size_t>(area) < m_areas.size();
        }

        void Row(int cluster, std::vector<uint8_t>& output) const
        {
            Require(cluster >= -1 &&
                (cluster == -1 || static_cast<size_t>(cluster) < m_clusterCount),
                "PVS cluster index out of range.");
            const size_t bytes = (m_clusterCount + 7) / 8;
            output.assign(bytes, 0);

            if (cluster == -1 || m_vis.empty())
            {
                std::fill(output.begin(), output.end(), 0xFF);
                return;
            }
            Require(cluster >= 0 && static_cast<size_t>(cluster) < m_offsets.size(),
                "PVS cluster index out of range.");
            const int32_t offset = m_offsets[static_cast<size_t>(cluster)];
            if (offset == -1)
            {
                std::fill(output.begin(), output.end(), 0xFF);
                return;
            }

            size_t cursor = static_cast<size_t>(offset);
            size_t written = 0;
            while (written < bytes)
            {
                Require(cursor < m_vis.size(), "Truncated BSP PVS row.");
                const uint8_t value = m_vis[cursor++];
                if (value != 0)
                {
                    output[written++] = value;
                }
                else
                {
                    Require(cursor < m_vis.size(), "Truncated BSP PVS zero run.");
                    const size_t count = m_vis[cursor++];
                    Require(count != 0 && count <= bytes - written, "Invalid BSP PVS zero run.");
                    written += count;
                }
            }
        }

        void Parse(const std::vector<uint8_t>& bsp, bool audible)
        {
            m_vis.clear(); m_offsets.clear();
            Require(bsp.size() >= 1036 && std::memcmp(bsp.data(), "VBSP", 4) == 0,
                "Missing or invalid BSP header for visibility.");
            Require(U32(bsp.data() + 4) == 20, "Visibility loader requires BSP version 20.");

            const Lump planes = ReadLump(bsp, 1, 20);
            const Lump vis = ReadLump(bsp, 4, 0);
            const Lump nodes = ReadLump(bsp, 5, 32);
            const Lump leaves = ReadLump(bsp, 10, 0);
            const Lump models = ReadLump(bsp, 14, 48);
            const Lump areas = ReadLump(bsp, 20, 8);
            const Lump portals = ReadLump(bsp, 21, 12);
            const Lump portalVertices = ReadLump(bsp, 41, 12);

            Require(leaves.version <= 1, "Unsupported visibility leaf version.");
            const size_t leafStride = leaves.version == 0 ? 56u : 32u;
            Require(leaves.size != 0 && leaves.size % leafStride == 0,
                "Invalid visibility leaf records.");
            Require(models.size >= 48 && areas.size >= 8,
                "BSP world model or area metadata is missing.");

            m_planes.resize(planes.size / 20);
            for (size_t i = 0; i < m_planes.size(); ++i)
            {
                const uint8_t* source = planes.bytes + i * 20;
                Plane& plane = m_planes[i];
                double lengthSquared = 0.0;
                for (int axis = 0; axis < 3; ++axis)
                {
                    plane.normal[axis] = F32(source + axis * 4);
                    Require(std::isfinite(plane.normal[axis]), "Non-finite BSP plane normal.");
                    lengthSquared += plane.normal[axis] * plane.normal[axis];
                }
                plane.distance = F32(source + 12);
                Require(std::isfinite(plane.distance) && lengthSquared > 1e-24,
                    "Invalid BSP visibility plane.");
            }

            m_areas.resize(areas.size / 8);
            m_portals.resize(portals.size / 12);
            m_leaves.resize(leaves.size / leafStride);
            int largestCluster = -1;
            for (size_t i = 0; i < m_leaves.size(); ++i)
            {
                const uint8_t* source = leaves.bytes + i * leafStride;
                Leaf& leaf = m_leaves[i];
                leaf.cluster = I16(source + 4);
                leaf.area = U16(source + 6) & 0x1FF;
                Require(leaf.cluster >= -1 && ValidArea(leaf.area), "Invalid BSP leaf cluster/area.");
                largestCluster = (std::max)(largestCluster, leaf.cluster);
                for (int axis = 0; axis < 3; ++axis)
                {
                    leaf.mins[axis] = static_cast<float>(I16(source + 8 + axis * 2));
                    leaf.maxs[axis] = static_cast<float>(I16(source + 14 + axis * 2));
                    Require(leaf.mins[axis] <= leaf.maxs[axis], "Reversed BSP leaf bounds.");
                }
            }

            m_nodes.resize(nodes.size / 32);
            std::vector<unsigned char> parents(m_nodes.size(), 0);
            for (size_t i = 0; i < m_nodes.size(); ++i)
            {
                const uint8_t* source = nodes.bytes + i * 32;
                Node& node = m_nodes[i];
                const int32_t plane = I32(source);
                Require(plane >= 0 && static_cast<size_t>(plane) < m_planes.size(),
                    "BSP node references invalid plane.");
                node.plane = static_cast<uint32_t>(plane);
                node.children[0] = I32(source + 4);
                node.children[1] = I32(source + 8);
                Require(ValidChild(node.children[0]) && ValidChild(node.children[1]),
                    "BSP node references invalid child.");
                for (int side = 0; side < 2; ++side)
                {
                    const int32_t child = node.children[side];
                    if (child >= 0)
                    {
                        unsigned char& count = parents[static_cast<size_t>(child)];
                        Require(count == 0, "BSP visibility node has multiple parents.");
                        count = 1;
                    }
                }
            }
            m_headNode = I32(models.bytes + 36);
            Require(ValidChild(m_headNode), "Invalid BSP world head node.");

            // 检查所有节点的环，后续遍历不依赖递归调用栈。
            // Validate cycles using an explicit stack.
            std::vector<unsigned char> colors(m_nodes.size(), 0);
            for (size_t root = 0; root < m_nodes.size(); ++root)
            {
                std::vector<std::pair<size_t, bool>> pending{ { root, false } };
                while (!pending.empty())
                {
                    const auto item = pending.back();
                    pending.pop_back();
                    if (item.second)
                    {
                        colors[item.first] = 2;
                        continue;
                    }
                    if (colors[item.first] == 2)
                        continue;
                    Require(colors[item.first] == 0, "Cycle in BSP visibility tree.");
                    colors[item.first] = 1;
                    pending.emplace_back(item.first, true);
                    for (int axis = 0; axis < 2; ++axis)
                    {
                        const int32_t child = m_nodes[item.first].children[axis];
                        if (child >= 0)
                            pending.emplace_back(static_cast<size_t>(child), false);
                    }
                }
            }

            size_t clusterCount = static_cast<size_t>(largestCluster + 1);
            if (vis.size != 0)
            {
                Require(vis.size >= 4, "Truncated BSP visibility header.");
                const int32_t count = I32(vis.bytes);
                Require(count >= 0 && static_cast<size_t>(count) <= m_leaves.size() &&
                    static_cast<size_t>(count) >= clusterCount,
                    "Invalid BSP visibility cluster count.");
                clusterCount = static_cast<size_t>(count);
                const uint64_t headerSize = 4u + static_cast<uint64_t>(count) * 8u;
                Require(headerSize <= vis.size, "Truncated BSP visibility offset table.");
                m_vis.assign(vis.bytes, vis.bytes + vis.size);
                m_offsets.resize(clusterCount);
                for (size_t i = 0; i < clusterCount; ++i)
                {
                    for (int kind = 0; kind < 2; ++kind)
                    {
                        const int32_t offset = I32(vis.bytes + 4 + i * 8 + kind * 4);
                        Require(offset == -1 || (offset >= 0 &&
                            static_cast<uint64_t>(offset) >= headerSize &&
                            static_cast<size_t>(offset) < vis.size),
                            "Invalid BSP PVS/PAS row offset.");
                        if (kind == (audible ? 1 : 0))
                            m_offsets[i] = offset;
                    }
                }
            }

            m_clusterCount = clusterCount;

            for (size_t i = 0; i < m_areas.size(); ++i)
            {
                const int32_t count = I32(areas.bytes + i * 8);
                const int32_t first = I32(areas.bytes + i * 8 + 4);
                Require(count >= 0 && first >= 0 &&
                    static_cast<uint64_t>(first) + static_cast<uint64_t>(count) <= m_portals.size(),
                    "Invalid BSP area portal range.");
                m_areas[i].count = static_cast<uint32_t>(count);
                m_areas[i].first = static_cast<uint32_t>(first);
            }
            for (size_t i = 0; i < m_portals.size(); ++i)
            {
                const uint8_t* source = portals.bytes + i * 12;
                Portal& portal = m_portals[i];
                portal.key = U16(source);
                portal.otherArea = U16(source + 2);
                const int32_t plane = I32(source + 8);
                Require(ValidArea(portal.otherArea) && plane >= 0 &&
                    static_cast<size_t>(plane) < m_planes.size(), "Invalid BSP area portal.");
                Require(static_cast<size_t>(U16(source + 4)) + U16(source + 6) <=
                    portalVertices.size / 12, "Invalid BSP portal vertex range.");
                portal.plane = static_cast<uint32_t>(plane);
                // Blue 初始策略：游戏实体设置状态前，门户保持打开。
                // Blue policy: portals start open until game entities set their state.

            }

            // 提前解码校验，避免损坏的行拖到 GameFrame 才暴露。
            // Validate rows during loading, not during GameFrame.
            std::vector<uint8_t> row;
            for (size_t i = 0; i < clusterCount; ++i)
                Row(static_cast<int>(i), row);
        }

        int32_t m_headNode = -1;
        std::vector<Plane> m_planes;
        std::vector<Node> m_nodes;
        std::vector<Leaf> m_leaves;
        std::vector<Area> m_areas;
        std::vector<Portal> m_portals;
        std::vector<uint8_t> m_vis;
        std::vector<int32_t> m_offsets;
        size_t m_clusterCount = 0;
    };
}
