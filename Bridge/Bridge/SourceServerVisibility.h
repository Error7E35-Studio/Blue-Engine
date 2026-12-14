// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once

// Source ABI 适配：只拥有 Core 句柄并转换参数，不维护运行时可见性副本。
// Source ABI adapter: retain a Core handle and convert arguments/results only.
#include "eiface.h"
#include "SourceVisibilityImport.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <stdexcept>
#include <string>
#include <vector>

namespace BlueSource
{
    class ServerVisibility final
    {
    public:
        ServerVisibility() = default;
        ServerVisibility(const ServerVisibility&) = delete;
        ServerVisibility& operator=(const ServerVisibility&) = delete;

        ~ServerVisibility()
        {
            if (m_pasWorld)
            {
                const auto result = API().Destroy(m_pasWorld);
                if (result != BlueEntityResult::Ok && result != BlueEntityResult::InvalidHandle)
                    BlueTier0Binding::Fail("Failed to release Engine audibility context.");
            }
            if (!m_world) return;
            const auto result = API().Destroy(m_world);
            // Engine 关机可先清空世界；已经失效的句柄无需再次释放。
            // Engine shutdown may already have released this context.
            if (result != BlueEntityResult::Ok && result != BlueEntityResult::InvalidHandle)
                BlueTier0Binding::Fail("Failed to release Engine visibility context.");
        }

        bool Load(const std::vector<uint8_t>& bsp, std::string& error)
        {
            try
            {
                SourceVisibilityImport importer;
                uint32_t clusters = 0, areas = 0;
                const auto pending = importer.Create(bsp, clusters, areas);
                BlueVisibilityHandle audible = 0;
                try { audible = importer.Create(bsp, clusters, areas, true); }
                catch (...) { API().Destroy(pending); throw; }
                // 先构建成功再替换；坏地图不会破坏旧世界或门户状态。
                // Publish only after successful decoding and Core validation.
                if (m_world)
                {
                    const auto status = API().Destroy(m_world);
                    if (status != BlueEntityResult::Ok && status != BlueEntityResult::InvalidHandle)
                    {
                        API().Destroy(pending); API().Destroy(audible);
                        throw std::runtime_error("Cannot replace Engine visibility context.");
                    }
                }
                if (m_pasWorld)
                {
                    const auto r = API().Destroy(m_pasWorld);
                    if (r != BlueEntityResult::Ok && r != BlueEntityResult::InvalidHandle)
                    { API().Destroy(pending); API().Destroy(audible); throw std::runtime_error("Cannot replace audibility context."); }
                }
                m_world = pending;
                m_pasWorld = audible;
                m_clusters = clusters;
                m_areas = areas;
                error.clear();
                return true;
            }
            catch (const std::exception& e) { error = e.what(); return false; }
            catch (...) { error = "Unknown visibility import failure."; return false; }
        }

        int ClusterCount() const noexcept { return static_cast<int>(m_clusters); }
        int AreaCount() const noexcept { return static_cast<int>(m_areas); }
        bool Reachable(const Vector& origin, const Vector& destination, bool audible) const
        {
            Require(m_world && m_pasWorld && Finite(origin) && Finite(destination), "Invalid multicast visibility query.");
            const int cluster = ClusterForPoint(origin);
            std::vector<uint8_t> row(RowBytes()); uint32_t required = 0;
            Check(API().GetPVS(audible ? m_pasWorld : m_world, cluster, row.data(), uint32_t(row.size()), &required), "Get multicast PVS/PAS");
            if (!row.empty() && !OriginVisible(destination, row.data(), int(row.size()))) return false;
            return AreasConnected(AreaForPoint(origin), AreaForPoint(destination));
        }
        void CopyFloodNumbers(byte* output, int capacity) const
        {
            Require(output && capacity >= int(m_areas), "SDK area-flood output is too small.");
            std::memset(output, 0, capacity); std::vector<int> roots;
            for (uint32_t area = 0; area < m_areas; ++area)
            {
                size_t component = 0;
                for (; component < roots.size(); ++component)
                    if (AreasConnected(int(area), roots[component])) break;
                if (component == roots.size()) roots.push_back(int(area));
                Require(component <= 255, "SDK cannot represent these area flood groups.");
                output[area] = byte(component);
            }
        }

