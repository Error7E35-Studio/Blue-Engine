// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once

// Blue Engine level-of-detail selection / Blue Engine 细节层级选择系统
//
// 中文：LODSystem 只负责根据相机、物体包围球和屏幕高度选择资源槽位，
// 不依赖渲染 API、Source SDK 或平台窗口。这样未来 ECS 的 RenderMesh 组件、
// BSP 桥接对象和独立资源导入器都能复用同一套稳定选择规则。
// English: LODSystem selects a resource slot from camera, bounding-sphere and
// viewport data. It has no renderer, Source SDK, or window dependency, allowing
// future ECS render components and independent importers to share one policy.

#include <array>
#include <cstdint>
#include <unordered_map>

namespace BlueLOD
{
    constexpr std::uint32_t MaxLevels = 8;
    constexpr std::uint32_t InvalidLevel = 0xffffffffu;

    struct Level
    {
        // 进入本层至少需要的屏幕直径（像素），必须按降序排列。
        // Minimum projected diameter in pixels; levels must be descending.
        float minimumProjectedPixels = 0.0f;
        std::uint32_t meshSlot = 0;
    };

    struct Profile
    {
        std::array<Level, MaxLevels> levels{};
        std::uint32_t levelCount = 0;
        float cullBelowProjectedPixels = 1.0f;
        float hysteresisRatio = 0.12f;
    };

    struct View
    {
        float cameraPosition[3]{};
        float verticalFovDegrees = 60.0f;
        std::uint32_t viewportHeight = 720;
    };

    struct Bounds
    {
        float center[3]{};
        float radius = 1.0f;
    };

    struct Decision
    {
        std::uint32_t levelIndex = InvalidLevel;
        std::uint32_t meshSlot = InvalidLevel;
        float distance = 0.0f;
        float projectedDiameterPixels = 0.0f;
        bool visible = false;
        bool changed = false;
    };

    class System final
    {
    public:
        static Profile MakeDefaultProfile();
        static bool ValidateProfile(const Profile& profile);

        bool Configure(std::uint64_t objectId, const Profile& profile);
        Decision Evaluate(std::uint64_t objectId, const View& view, const Bounds& bounds);
        void Remove(std::uint64_t objectId);
        void Clear();

    private:
        struct ObjectState
        {
            Profile profile{};
            std::uint32_t currentLevel = InvalidLevel;
            bool visible = false;
            bool evaluated = false;
        };

        std::unordered_map<std::uint64_t, ObjectState> m_objects;
    };
}
