// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once

// Camera value object / 相机值对象
//
// 中文：坐标遵循 Source 约定（X 向前、Y 向侧、Z 向上），角度单位为度。
// 该结构是 Engine 内部值类型；跨 DLL 边界时使用 BlueCameraData。
// English: Coordinates follow Source axes (X forward, Y side, Z up) and angles
// use degrees. This is an internal value type; BlueCameraData crosses the DLL ABI.
struct Camera
{
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;

    // Source 风格角度：pitch/yaw/roll，单位为度。/ Source-style Euler angles in degrees.
    float pitch = 0.0f;
    float yaw = 0.0f;
    float roll = 0.0f;

    // 按 Source 的水平 FOV 处理。/ Interpreted as Source-style horizontal FOV.
    float fov = 90.0f;

    float nearZ = 1.0f;
    float farZ = 16384.0f;
};
