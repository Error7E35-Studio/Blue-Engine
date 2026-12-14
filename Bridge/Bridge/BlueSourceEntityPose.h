// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once

#include <cstdint>

struct BlueSourceEntityPose
{
    uint32_t size;
    uint32_t entityIndex;
    uint32_t serialNumber;

    // 保持 Source 坐标，转换在 Bridge 中完成。
    // Preserve Source coordinates; Bridge performs conversion.
    float origin[3];
    float angles[3];
    float modelScale;
};

enum class BlueSourcePoseResult : uint32_t
{
    Ok = 0,
    InvalidArgument = 1,
    NotReady = 2,
    EntityUnavailable = 3,
    SerialMismatch = 4
};

using BlueSourceReadEntityPoseFn =
BlueSourcePoseResult(__cdecl*)(
    int entityIndex,
    uint32_t serialNumber,
    BlueSourceEntityPose* output);