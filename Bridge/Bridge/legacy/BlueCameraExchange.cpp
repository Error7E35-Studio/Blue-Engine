// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

#include "BlueCameraExchange.h"
#include "SourceBridgeCamera.h"
// Legacy camera exchange / 旧版相机交换实现
// 中文：Source 经 C 入口提交视角并复制到模块快照。旧协议不保存 near/far，
// 也没有内部互斥；只能单线程或由调用方同步。当前生产路径使用通用玩家包。
// English: Source submits a by-value snapshot through C calls. near/far are not
// stored and access is not synchronized. Production uses generic player packets.

static SourceBridgeCamera g_cameraBridge;

extern "C" void BlueExchange_SubmitCamera(
    float x,
    float y,
    float z,
    float pitch,
    float yaw,
    float roll,
    float fov,
    float zNear,
    float zFar
)
{
    (void)zNear;
    (void)zFar;

    g_cameraBridge.SetFromSourceView(
        x,
        y,
        z,
        pitch,
        yaw,
        roll,
        fov
    );
}

extern "C" bool BlueExchange_GetCameraState(SourceBridgeCameraState& outState)
{
    return g_cameraBridge.GetCameraState(outState);
}

extern "C" void BlueExchange_ClearCamera()
{
    g_cameraBridge.Clear();
}
