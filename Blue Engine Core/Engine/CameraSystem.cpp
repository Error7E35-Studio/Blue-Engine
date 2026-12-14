// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#include "CameraSystem.h"

#include <bx/math.h>
#include "BlueMaterialBridge.h"

#include <cmath>
#include <cstdio>
#include <iostream>
#include <algorithm>

// CameraSystem：全局唯一的相机状态与 view/proj 矩阵构建。
// CameraSystem owns the single camera state and builds view/projection matrices.
// 坐标系采用 Source 约定：X forward / Y side / Z up。
// Coordinates follow Source conventions: X forward, Y side, Z up.
//   forward = (cp*cy, cp*sy, -sp)
//   pitch > 0 = 俯视, yaw > 0 = 向 +Y 转

namespace
{
    Camera g_camera{};

    uint32_t g_width = 1280;
    uint32_t g_height = 720;

    float DegToRad(float deg)
    {
        return deg * 3.14159265358979323846f / 180.0f;
    }

    float HorizontalFovToVerticalFov(float horizontalFovDeg, float aspect)
    {
        float hRad = DegToRad(horizontalFovDeg);

        float vRad = 2.0f * std::atan(
            std::tan(hRad * 0.5f) / aspect
        );

        return vRad * 180.0f / 3.14159265358979323846f;
    }
}

namespace CameraSystem
{
    // 相机初始位置:站在原点左前方,高 100,略向下俯视 25°
    // 这样 DrawDebugWorld 画的世界坐标轴(0,0,0)→(100,100,100)一眼能看到
    void Init(uint32_t width, uint32_t height)
    {
        g_width = width > 0 ? width : 1280;
        g_height = height > 0 ? height : 720;

        g_camera.x = -200.0f;
        g_camera.y = 0.0f;
        g_camera.z = 100.0f;

        g_camera.pitch = 25.0f;
        g_camera.yaw = 0.0f;
        g_camera.roll = 0.0f;

        g_camera.fov = 90.0f;
        g_camera.nearZ = 1.0f;
        g_camera.farZ = 16384.0f;

        // DIAG(注意:CameraSystem.cpp 不 include windows.h,避免污染 bgfx 的 bx)
        // 这里只能用 std::cerr,Main.exe 是 GUI subsystem 看不太到,
        // 真要看相机位置就靠 BlueEngineRuntime 的 TickInput 日志
        char dbg[256];
        sprintf_s(dbg, "[CameraSystem] Init OK pos=(%.1f, %.1f, %.1f) pitch=%.1f yaw=%.1f\n",
            g_camera.x, g_camera.y, g_camera.z, g_camera.pitch, g_camera.yaw);
        std::cerr << dbg;
    }

    void Resize(uint32_t width, uint32_t height)
    {
        if (width == 0 || height == 0)
            return;

        g_width = width;
        g_height = height;
    }

    void SetCamera(const Camera& camera)
    {
        g_camera = camera;
    }

    const Camera& GetCamera()
    {
        return g_camera;
    }

    void BuildMatrices(float* outView, float* outProj)
    {
        if (!outView || !outProj)
            return;

        const float aspect = std::max(
            static_cast<float>(g_width) /
            static_cast<float>(g_height > 0 ? g_height : 1),
            0.01f
        );

        const float pitch = DegToRad(g_camera.pitch);
        const float yaw = DegToRad(g_camera.yaw);
        const float roll = DegToRad(g_camera.roll);

        const float sp = std::sin(pitch);
        const float cp = std::cos(pitch);
        const float sy = std::sin(yaw);
        const float cy = std::cos(yaw);
        const float sr = std::sin(roll);
        const float cr = std::cos(roll);

        const bx::Vec3 eye{
            g_camera.x,
            g_camera.y,
            g_camera.z
        };

        // 与 Source SDK AngleVectors 的 forward 一致。
        const bx::Vec3 forward{
            cp * cy,
            cp * sy,
            -sp
        };

        // 与 Source SDK AngleVectors 的 up 一致，包含 roll。
        const bx::Vec3 up{
            cr * sp * cy + sr * sy,
            cr * sp * sy - sr * cy,
            cr * cp
        };

        const bx::Vec3 at{
            eye.x + forward.x,
            eye.y + forward.y,
            eye.z + forward.z
        };

        // Bridge 已将 Source 的 Y 轴反射为 Engine 坐标。
        // 使用 Z-up 左手观察空间：零角度朝 +X，屏幕右方为 +Y。
        // Bridge has reflected Source Y into Engine coordinates.
        // Use a Z-up left-handed view: forward +X, screen right +Y at zero angles.
        bx::mtxLookAt(
            outView,
            eye,
            at,
            up,
            bx::Handedness::Left
        );
        const float verticalFov = HorizontalFovToVerticalFov(
            g_camera.fov,
            aspect
        );

        BlueRenderDeviceInfo device{sizeof(device)};
        const bool homogeneous = BlueReadRenderDevice(&device)==BlueEntityResult::Ok && device.homogeneousDepth;

        // 投影与观察矩阵统一使用左手空间。
        // 深度范围仍按当前 bgfx 后端的能力设置。
        // Match the left-handed view and use the backend's depth convention.
        bx::mtxProj(
            outProj,
            verticalFov,
            aspect,
            g_camera.nearZ,
            g_camera.farZ,
            homogeneous,
            bx::Handedness::Left
        );
    }
}
