// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

#include "SourceBridgeCamera.h"


// Legacy snapshot implementation / 旧版快照实现
// 中文：写入最后设置 valid，读取整体复制，但这不是线程发布屏障。Clear 通过
// 值初始化清零并撤销有效性。函数局部静态对象由 C++11 保证只构造一次。
// English: Submission sets valid last and retrieval copies the state, but this is
// not a thread barrier. Clear value-initializes; C++11 constructs the singleton once.
SourceBridgeCamera& GetSourceBridgeCamera()
{
    static SourceBridgeCamera camera;
    return camera;
}

void SourceBridgeCamera::SetFromSourceView(
    float x,
    float y,
    float z,
    float pitch,
    float yaw,
    float roll,
    float fov
)
{
    m_state.x = x;
    m_state.y = y;
    m_state.z = z;

    m_state.pitch = pitch;
    m_state.yaw = yaw;
    m_state.roll = roll;

    m_state.fov = fov;
    m_state.valid = true;
}

bool SourceBridgeCamera::GetCameraState(SourceBridgeCameraState& outState)
{
    if (!m_state.valid)
        return false;

    outState = m_state;
    return true;
}

void SourceBridgeCamera::Clear()
{
    m_state = {};
}
