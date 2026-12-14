// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once

#include "BlueWorldServiceBinding.h"
#include "gametrace.h"
#include <cmath>
#include <cstring>
#include <limits>

namespace BlueSource
{
    namespace EntityBoxTrace
    {
        inline float CheckedFloat(double value)
        {
            if (!std::isfinite(value) || std::fabs(value) > (std::numeric_limits<float>::max)())
                BlueTier0Binding::Fail("Collision ABI coordinate cannot fit float.");
            return static_cast<float>(value);
        }
        // 初始化 Source 输出布局；不在 Bridge 内计算碰撞几何。
        // Initialize the Source output layout; collision geometry belongs to Engine.
        inline void Clear(const Ray_t& ray, trace_t& trace)
        {
            for (int i = 0; i < 3; ++i)
            {
                if (!std::isfinite(ray.m_Start[i]) || !std::isfinite(ray.m_StartOffset[i]) ||
                    !std::isfinite(ray.m_Delta[i]) || !std::isfinite(ray.m_Extents[i]) || ray.m_Extents[i] < 0)
                    BlueTier0Binding::Fail("Invalid Source collision ray.");
                const double origin = static_cast<double>(ray.m_Start[i]) + ray.m_StartOffset[i];
                trace.startpos[i] = CheckedFloat(origin);
                trace.endpos[i] = CheckedFloat(origin + ray.m_Delta[i]);
                trace.plane.normal[i] = 0;
            }
            trace.plane.dist = 0; trace.plane.type = 3; trace.plane.signbits = 0;
            trace.plane.pad[0] = trace.plane.pad[1] = 0;
            trace.fraction = 1; trace.fractionleftsolid = 0; trace.contents = 0; trace.dispFlags = 0;
            trace.allsolid = trace.startsolid = false;
            trace.surface.name = "**empty**"; trace.surface.surfaceProps = 0; trace.surface.flags = 0;
            trace.hitgroup = 0; trace.physicsbone = -1; trace.m_pEnt = nullptr; trace.hitbox = 0;
        }

        inline void CastOriented(const Ray_t& ray, const Vector& localMins, const Vector& localMaxs,
            const matrix3x4_t& matrix, uint32_t contents, unsigned int mask, trace_t& trace)
        {
            Clear(ray, trace);
            if (!(contents & mask)) return;
            BlueBoxCastQuery query{}; query.size = sizeof(query);
            query.categoryBits = contents; query.queryMask = mask;
            query.targetLocalBounds = BlueEntityBounds{sizeof(BlueEntityBounds),
                {localMins.x, -localMaxs.y, localMins.z}, {localMaxs.x, -localMins.y, localMaxs.z}};
            for (int row = 0; row < 3; ++row)
            {
                const double sign = row == 1 ? -1.0 : 1.0;
                query.start[row] = CheckedFloat(sign * ray.m_Start[row]);
                query.delta[row] = CheckedFloat(sign * ray.m_Delta[row]);
                query.halfExtents[row] = ray.m_IsRay ? 0.0f : ray.m_Extents[row];
                // 变换为 S*M*S；局部盒和世界坐标均反射 Y，平面距离保持不变。
                // Reflect both local/world bases. No SDK matrix enters Core.
                for (int column = 0; column < 4; ++column)
                    query.targetToWorld[row][column] = CheckedFloat(
                        sign * matrix[row][column] * (column == 1 ? -1.0 : 1.0));
            }
            BlueBoxCastHit hit{}; hit.size = sizeof(hit);
            BlueWorldServiceBinding::Require(BlueWorldServiceBinding::BoxCast().Cast(&query, &hit), "Engine oriented box cast");
            if (!hit.hit) return;
            // Blue 报告闭区间接触；Source 的普通 trace 以 fraction<1 判定命中。
            // Preserve Source endpoint-touch and initial-penetration conventions.
            if (hit.flags & BLUE_BOX_CAST_START_INSIDE)
            {
                trace.startsolid = true;
                trace.fractionleftsolid = hit.exitFraction;
                trace.allsolid = (hit.flags & BLUE_BOX_CAST_ALL_INSIDE) != 0;
                if (trace.allsolid) { trace.fraction = 0; trace.endpos = trace.startpos; }
            }
            else
            {
                if (!(hit.flags & BLUE_BOX_CAST_HAS_NORMAL) || hit.fraction >= 1) return;
                trace.fraction = hit.fraction;
                for (int axis = 0; axis < 3; ++axis)
                {
                    trace.endpos[axis] = CheckedFloat(static_cast<double>(ray.m_Start[axis]) + ray.m_StartOffset[axis] +
                        static_cast<double>(ray.m_Delta[axis]) * trace.fraction);
                    trace.plane.normal[axis] = axis == 1 ? -hit.normal[axis] : hit.normal[axis];
                    if (trace.plane.normal[axis] < 0) trace.plane.signbits |= static_cast<unsigned char>(1u << axis);
                }
                trace.plane.dist = hit.planeDistance;
                for (int axis = 0; axis < 3; ++axis)
                    if (trace.plane.normal[axis] == 1 && trace.plane.normal[(axis + 1) % 3] == 0 &&
                        trace.plane.normal[(axis + 2) % 3] == 0) { trace.plane.type = static_cast<unsigned char>(axis); break; }
            }
            static_assert(sizeof(trace.contents) == sizeof(contents));
            std::memcpy(&trace.contents, &contents, sizeof(contents));
            trace.surface.name = "**entity_box**";
        }
        inline void Cast(const Ray_t& ray, const Vector& mins, const Vector& maxs,
            uint32_t contents, unsigned int mask, trace_t& trace)
        {
            matrix3x4_t identity;
            for (int row = 0; row < 3; ++row)
                for (int column = 0; column < 4; ++column) identity[row][column] = row == column ? 1.0f : 0.0f;
            CastOriented(ray, mins, maxs, identity, contents, mask, trace);
        }
    }
}