        int ClusterForPoint(const Vector& point) const
        {
            if (!m_world || !Finite(point)) return -1;
            float p[3]; Point(point, p);
            int32_t cluster = -1; uint32_t area = 0;
            Check(API().GetPoint(m_world, p, &cluster, &area), "GetPoint(cluster)");
            return cluster;
        }

        int AreaForPoint(const Vector& point) const
        {
            if (!m_world || !Finite(point)) return -1;
            float p[3]; Point(point, p);
            int32_t cluster = -1; uint32_t area = 0;
            Check(API().GetPoint(m_world, p, &cluster, &area), "GetPoint(area)");
            return static_cast<int>(area);
        }

        int CopyPVS(int cluster, int length, unsigned char* output) const
        {
            if (length < 0 || (length && !output)) return 0;
            std::vector<uint8_t> row(RowBytes());
            uint32_t required = 0;
            Check(API().GetPVS(m_world, cluster, row.data(), static_cast<uint32_t>(row.size()),
                &required), "GetPVS");
            const auto copied = (std::min)(row.size(), static_cast<size_t>(length));
            if (copied) std::memcpy(output, row.data(), copied);
            return static_cast<int>(required);
        }

        bool OriginVisible(const Vector& point, const byte* pvs, int length) const
        {
            if (!m_world || !Finite(point) || !pvs || length <= 0) return false;
            float p[3]; Point(point, p);
            auto bits = InputBits(pvs, length);
            uint32_t visible = 0;
            Check(API().CheckPoint(m_world, p, bits.data(), static_cast<uint32_t>(bits.size()),
                &visible), "CheckPoint");
            return visible != 0;
        }

        bool BoxVisible(const Vector& mins, const Vector& maxs, const byte* pvs, int length) const
        {
            if (!m_world || !ValidBounds(mins, maxs) || !pvs || length <= 0) return false;
            const auto bounds = Bounds(mins, maxs);
            auto bits = InputBits(pvs, length);
            uint32_t visible = 0;
            Check(API().CheckBox(m_world, &bounds, bits.data(), static_cast<uint32_t>(bits.size()),
                &visible), "CheckBox");
            return visible != 0;
        }

        bool HeadnodeVisible(int head, const byte* pvs, int length) const
        {
            if (!m_world || !pvs || length <= 0) return false;
            auto bits = InputBits(pvs, length);
            uint32_t visible = 0;
            const auto status = API().CheckHeadnode(m_world, head, bits.data(),
                static_cast<uint32_t>(bits.size()), &visible);
            if (status == BlueEntityResult::InvalidArgument) return false;
            Check(status, "CheckHeadnode");
            return visible != 0;
        }

        void AddOrigin(const Vector& point, byte* output, int length) const
        {
            Require(Finite(point) && length >= 0 && (!length || output), "Invalid PVS destination/origin.");
            if (!length) return;
            // Source 使用 origin 周围 8 单位盒体，并 OR 到调用方已有位集。
            // Source unions visibility within an eight-unit origin margin.
            const Vector mins(point.x - 8.0f, point.y - 8.0f, point.z - 8.0f);
            const Vector maxs(point.x + 8.0f, point.y + 8.0f, point.z + 8.0f);
            const auto bounds = Bounds(mins, maxs);
            auto bits = InputBits(output, length);
            Check(API().UnionBoxPVS(m_world, &bounds, bits.data(), static_cast<uint32_t>(bits.size())),
                "UnionBoxPVS");
            const auto copied = (std::min)(bits.size(), static_cast<size_t>(length));
            if (copied) std::memcpy(output, bits.data(), copied);
        }

