// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once

struct SourceBridgeCameraState
// 中文：坐标/角度沿用 Source 约定，fov 为水平视场角。没有 size/version 且
// 含 ABI 相关 bool，因此不能作为稳定 DLL 或网络协议。
// English: Position/angles follow Source conventions and fov is horizontal. No
// size/version plus an ABI-sensitive bool makes this unsuitable as a stable ABI.
{
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;

    float pitch = 0.0f;
    float yaw = 0.0f;
    float roll = 0.0f;

    float fov = 75.0f;

    bool valid = false;
};
