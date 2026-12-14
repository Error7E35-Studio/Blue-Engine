// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once

#include "SourceBridgeCameraTypes.h"
// Legacy camera C ABI / 旧版相机 C ABI
// 中文：调用方提供输出存储，函数只在调用期间借用。由于没有 size/version，
// 该协议无法安全扩展；新代码必须使用 BlueSourceBridge.h 的稳定 POD ABI。
// English: Caller storage is borrowed for one call. Without size/version fields
// this ABI cannot evolve safely; current code uses BlueSourceBridge.h.

#ifdef __cplusplus
extern "C" {
#endif

    void BlueExchange_SubmitCamera(
        float x,
        float y,
        float z,
        float pitch,
        float yaw,
        float roll,
        float fov,
        float zNear,
        float zFar
    );

    bool BlueExchange_GetCameraState(SourceBridgeCameraState& outState);

    void BlueExchange_ClearCamera();

#ifdef __cplusplus
}
#endif
