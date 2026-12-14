// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#include "BlueLOD/LODSystem.h"

#include <algorithm>
#include <cmath>

// LOD policy implementation / LOD 策略实现
//
// 中文：选择依据是包围球投影出的像素直径，不是固定世界距离，因此同一个
// Profile 能适配分辨率、FOV 和物体尺寸。每个 objectId 只保存上一帧层级与
// 可见性用于滞回，不拥有网格或实体。接口预期由渲染/ECS 主线程串行调用，
// 内部刻意不加锁。非法浮点数、零半径或无效相机不会发布新状态。
// English: Selection uses projected sphere diameter rather than fixed distance,
// adapting profiles to viewport, FOV, and object size. Per-object state stores
// only prior visibility/level for hysteresis and owns no entity or mesh. Calls
// are serialized by the render/ECS thread; invalid input publishes no new state.

namespace
{
    constexpr float Pi = 3.14159265358979323846f;

    bool IsFinite3(const float value[3])
    {
        return value && std::isfinite(value[0]) &&
            std::isfinite(value[1]) && std::isfinite(value[2]);
    }

    float CalculateProjectedDiameter(
        const BlueLOD::View& view,
        const BlueLOD::Bounds& bounds,
        float distance)
    {
        // 相机位于包围球内部时，物体应占满屏幕，不能被错误降级或剔除。
        // A camera inside the sphere sees a screen-filling object.
        if (distance <= bounds.radius)
            return static_cast<float>(view.viewportHeight) * 2.0f;

        // focalPixels=(H/2)/tan(vFov/2)，投影直径约为 2*r*focal/d。
        // Perspective relation kept local to avoid a renderer/matrix dependency.
        const float verticalFovRadians = view.verticalFovDegrees * Pi / 180.0f;
        const float focalLengthPixels =
            static_cast<float>(view.viewportHeight) * 0.5f /
            std::tan(verticalFovRadians * 0.5f);

        return 2.0f * bounds.radius * focalLengthPixels / distance;
    }
}

namespace BlueLOD
{
    Profile System::MakeDefaultProfile()
    {
        Profile profile{};
        profile.levelCount = 4;
        profile.levels[0] = { 320.0f, 0u };
        profile.levels[1] = { 140.0f, 1u };
        profile.levels[2] = { 56.0f, 2u };
        profile.levels[3] = { 12.0f, 3u };
        profile.cullBelowProjectedPixels = 2.0f;
        profile.hysteresisRatio = 0.12f;
        return profile;
    }

    bool System::ValidateProfile(const Profile& profile)
    {
        // 降序阈值保证首次命中就是最高可接受细节；最后一层必须覆盖剔除阈值，
        // 避免“已有层级但不可见”的策略空洞。
        // Descending thresholds make first-match deterministic; the last level
        // covers the culling boundary so the policy contains no visibility gap.
        if (profile.levelCount == 0 || profile.levelCount > MaxLevels ||
            !std::isfinite(profile.cullBelowProjectedPixels) ||
            profile.cullBelowProjectedPixels < 0.0f ||
            !std::isfinite(profile.hysteresisRatio) ||
            profile.hysteresisRatio < 0.0f || profile.hysteresisRatio > 0.45f)
        {
            return false;
        }

        float previous = INFINITY;
        for (std::uint32_t index = 0; index < profile.levelCount; ++index)
        {
            const float threshold = profile.levels[index].minimumProjectedPixels;
            if (!std::isfinite(threshold) || threshold < 0.0f || threshold > previous)
                return false;
            previous = threshold;
        }

        return profile.levels[profile.levelCount - 1].minimumProjectedPixels >=
            profile.cullBelowProjectedPixels;
    }

    bool System::Configure(std::uint64_t objectId, const Profile& profile)
    {
        // 重配会清除历史，使下一次 Evaluate 报告 changed 并触发资源重绑定。
        // Reconfiguration clears history so the next evaluation triggers rebinding.
        if (objectId == 0 || !ValidateProfile(profile))
            return false;

        ObjectState& state = m_objects[objectId];
        state.profile = profile;
        state.currentLevel = InvalidLevel;
        state.visible = false;
        state.evaluated = false;
        return true;
    }

    Decision System::Evaluate(std::uint64_t objectId, const View& view, const Bounds& bounds)
    {
        Decision result{};
        if (objectId == 0 || !IsFinite3(view.cameraPosition) ||
            !IsFinite3(bounds.center) || !std::isfinite(bounds.radius) || bounds.radius <= 0.0f ||
            !std::isfinite(view.verticalFovDegrees) || view.verticalFovDegrees <= 1.0f ||
            view.verticalFovDegrees >= 179.0f || view.viewportHeight == 0)
        {
            return result;
        }

        auto found = m_objects.find(objectId);
        if (found == m_objects.end())
        {
            Configure(objectId, MakeDefaultProfile());
            found = m_objects.find(objectId);
        }

        ObjectState& state = found->second;
        const Profile& profile = state.profile;
        const float dx = bounds.center[0] - view.cameraPosition[0];
        const float dy = bounds.center[1] - view.cameraPosition[1];
        const float dz = bounds.center[2] - view.cameraPosition[2];
        result.distance = std::sqrt(dx * dx + dy * dy + dz * dz);
        result.projectedDiameterPixels = CalculateProjectedDiameter(view, bounds, result.distance);

        const float hysteresis = profile.hysteresisRatio;
        const float cullThreshold = profile.cullBelowProjectedPixels *
            ((state.evaluated && state.visible) ? (1.0f - hysteresis) : (1.0f + hysteresis));
        bool visible = result.projectedDiameterPixels >= cullThreshold;

        std::uint32_t idealLevel = profile.levelCount - 1;
        if (visible)
        {
            for (std::uint32_t index = 0; index < profile.levelCount; ++index)
            {
                if (result.projectedDiameterPixels >= profile.levels[index].minimumProjectedPixels)
                {
                    idealLevel = index;
                    break;
                }
            }

            // 在阈值附近保留上一层，消除相机轻微移动导致的逐帧来回跳变。
            // Keep the previous level near a boundary to prevent LOD flicker.
            if (state.evaluated && state.visible && state.currentLevel < profile.levelCount)
            {
                if (idealLevel > state.currentLevel)
                {
                    const float leaveThreshold =
                        profile.levels[state.currentLevel].minimumProjectedPixels * (1.0f - hysteresis);
                    if (result.projectedDiameterPixels >= leaveThreshold)
                        idealLevel = state.currentLevel;
                }
                else if (idealLevel < state.currentLevel)
                {
                    const float enterThreshold =
                        profile.levels[idealLevel].minimumProjectedPixels * (1.0f + hysteresis);
                    if (result.projectedDiameterPixels <= enterThreshold)
                        idealLevel = state.currentLevel;
                }
            }
        }

        result.changed = !state.evaluated || state.visible != visible ||
            (visible && state.currentLevel != idealLevel);
        state.evaluated = true;
        state.visible = visible;
        state.currentLevel = visible ? idealLevel : InvalidLevel;

        result.visible = visible;
        if (visible)
        {
            result.levelIndex = idealLevel;
            result.meshSlot = profile.levels[idealLevel].meshSlot;
        }
        return result;
    }

    void System::Remove(std::uint64_t objectId)
    {
        // 删除未知 ID 是安全空操作，便于直接连接 ECS 实体销毁事件。
        // Removing an unknown ID is safe for direct ECS destruction hooks.
        m_objects.erase(objectId);
    }

    void System::Clear()
    {
        m_objects.clear();
    }
}