        int CopyClusterBounds(bbox_t* output, int capacity) const
        {
            if (capacity < 0 || (capacity && !output)) return 0;
            if (!capacity) return ClusterCount();
            std::vector<BlueEntityBounds> bounds(m_clusters);
            uint32_t required = 0;
            Check(API().GetClusterBounds(m_world, bounds.data(), m_clusters, &required), "GetClusterBounds");
            const uint32_t copied = (std::min)(static_cast<uint32_t>(capacity), required);
            for (uint32_t i = 0; i < copied; ++i)
                for (int axis = 0; axis < 3; ++axis)
                {
                    output[i].mins[axis] = axis == 1 ? -bounds[i].maxs[axis] : bounds[i].mins[axis];
                    output[i].maxs[axis] = axis == 1 ? -bounds[i].mins[axis] : bounds[i].maxs[axis];
                }
            return static_cast<int>(required);
        }

        bool SetPortals(const int* keys, const int* states, int count)
        {
            if (count < 0 || (count && (!keys || !states))) return false;
            std::vector<uint32_t> nativeKeys(static_cast<size_t>(count)), open(static_cast<size_t>(count));
            for (int i = 0; i < count; ++i)
            {
                if (keys[i] < 0 || keys[i] > 65535) return false;
                nativeKeys[i] = static_cast<uint32_t>(keys[i]);
                open[i] = states[i] ? 1u : 0u;
            }
            const auto status = API().SetPortals(m_world, nativeKeys.data(), open.data(), static_cast<uint32_t>(count));
            if (status == BlueEntityResult::InvalidArgument) return false;
            Check(status, "SetPortals");
            return true;
        }

        bool AreasConnected(int first, int second) const
        {
            if (!ValidArea(first) || !ValidArea(second)) return false;
            uint32_t connected = 0;
            Check(API().AreasConnected(m_world, static_cast<uint32_t>(first),
                static_cast<uint32_t>(second), &connected), "AreasConnected");
            return connected != 0;
        }

        void CopyAreaBits(int area, byte* output, int length) const
        {
            if (length < 0 || (length && !output)) return;
            if (!ValidArea(area))
            {
                if (length) std::memset(output, 0, static_cast<size_t>(length));
                return;
            }
            std::vector<uint8_t> bits((static_cast<size_t>(m_areas) + 7) / 8);
            uint32_t required = 0;
            Check(API().GetAreaBits(m_world, static_cast<uint32_t>(area), bits.data(),
                static_cast<uint32_t>(bits.size()), &required), "GetAreaBits");
            if (length) std::memset(output, 0, static_cast<size_t>(length));
            const auto copied = (std::min)(bits.size(), static_cast<size_t>(length));
            if (copied) std::memcpy(output, bits.data(), copied);
        }

        bool PortalPlane(const Vector& view, int key, VPlane* output) const
        {
            if (!output || key < 0 || key > 65535) return false;
            const int area = AreaForPoint(view);
            if (!ValidArea(area)) return false;
            BlueVisibilityPlane plane{};
            const auto status = API().GetPortalPlane(m_world, static_cast<uint32_t>(key),
                static_cast<uint32_t>(area), &plane);
            if (status == BlueEntityResult::InvalidArgument) return false;
            Check(status, "GetPortalPlane");
            float p[3]; Point(view, p);
            const double distance = static_cast<double>(plane.normal[0]) * p[0] +
                static_cast<double>(plane.normal[1]) * p[1] +
                static_cast<double>(plane.normal[2]) * p[2] - plane.distance;
            const float sign = distance >= 0 ? -1.0f : 1.0f;
            // Core 朝向 area 邻边，Source 要求平面背向观察点；在 ABI 边界转换。
            // Convert Core's area-oriented plane to the Source view-facing convention.
            for (int axis = 0; axis < 3; ++axis)
                output->m_Normal[axis] = plane.normal[axis] * sign * (axis == 1 ? -1.0f : 1.0f);
            output->m_Dist = plane.distance * sign;
            return true;
        }

