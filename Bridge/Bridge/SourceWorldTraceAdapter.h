// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once

#include "SourceWorldTrace.h"
#include "gametrace.h"

#include <cmath>
#include <cstring>
#include <limits>

// 仅供 Bridge 内部使用。
// Internal Source ABI conversion; no Source types cross into Core.
namespace BlueSource
{
    namespace WorldTrace
    {
        inline bool FitsFloat(double value)
        {
            const double limit =
                static_cast<double>(
                    (std::numeric_limits<float>::max)());

            return std::isfinite(value) &&
                value >= -limit &&
                value <= limit;
        }

        // 追踪静态世界 brush。
        // Trace static world brushes.
        //
        // worldEntity 必须来自当前已初始化的 Server 世界实体；
        // 尚未创建世界实体时允许传 nullptr。
        // Pass the current Server world entity, or nullptr before it exists.
        //
        // 失败时不修改 output，调用方必须处理返回状态。
        // Output remains unchanged on failure.
        inline BlueEntityResult TraceBrushes(
            const Ray_t& ray,
            unsigned int contentsMask,
            CBaseEntity* worldEntity,
            trace_t& output)
        {
            BlueSourceWorldTraceQuery query{};
            query.size =
                static_cast<uint32_t>(sizeof(query));
            query.contentsMask =
                static_cast<uint32_t>(contentsMask);

            double origin[3]{};
            double delta[3]{};
            double extents[3]{};

            for (int axis = 0; axis < 3; ++axis)
            {
                const double center = ray.m_Start[axis];
                const double offset = ray.m_StartOffset[axis];
                const double movement = ray.m_Delta[axis];
                const double extent = ray.m_Extents[axis];

                if (!std::isfinite(center) ||
                    !std::isfinite(offset) ||
                    !std::isfinite(movement) ||
                    !std::isfinite(extent) ||
                    extent < 0.0)
                {
                    return BlueEntityResult::InvalidArgument;
                }

                origin[axis] = center + offset;
                delta[axis] = movement;

                // Ray_t 已经把非对称 hull 移到了中心。
                // Ray_t stores a centered hull and a separate origin offset.
                extents[axis] =
                    ray.m_IsRay ? 0.0 : extent;

                const double centerEnd = center + movement;
                const double originEnd =
                    origin[axis] + movement;

                if (!FitsFloat(centerEnd) ||
                    !FitsFloat(origin[axis]) ||
                    !FitsFloat(originEnd))
                {
                    return BlueEntityResult::InvalidArgument;
                }

                // 此处仍是 Source 坐标，Y 翻转由底层桥接完成。
                // Coordinate conversion is performed by the lower bridge.
                query.start[axis] =
                    static_cast<float>(center);
                query.end[axis] =
                    static_cast<float>(centerEnd);

                query.mins[axis] =
                    static_cast<float>(-extents[axis]);
                query.maxs[axis] =
                    static_cast<float>(extents[axis]);
            }

            BlueSourceWorldTraceResult result{};
            result.size =
                static_cast<uint32_t>(sizeof(result));

            const BlueEntityResult status =
                BlueBridge_TraceWorldBrushes(
                    &query, &result);

            if (status != BlueEntityResult::Ok)
                return status;

            if (!std::isfinite(result.fraction) ||
                result.fraction < 0.0f ||
                result.fraction > 1.0f ||
                !std::isfinite(result.fractionLeftSolid) ||
                result.fractionLeftSolid < 0.0f ||
                result.fractionLeftSolid > 1.0f)
            {
                return BlueEntityResult::InternalError;
            }

            float endPosition[3]{};

            for (int axis = 0; axis < 3; ++axis)
            {
                const double end =
                    origin[axis] +
                    delta[axis] * result.fraction;

                if (!FitsFloat(end))
                    return BlueEntityResult::InternalError;

                // trace_t 返回运动原点，不返回 hull 中心。
                // trace_t reports the moving origin, not the hull center.
                endPosition[axis] =
                    static_cast<float>(end);
            }

            float planeDistance = 0.0f;
            unsigned char planeType = 3;
            unsigned char signBits = 0;

            const bool validPlane =
                result.hasNormal != 0 &&
                result.allSolid == 0;

            if (validPlane)
            {
                double normalLengthSquared = 0.0;

                // 使用 Core 返回的原始平面距离。
                // Use the original plane distance returned by Core.
                const double distance = result.planeDistance;

                for (int axis = 0; axis < 3; ++axis)
                {
                    const double normal = result.normal[axis];

                    if (!std::isfinite(normal))
                        return BlueEntityResult::InternalError;

                    normalLengthSquared += normal * normal;

                    if (normal < 0.0)
                    {
                        signBits = static_cast<unsigned char>(
                            signBits | (1u << axis));
                    }
                }

                if (std::fabs(normalLengthSquared - 1.0) > 0.001 ||
                    !FitsFloat(distance))
                {
                    return BlueEntityResult::InternalError;
                }

                planeDistance = static_cast<float>(distance);

                // 正向轴平面使用 Source 的快速测试类型。
                // Positive axial planes use Source's fast plane types.
                for (int axis = 0; axis < 3; ++axis)
                {
                    const int other1 = (axis + 1) % 3;
                    const int other2 = (axis + 2) % 3;

                    if (result.normal[axis] == 1.0f &&
                        result.normal[other1] == 0.0f &&
                        result.normal[other2] == 0.0f)
                    {
                        planeType = static_cast<unsigned char>(axis);
                        break;
                    }
                }
            }

            // 所有可能失败的检查完成后，再提交输出。
            // Commit only after all validation succeeds.
            for (int axis = 0; axis < 3; ++axis)
            {
                output.startpos[axis] =
                    static_cast<float>(origin[axis]);
                output.endpos[axis] =
                    endPosition[axis];

                output.plane.normal[axis] =
                    validPlane ? result.normal[axis] : 0.0f;
            }

            output.plane.dist = planeDistance;
            output.plane.type = planeType;
            output.plane.signbits = signBits;
            output.plane.pad[0] = 0;
            output.plane.pad[1] = 0;

            output.fraction = result.fraction;
            output.fractionleftsolid =
                result.fractionLeftSolid;

            // 保留 contents 的完整 32 位位模式。
            // Preserve the complete Source contents bit pattern.
            static_assert(
                sizeof(output.contents) == sizeof(result.contents),
                "Source contents must be 32-bit.");

            std::memcpy(
                &output.contents,
                &result.contents,
                sizeof(output.contents));

            output.allsolid = result.allSolid != 0;
            output.startsolid = result.startSolid != 0;
            output.dispFlags = 0;

            // 表面数据库尚未接入；字符串使用静态存储。
            // Surface metadata is pending; the name has static lifetime.
            output.surface.name = "**blue_world_brush**";
            output.surface.surfaceProps = 0;
            output.surface.flags = 0;

            output.hitgroup = 0;
            output.physicsbone = -1;
            output.hitbox = 0;

            const bool didHit =
                output.fraction < 1.0f ||
                output.startsolid ||
                output.allsolid;

            output.m_pEnt =
                didHit ? worldEntity : nullptr;

            return BlueEntityResult::Ok;
        }
    }
}