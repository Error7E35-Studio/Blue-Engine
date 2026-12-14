// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once
#include <stdint.h>

// 临时借用的数值数据包；接收方必须在回调返回前复制，不保存游戏对象。
// Borrowed numeric packet; consumers copy before returning and retain no game objects.
struct BlueSourceModelPacket
{
    uint32_t size;
    const char *name;
    uint64_t instance;
    float transform[12];
    const float *bones;
    uint32_t boneCount;
    int32_t skin, body;
    uint32_t viewModel;
    float viewModelFov, color[4];
};
using BlueSourceModelVisitor = uint32_t(__cdecl *)(const BlueSourceModelPacket *);

struct BlueSourceInventoryStatus
{
    uint32_t size, weapons, activeWeapon;
    char activeName[128];
    int32_t clip1;
    float origin[3];
};

// SDK 计算最终视角，桥接只转换矩阵约定与 FOV 单位。
// The SDK calculates the final view; Bridge converts conventions and FOV units only.
struct BlueSourceViewPacket
{
    uint32_t size;
    float origin[3], angles[3], horizontalFov, nearZ, farZ;
};

// 动画诊断是独立的普通数值快照，不读取或复制 SDK 对象布局。
// Animation diagnostics use an independent value snapshot, never SDK object layouts.
struct BlueSourceAnimationStatus
{
    uint32_t size;
    int32_t sequence, frame;
    float cycle, playbackRate, currentTime, frameTime;
};