        struct EntityLeaves
        {
            int headNode = 0;
            bool clusterOverflow = false;
            std::vector<unsigned short> clusters;
            std::vector<int> areas;
        };

        EntityLeaves CollectEntityLeaves(const Vector& mins, const Vector& maxs) const
        {
            const auto bounds = Bounds(mins, maxs);
            BlueVisibilityBoxInfo info{}; info.size = sizeof(info);
            Check(API().GetBoxInfo(m_world, &bounds, &info, nullptr, 0, nullptr, 0), "GetBoxInfo(count)");
            std::vector<uint32_t> clusters(info.clusterCount), areas(info.areaCount);
            Check(API().GetBoxInfo(m_world, &bounds, &info, clusters.data(), info.clusterCount,
                areas.data(), info.areaCount), "GetBoxInfo(data)");
            EntityLeaves result;
            result.headNode = info.headNode;
            result.clusterOverflow = clusters.size() > MAX_ENT_CLUSTERS;
            if (result.clusterOverflow)
            {
                Require(info.headNode >= 0 && info.headNode <= (std::numeric_limits<short>::max)(),
                    "Entity overflow headnode cannot fit SDK PVSInfo_t.");
            }
            else for (const auto cluster : clusters)
            {
                Require(cluster <= (std::numeric_limits<unsigned short>::max)(),
                    "Entity cluster cannot fit SDK PVSInfo_t.");
                result.clusters.push_back(static_cast<unsigned short>(cluster));
            }
            for (const auto area : areas) if (area) result.areas.push_back(static_cast<int>(area));
            return result;
        }

    private:
        static const BlueVisibilityAPI& API() { return BlueWorldServiceBinding::Visibility(); }
        static void Require(bool condition, const char* message)
        { if (!condition) throw std::runtime_error(message); }
        static void Check(BlueEntityResult result, const char* operation)
        {
            if (result != BlueEntityResult::Ok)
                throw std::runtime_error(std::string(operation) + " Core status=" +
                    std::to_string(static_cast<uint32_t>(result)));
        }
        static bool Finite(const Vector& p)
        { return std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.z); }
        static void Point(const Vector& p, float* output)
        { output[0] = p.x; output[1] = -p.y; output[2] = p.z; }
        static bool ValidBounds(const Vector& mins, const Vector& maxs)
        {
            return Finite(mins) && Finite(maxs) &&
                mins.x <= maxs.x && mins.y <= maxs.y && mins.z <= maxs.z;
        }
        static BlueEntityBounds Bounds(const Vector& mins, const Vector& maxs)
        {
            Require(ValidBounds(mins, maxs), "Invalid Source visibility bounds.");
            return {sizeof(BlueEntityBounds), {mins.x, -maxs.y, mins.z}, {maxs.x, -mins.y, maxs.z}};
        }
        bool ValidArea(int area) const { return area >= 0 && static_cast<uint32_t>(area) < m_areas; }
        size_t RowBytes() const { return (static_cast<size_t>(m_clusters) + 7) / 8; }
        std::vector<uint8_t> InputBits(const byte* input, int length) const
        {
            Require(length >= 0 && (!length || input), "Invalid Source PVS buffer.");
            // SDK 接受前缀缓冲；缺失尾部视为不可见。Core 始终收到完整位集。
            // Expand an SDK prefix into the full Core bitset with zero-filled suffix.
            std::vector<uint8_t> bits(RowBytes(), 0);
            const auto copied = (std::min)(bits.size(), static_cast<size_t>(length));
            if (copied) std::memcpy(bits.data(), input, copied);
            return bits;
        }
        BlueVisibilityHandle m_world = 0;
        BlueVisibilityHandle m_pasWorld = 0;
        uint32_t m_clusters = 0;
        uint32_t m_areas = 0;
    };
}
