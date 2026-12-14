// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once

#include <cmath>

#include "BlueEntityTransformBinding.h"
#include "SourceEdictStore.h"

namespace BlueSource
{
    inline BlueEntityResult PublishSourceWorldTransform(
        const EdictStore& entities,
        const edict_t* edict,
        const float* sourceOrigin,
        const float* sourceAngles,
        float modelScale = 1.0f)
    {
        if (!edict || !sourceOrigin || !sourceAngles)
            return BlueEntityResult::InvalidArgument;

        for (int i = 0; i < 3; ++i)
        {
            if (!std::isfinite(sourceOrigin[i]) ||
                !std::isfinite(sourceAngles[i]))
            {
                return BlueEntityResult::InvalidArgument;
            }
        }

        if (!std::isfinite(modelScale) || modelScale <= 0.0f)
            return BlueEntityResult::InvalidArgument;

        const BlueEntityHandle handle =
            entities.BlueHandleOf(edict);

        if (handle == 0)
            return BlueEntityResult::InvalidHandle;

        constexpr double degreesToRadians =
            0.017453292519943295769;

        // Source QAngle 顺序为 pitch、yaw、roll。
        // Source QAngle order is pitch, yaw, roll.
        const double pitch =
            std::remainder(
                static_cast<double>(sourceAngles[0]), 360.0) *
            degreesToRadians * 0.5;

        const double yaw =
            std::remainder(
                static_cast<double>(sourceAngles[1]), 360.0) *
            degreesToRadians * 0.5;

        const double roll =
            std::remainder(
                static_cast<double>(sourceAngles[2]), 360.0) *
            degreesToRadians * 0.5;

        const double sp = std::sin(pitch);
        const double cp = std::cos(pitch);
        const double sy = std::sin(yaw);
        const double cy = std::cos(yaw);
        const double sr = std::sin(roll);
        const double cr = std::cos(roll);

        // Source 的角度顺序对应 Rz(yaw) * Ry(pitch) * Rx(roll)。
        // Compose Source rotation in its native coordinate system.
        const double sourceQx = sr * cp * cy - cr * sp * sy;
        const double sourceQy = cr * sp * cy + sr * cp * sy;
        const double sourceQz = cr * cp * sy - sr * sp * cy;
        const double sourceQw = cr * cp * cy + sr * sp * sy;

        BlueEntityTransform transform{};
        transform.size =
            static_cast<uint32_t>(sizeof(BlueEntityTransform));

        transform.position[0] = sourceOrigin[0];
        transform.position[1] = -sourceOrigin[1];
        transform.position[2] = sourceOrigin[2];

        // 对位置做 Y 反射时，旋转矩阵应为 S * R * S。
        // 对应四元数：(-x, y, -z, w)。
        // Reflect rotation consistently with the position basis.
        transform.rotation[0] = static_cast<float>(-sourceQx);
        transform.rotation[1] = static_cast<float>(sourceQy);
        transform.rotation[2] = static_cast<float>(-sourceQz);
        transform.rotation[3] = static_cast<float>(sourceQw);

        transform.scale[0] = modelScale;
        transform.scale[1] = modelScale;
        transform.scale[2] = modelScale;

        return BlueEntityTransformBinding::Get().Set(
            handle, &transform);
    }

    inline BlueEntityResult ReadBlueWorldTransform(
        const EdictStore& entities,
        const edict_t* edict,
        BlueEntityTransform* output)
    {
        if (!output ||
            output->size != sizeof(BlueEntityTransform))
        {
            return BlueEntityResult::InvalidArgument;
        }

        const BlueEntityHandle handle =
            entities.BlueHandleOf(edict);

        if (handle == 0)
            return BlueEntityResult::InvalidHandle;

        return BlueEntityTransformBinding::Get().Get(
            handle, output);
    }
}