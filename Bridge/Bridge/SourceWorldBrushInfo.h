// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once

// 根据真实编译器补齐 Source SDK 的编译器标记。
// Derive the Source SDK compiler marker from the actual compiler.
#if defined(_MSC_VER) && !defined(COMPILER_MSVC)
#define COMPILER_MSVC 1
#endif

#include "mathlib/vector4d.h"
#include "tier1/utlvector.h"

// 仅在 Bridge 内部使用；从拥有世界数据的主线程调用。
// Bridge-internal; call on the thread owning the world data.
namespace BlueSource
{
    // 平面方程：dot(normal, position) <= distance。
    // Plane equation: dot(normal, position) <= distance.
    //
    // Vector4D 的 xyz 为 Source 法线，w 为平面距离。
    // xyz contains the Source normal; w contains plane distance.
    //
    // 查询失败时保留调用方原有输出。
    // Failed queries preserve the caller's outputs.
    bool GetWorldBrushInfo(
        int brushIndex,
        CUtlVector<Vector4D>* planesOutput,
        int* contentsOutput);
    // position 使用 Source 坐标。
    // position uses Source coordinates.
    //
    // 失败时不修改输出；从拥有世界数据的主线程调用。
    // Preserve outputs on failure; call on the world-owning thread.
    bool QueryWorldLeaf(
        const Vector& position,
        int* leafIndexOutput,
        int* contentsOutput);
    // 输入为 Source 坐标；成功时替换输出列表。
    // Inputs use Source coordinates; success replaces the output list.
    //
    // 返回候选 brush，允许少量几何假阳性。
    // Returns candidate brushes; geometric false positives are possible.
    //
    // 从拥有世界数据的主线程调用，失败时保留原输出。
    // Call on the world-owning thread; preserve output on failure.
    bool GetWorldBrushesInAABB(
        const Vector& mins,
        const Vector& maxs,
        CUtlVector<int>* output,
        unsigned int contentsMask = 0xFFFFFFFFu);

    // 返回与包围盒相交的 BSP 叶子候选。
// Return BSP leaf candidates intersecting the box.
// 输入使用 Source 坐标，失败时保留原输出。
// Inputs use Source coordinates; preserve output on failure.
    bool GetWorldLeavesInAABB(
        const Vector& mins,
        const Vector& maxs,
        CUtlVector<int>* output);
}